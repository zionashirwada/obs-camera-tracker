#ifndef Version
#define Version "0"
#endif

[Setup]
AppId={{6B0C5A0E-2F4B-4C57-9C1C-6E1C0B8E6F2D}
AppName=Camera Tracker for OBS
AppVersion={#Version}
AppVerName=Camera Tracker for OBS {#Version}
DefaultDirName={commonappdata}\obs-studio\plugins\camera-tracker
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
AppMutex=OBSStudioCore,OBSStudioPortable
CloseApplications=no
MinVersion=10.0
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
OutputDir=..\dist
OutputBaseFilename=CameraTracker-{#Version}-setup
UninstallDisplayName=Camera Tracker for OBS
UninstallFilesDir={app}\uninstall

[Messages]
SetupAppRunningError=OBS is open.%n%nClose OBS, then click OK to continue.
UninstallAppRunningError=OBS is open.%n%nClose OBS, then click OK to continue.
FinishedLabelNoIcons=Camera Tracker is installed. Open OBS and turn on Studio Mode. The controls are between Preview and Program.
FinishedLabel=Camera Tracker is installed. Open OBS and turn on Studio Mode. The controls are between Preview and Program.

[Files]
Source: "..\dist\camera-tracker\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[InstallDelete]
Type: filesandordirs; Name: "{app}\bin"
Type: filesandordirs; Name: "{app}\data"
