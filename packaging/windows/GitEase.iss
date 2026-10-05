; GitEase installer for Windows (docs/11). Built by tools\package-windows.ps1, which passes AppVersion,
; SourceDir (the staged portable folder) and OutputDir. Unsigned for now; signing goes in [Setup] later.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif

[Setup]
AppId={{6C7E2B57-3F4A-4E0C-9A51-7D2C1F4B8E10}
AppName=GitEase
AppVersion={#AppVersion}
AppPublisher=GitEase
DefaultDirName={autopf}\GitEase
DefaultGroupName=GitEase
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=GitEase-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
WizardStyle=modern
UninstallDisplayIcon={app}\GitEase.exe
LicenseFile={#SourceDir}\LICENSES.md

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\GitEase"; Filename: "{app}\GitEase.exe"
Name: "{autodesktop}\GitEase"; Filename: "{app}\GitEase.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\GitEase.exe"; Description: "{cm:LaunchProgram,GitEase}"; Flags: nowait postinstall skipifsilent
