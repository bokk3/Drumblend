; DrumBlend Windows Installer (Inno Setup 6) — SPEC §16.6, INS-01, INS-02.
; Build locally or in CI:
;   iscc /DAppVersion=0.1.0 /DBuildDir=build packaging\windows\DrumBlend.iss
;
; INS-01: ships no sample content; user folders are created on first run in the user's account.
; INS-02: uninstaller removes binaries only; never touches user libraries, presets, settings, or recordings.

#ifndef AppName
  #define AppName "DrumBlend"
#endif
#ifndef TargetName
  #define TargetName "DrumBlend"
#endif
#ifndef CompanyName
  #define CompanyName "ClientCompany"
#endif
#ifndef AppId
  #define AppId "8D6B4F3E-4C12-4A9E-9A51-5B9C3E1E7F01"
#endif
#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\..\build"
#endif
#ifndef RepoRoot
  #define RepoRoot "..\.."
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
AppId={{{#AppId}}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#CompanyName}
DefaultDirName={autopf64}\{#CompanyName}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename={#AppName}-{#AppVersion}-Windows-x64-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
UninstallDisplayName={#AppName} {#AppVersion}
LicenseFile={#RepoRoot}\THIRD_PARTY_NOTICES.md

[Types]
Name: "full"; Description: "Full installation (VST3 + Standalone + CLI)"
Name: "plugin"; Description: "VST3 plug-in only"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3 Plug-in (64-bit)"; Types: full plugin custom; Flags: fixed
Name: "standalone"; Description: "Standalone Application"; Types: full custom
Name: "cli"; Description: "Command-line Importer (drumblend-import)"; Types: full custom

[Files]
; VST3 bundle -> C:\Program Files\Common Files\VST3\<AppName>.vst3 (SPEC §16.6)
Source: "{#BuildDir}\{#TargetName}_artefacts\Release\VST3\{#AppName}.vst3\*"; DestDir: "{commoncf64}\VST3\{#AppName}.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

; Standalone executable -> C:\Program Files\<Company>\<Product>\ (SPEC §16.6)
Source: "{#BuildDir}\{#TargetName}_artefacts\Release\Standalone\{#AppName}.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion

; CLI importer
Source: "{#BuildDir}\drumblend-import_artefacts\Release\drumblend-import.exe"; DestDir: "{app}"; Components: cli; Flags: ignoreversion

; Documentation, changelog, and third-party notices (referenced in Settings -> About)
Source: "{#RepoRoot}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoRoot}\CHANGELOG.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoRoot}\docs\MANUAL.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppName}.exe"; Components: standalone
Name: "{group}\User Manual"; Filename: "{app}\MANUAL.md"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"

; INS-02: No [UninstallDelete] on user AppData, Documents, or source folders.
