param([string]$First, [string]$Second)
$ErrorActionPreference = "Stop"
$work = New-Item -ItemType Directory (Join-Path $env:RUNNER_TEMP "virtual-port")
$zip = Join-Path $work "driver.zip"
$url = "https://downloads.sourceforge.net/project/com0com/com0com/2.2.2.0/com0com-2.2.2.0-x64-fre-signed.zip"
Invoke-WebRequest -UseBasicParsing -UserAgent "Wget" -MaximumRetryCount 3 -RetryIntervalSec 5 -Uri $url -OutFile $zip
if ((Get-FileHash $zip).Hash -ne "3BC7313E8577774CE78CFF4D1C816FAF96CFA48C485BBCC5527D4569F7D5E373") { throw "wrong driver file" }
Expand-Archive $zip $work
$home0 = Join-Path $env:ProgramFiles "com0com"
$setup = Get-ChildItem $work -Recurse -Filter setup.exe | Select-Object -First 1
$run = Start-Process $setup.FullName -ArgumentList "/S", "/D=$home0" -Wait -PassThru
if ($run.ExitCode) { throw "driver setup ended with $($run.ExitCode)" }

$signature = Get-AuthenticodeSignature (Join-Path $home0 "com0com.cat")
if ($signature.Status -ne "Valid") { throw "driver signature is $($signature.Status)" }
$store = [System.Security.Cryptography.X509Certificates.X509Store]::new("TrustedPublisher", "LocalMachine")
$store.Open("ReadWrite")
$store.Add($signature.SignerCertificate)
$store.Close()

Set-Location $home0
& .\setupc.exe --silent install "PortName=$First,EmuOverrun=yes" "PortName=$Second,EmuOverrun=yes"
if ($LASTEXITCODE) { throw "port setup ended with $LASTEXITCODE" }
foreach ($try in 1..60) {
    $ports = [System.IO.Ports.SerialPort]::GetPortNames()
    if ($ports -contains $First -and $ports -contains $Second) { "ports: $ports"; exit 0 }
    Start-Sleep 1
}
throw "ports did not appear: $ports"
