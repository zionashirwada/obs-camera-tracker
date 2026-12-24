const byte PAN_STEP = 5;
const byte PAN_DIRECTION = 2;
const byte TILT_STEP = 6;
const byte TILT_DIRECTION = 3;
const byte MOTORS_OFF = 8;
const byte RS485_RECEIVE = 12;
const byte JOYSTICK_PAN = A0;
const byte JOYSTICK_TILT = A2;
const byte LED = 13;

const bool REVERSE_PAN = false;
const bool REVERSE_TILT = false;

const unsigned int CYCLES_PER_TICK = 555;
const unsigned int TICKS_PER_SECOND = F_CPU / CYCLES_PER_TICK;
const unsigned int COMMAND_TIMEOUT_MS = 250;
const int TOP_SPEED = 1250;
const int SPEED_CHANGE_PER_MS = 8;
const int JOYSTICK_REST = 65;
const long JOYSTICK_SLOWEST_US = 18000;
const long JOYSTICK_FASTEST_US = 3000;
const int KEY_SPEEDS[9] = {50, 67, 100, 143, 200, 286, 455, 714, 1250};

struct Motor {
  volatile uint16_t stride;
  uint16_t phase;
  int speed;
  int target;
};

Motor pan, tilt;

volatile byte received[32];
volatile byte receivedHead = 0;
byte receivedTail = 0;

int keySpeed = 167;
int askedPan = 0, askedTilt = 0;
byte frame[6];
byte frameLength = 0;
unsigned long lastCommand = 0;
unsigned long lastRamp = 0;
unsigned long lastJoystick = 0;

bool joystickFound = false;
float joystickPan = 512, joystickTilt = 512;
int restPan = 512, restTilt = 512;

ISR(TIMER1_COMPA_vect) {
  PORTD &= ~(_BV(5) | _BV(6));
  const uint16_t panBefore = pan.phase, tiltBefore = tilt.phase;
  pan.phase += pan.stride;
  tilt.phase += tilt.stride;
  if (pan.phase < panBefore) PORTD |= _BV(5);
  if (tilt.phase < tiltBefore) PORTD |= _BV(6);

  static byte bitsLeft = 0, wait = 0, value = 0;
  static bool intact = true;
  const bool high = PINB & _BV(4);
  if (!bitsLeft) {
    if (!high) {
      bitsLeft = 9;
      wait = 4;
    }
  } else if (--wait == 0) {
    wait = 3;
    if (--bitsLeft) {
      value = (value >> 1) | (high ? 0x80 : 0);
    } else if (high) {
      if (intact) {
        received[receivedHead] = value;
        receivedHead = (receivedHead + 1) & 31;
      }
      intact = true;
    } else {
      intact = false;
      bitsLeft = 1;
    }
  }
}

void setup() {
  pinMode(PAN_STEP, OUTPUT);
  pinMode(PAN_DIRECTION, OUTPUT);
  pinMode(TILT_STEP, OUTPUT);
  pinMode(TILT_DIRECTION, OUTPUT);
  pinMode(MOTORS_OFF, OUTPUT);
  pinMode(LED, OUTPUT);
  pinMode(RS485_RECEIVE, INPUT_PULLUP);
  digitalWrite(MOTORS_OFF, LOW);
  Serial.begin(9600);
  delay(200);
  findJoystick();

  noInterrupts();
  TCCR1A = 0;
  TCCR1B = _BV(WGM12) | _BV(CS10);
  OCR1A = CYCLES_PER_TICK - 1;
  TIMSK1 = _BV(OCIE1A);
  interrupts();
}

void findJoystick() {
  long sumPan = 0, sumTilt = 0;
  int lowPan = 1023, highPan = 0, lowTilt = 1023, highTilt = 0;
  for (int i = 0; i < 25; i++) {
    const int x = analogRead(JOYSTICK_PAN), y = analogRead(JOYSTICK_TILT);
    sumPan += x;
    sumTilt += y;
    lowPan = min(lowPan, x);
    highPan = max(highPan, x);
    lowTilt = min(lowTilt, y);
    highTilt = max(highTilt, y);
    delay(2);
  }
  const int x = sumPan / 25, y = sumTilt / 25;
  joystickFound = x > 200 && x < 820 && y > 200 && y < 820 && highPan - lowPan < 100 && highTilt - lowTilt < 100;
  if (joystickFound) {
    joystickPan = restPan = x;
    joystickTilt = restTilt = y;
  }
}

int joystickSpeed(int value, int rest) {
  if (value > rest + JOYSTICK_REST)
    return 1000000 / map(value, rest + JOYSTICK_REST, 1023, JOYSTICK_SLOWEST_US, JOYSTICK_FASTEST_US);
  if (value < rest - JOYSTICK_REST)
    return -1000000 / map(value, rest - JOYSTICK_REST, 0, JOYSTICK_SLOWEST_US, JOYSTICK_FASTEST_US);
  return 0;
}

void drive(int panSpeed, int tiltSpeed) {
  pan.target = constrain(panSpeed, -TOP_SPEED, TOP_SPEED);
  tilt.target = constrain(tiltSpeed, -TOP_SPEED, TOP_SPEED);
}

void command(int panSpeed, int tiltSpeed) {
  askedPan = panSpeed;
  askedTilt = tiltSpeed;
  lastCommand = millis();
}

void hear(byte value) {
  if (value >= 0xC0) {
    frameLength = value == 0xC1;
    return;
  }
  if (value >= 0x80) {
    if (!frameLength) return;
    frame[frameLength++] = value & 63;
    if (frameLength < 6) return;
    frameLength = 0;
    byte sum = 1;
    for (byte i = 1; i < 5; i++) sum = sum * 3 + frame[i];
    if ((sum & 63) == frame[5])
      command((frame[1] << 6 | frame[2]) - 2048, (frame[3] << 6 | frame[4]) - 2048);
    return;
  }
  frameLength = 0;
  switch (value) {
    case 'R': command(keySpeed, 0); break;
    case 'L': command(-keySpeed, 0); break;
    case 'U': command(0, keySpeed); break;
    case 'D': command(0, -keySpeed); break;
    case 'S': command(0, 0); break;
    default:
      if (value >= '1' && value <= '9') keySpeed = KEY_SPEEDS[value - '1'];
  }
}

void ramp(Motor &motor, byte directionPin, bool reverse) {
  if (motor.speed == motor.target) return;
  const int before = motor.speed;
  motor.speed += constrain(motor.target - motor.speed, -SPEED_CHANGE_PER_MS, SPEED_CHANGE_PER_MS);
  if ((before < 0) != (motor.speed < 0) || !before) {
    noInterrupts();
    motor.stride = 0;
    interrupts();
    digitalWrite(directionPin, (motor.speed > 0) != reverse);
  }
  const uint16_t stride = (uint32_t)abs(motor.speed) * 65536UL / TICKS_PER_SECOND;
  noInterrupts();
  motor.stride = stride;
  interrupts();
}

void loop() {
  while (receivedTail != receivedHead) {
    hear(received[receivedTail]);
    receivedTail = (receivedTail + 1) & 31;
  }
  while (Serial.available()) hear(Serial.read());

  const unsigned long now = millis();
  if (joystickFound && now - lastJoystick >= 2) {
    lastJoystick = now;
    joystickPan += (analogRead(JOYSTICK_PAN) - joystickPan) * 0.15;
    joystickTilt += (analogRead(JOYSTICK_TILT) - joystickTilt) * 0.15;
  }
  const int byHandPan = joystickFound ? joystickSpeed(joystickPan, restPan) : 0;
  const int byHandTilt = joystickFound ? joystickSpeed(joystickTilt, restTilt) : 0;
  if (byHandPan || byHandTilt)
    drive(byHandPan, byHandTilt);
  else if (now - lastCommand <= COMMAND_TIMEOUT_MS)
    drive(askedPan, askedTilt);
  else
    drive(0, 0);
  digitalWrite(LED, byHandPan || byHandTilt);

  if (now != lastRamp) {
    lastRamp = now;
    ramp(pan, PAN_DIRECTION, REVERSE_PAN);
    ramp(tilt, TILT_DIRECTION, REVERSE_TILT);
  }
}
