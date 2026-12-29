; Stressor's Windows installer. Needs Inno Setup 6.3 or later:
;   ISCC.exe /DAppVersion=1.2.3 /DSourceExe=<Stressor.exe> /DOutputFolder=<folder> Stressor.iss
; Relative paths are resolved from this file's folder. Nothing is signed here.

#ifndef AppVersion
  #error Pass /DAppVersion=<version>
#endif
#ifndef SourceExe
  #error Pass /DSourceExe=<path of Stressor.exe>
#endif
#ifndef OutputFolder
  #error Pass /DOutputFolder=<folder for the installer>
#endif

; Existing installs upgrade only while the AppId stays the same.
[Setup]
AppId={{19D284F1-89CF-45AA-8B4C-EBF305152039}
AppName=Stressor
AppVersion={#AppVersion}
AppPublisher=Eyal Amir
DefaultDirName={autopf}\Stressor
DefaultGroupName=Stressor
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputFolder}
OutputBaseFilename=Stressor-{#AppVersion}-Windows-x64
UninstallDisplayIcon={app}\Stressor.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; DestName: "Stressor.exe"; Flags: ignoreversion

[Icons]
Name: "{group}\Stressor"; Filename: "{app}\Stressor.exe"
Name: "{autodesktop}\Stressor"; Filename: "{app}\Stressor.exe"; Tasks: desktopicon
