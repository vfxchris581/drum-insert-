; Drum Insert - Windows installer (Inno Setup 6)
;
; Build:  iscc /DAppVersion=0.1.0 /DBundleDir="<path to Drum Insert.vst3>" /DOutDir=<dir> DrumInsert.iss
; Installs the VST3 bundle (with its scanner helper inside) to the standard system VST3 folder.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef BundleDir
  #error BundleDir must point at the built "Drum Insert.vst3" folder
#endif
#ifndef OutDir
  #define OutDir "."
#endif
#define RepoRoot AddBackslash(SourcePath) + "..\.."

[Setup]
AppId={{6F1C2B9E-5D7A-4E1B-9C3F-D2A8B47E0C11}
AppName=Drum Insert
AppVersion={#AppVersion}
AppVerName=Drum Insert {#AppVersion}
AppPublisher=vfxchris581
AppPublisherURL=https://github.com/vfxchris581/drum-insert-
AppSupportURL=https://github.com/vfxchris581/drum-insert-/issues
AppUpdatesURL=https://github.com/vfxchris581/drum-insert-/releases
DefaultDirName={commoncf64}\VST3\Drum Insert.vst3
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=no
LicenseFile={#RepoRoot}\LICENSE.md
InfoAfterFile={#SourcePath}\after-install.txt
OutputDir={#OutDir}
OutputBaseFilename=DrumInsert-{#AppVersion}-Windows-x64-Setup
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
PrivilegesRequired=admin
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=Drum Insert {#AppVersion} (VST3)
UninstallFilesDir={commonappdata}\Drum Insert\Uninstall
CloseApplications=yes
VersionInfoVersion={#AppVersion}
VersionInfoProductName=Drum Insert

[InstallDelete]
; Remove files from an older version so nothing stale is left inside the bundle.
Type: filesandordirs; Name: "{commoncf64}\VST3\Drum Insert.vst3"

[Files]
Source: "{#BundleDir}\*"; DestDir: "{commoncf64}\VST3\Drum Insert.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#RepoRoot}\LICENSE.md"; DestDir: "{commonappdata}\Drum Insert"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "{#RepoRoot}\THIRD_PARTY_NOTICES.md"; DestDir: "{commonappdata}\Drum Insert"; DestName: "THIRD_PARTY_NOTICES.txt"; Flags: ignoreversion

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\Drum Insert.vst3"
; Your grooves, presets, drum maps and saved instrument maps (in your user folder) are kept.
