; Installateur Windows. Construit par CMake, qui fournit PluginDll, OpusLicense et OutputDir.
#define Version GetVersionNumbersString(PluginDll)

[Setup]
AppId={{2A0B8C5E-6B0D-4C55-9D0B-7E1C6F3A94D2}
AppName=StreamMix for OBS
AppVersion={#Version}
AppPublisher=StreamMix
VersionInfoVersion={#Version}
DefaultDirName={commonappdata}\obs-studio\plugins\streammix
DisableDirPage=yes
DisableProgramGroupPage=yes
; Une mise à jour garde toujours le dossier où OBS cherche ses plugins.
UsePreviousAppDir=no
PrivilegesRequired=admin
; Seulement pour le test automatique, qui installe dans un dossier temporaire.
PrivilegesRequiredOverridesAllowed=commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Verrou créé par OBS : demande de le fermer, sans jamais couper un stream à la place du streamer.
AppMutex=OBSStudioCore
CloseApplications=no
OutputDir={#OutputDir}
OutputBaseFilename=StreamMix-Setup
SetupIconFile=streammix.ico
WizardSmallImageFile=streammix.png
UninstallDisplayIcon={app}\unins000.exe
WizardStyle=modern

[Messages]
FinishedLabelNoIcons=The plugin is installed. Open OBS, then go to Tools > StreamMix to paste your key and choose your tracks.
FinishedLabel=The plugin is installed. Open OBS, then go to Tools > StreamMix to paste your key and choose your tracks.

[Files]
Source: "{#PluginDll}"; DestDir: "{app}\bin\64bit"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"
Source: "{#OpusLicense}"; DestDir: "{app}"; DestName: "LICENSE-opus.txt"
