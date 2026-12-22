; Atlas Reader for Windows: installer (Inno Setup 6). Decision: ADR-0011.
;
; Built by tools/release/build-installer.ps1 from a staged release folder:
;   ISCC.exe /DAppVersion=2.0.0-beta.3.1 /DAppNumericVersion=2.0.0.301 /DStageDir=<folder> /DOutputDir=<folder> atlas-reader.iss
;
; Never change AppId, the ProgID or the registry paths: Windows and this setup
; find the earlier installation by them, which is what makes a newer installer
; update Atlas in place and keeps the user's Default-apps choice.

#ifndef AppVersion
  #error AppVersion is required (for example /DAppVersion=2.0.0-beta.3)
#endif
#ifndef AppNumericVersion
  #error AppNumericVersion is required (for example /DAppNumericVersion=2.0.0.301)
#endif
#ifndef StageDir
  #error StageDir is required: the staged release folder that holds atlas_reader.exe
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

#define AppName "Atlas Reader"
#define AppExe "atlas_reader.exe"
#define AppProgId "AtlasReader.PDF"
#define CommentsProgId "AtlasReader.Comments"
#define CapabilitiesKey "Software\DerekSol\Atlas Reader\Capabilities"

[Setup]
AppId={{E2170307-521C-4CB3-ABDA-68CEB6666BAE}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=DerekSol
AppPublisherURL=https://dereksol.com
AppSupportURL=https://dereksol.com
AppUpdatesURL=https://github.com/AbubakarYasir/Atlas-Reader/releases
AppContact=info@dereksol.com
AppComments=PDF reader and research library by DerekSol
AppCopyright=Copyright (c) 2026 DerekSol
VersionInfoVersion={#AppNumericVersion}
VersionInfoProductVersion={#AppNumericVersion}
VersionInfoProductTextVersion={#AppVersion}
VersionInfoCompany=DerekSol
VersionInfoDescription={#AppName} {#AppVersion} setup
VersionInfoProductName={#AppName}
; Per-user by default (no administrator prompt): %LOCALAPPDATA%\Programs\Atlas Reader.
; "Install for all users" is offered on the first page.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
UsePreviousTasks=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=atlas-reader-{#AppVersion}-setup-x64
SetupIconFile=..\assets\windows\atlas-reader.ico
UninstallDisplayIcon={app}\{#AppExe}
UninstallDisplayName={#AppName}
LicenseFile={#StageDir}\LICENSE.txt
WizardStyle=modern
; One picture per display scale, 100% to 250%. PNG needs Inno Setup 6.5.2 or newer.
WizardImageFile=images\wizard-202x386.png,images\wizard-269x515.png,images\wizard-336x643.png,images\wizard-403x772.png,images\wizard-430x824.png,images\wizard-498x953.png,images\wizard-534x1022.png
WizardSmallImageFile=images\wizard-small-58.png,images\wizard-small-77.png,images\wizard-small-97.png,images\wizard-small-116.png,images\wizard-small-124.png,images\wizard-small-143.png,images\wizard-small-159.png
Compression=lzma2/max
SolidCompression=yes
; Updates: close a running Atlas through Restart Manager, then replace it.
CloseApplications=yes
CloseApplicationsFilter={#AppExe}
RestartApplications=no
ChangesAssociations=yes
; Signing waits for DerekSol's code-signing certificate (N11):
;   SignTool=dereksol $f
;   SignedUninstaller=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
en.DefaultAppTask=Make Atlas Reader my PDF reader (Windows asks you to confirm)
en.DesktopIconTask=Create a desktop shortcut
en.StartAtlas=Start Atlas Reader
en.PdfTypeName=PDF document
en.CommentsTypeName=Comments of a PDF
en.AppDescription=Read PDF books and keep your research and bookmarks with them.

[Tasks]
Name: "defaultapp"; Description: "{cm:DefaultAppTask}"
Name: "desktopicon"; Description: "{cm:DesktopIconTask}"; Flags: unchecked

[Files]
; The staged release folder, without the review-only files. The folders are
; excluded by name: excluding only their files ("\samples\*") would still
; create them empty, because of createallsubdirs.
Source: "{#StageDir}\*"; DestDir: "{app}"; Excludes: "\samples,\docs,\START-HERE.md,\SHA256SUMS.txt,\measure-startup.ps1"; Flags: ignoreversion recursesubdirs createallsubdirs
; Icon of PDF files opened by Atlas (DefaultIcon below).
Source: "..\assets\windows\atlas-pdf-document.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExe}"; Comment: "{cm:AppDescription}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Registry]
; Which copy is installed (read by Atlas to offer Default apps and updates).
Root: HKA; Subkey: "Software\DerekSol\Atlas Reader"; ValueType: string; ValueName: "InstallPath"; ValueData: "{app}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\DerekSol\Atlas Reader"; ValueType: string; ValueName: "Version"; ValueData: "{#AppVersion}"
Root: HKA; Subkey: "Software\DerekSol"; Flags: uninsdeletekeyifempty
; PDF file type owned by Atlas.
Root: HKA; Subkey: "Software\Classes\{#AppProgId}"; ValueType: string; ValueName: ""; ValueData: "{cm:PdfTypeName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#AppProgId}"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "{cm:PdfTypeName}"
Root: HKA; Subkey: "Software\Classes\{#AppProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\atlas-pdf-document.ico"""
Root: HKA; Subkey: "Software\Classes\{#AppProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""
; Offered in "Open with" for .pdf (never takes the user's choice).
Root: HKA; Subkey: "Software\Classes\.pdf\OpenWithProgids"; ValueType: string; ValueName: "{#AppProgId}"; ValueData: ""; Flags: uninsdeletevalue
; Lists of comments (FDF, XFDF), in the same way.
Root: HKA; Subkey: "Software\Classes\{#CommentsProgId}"; ValueType: string; ValueName: ""; ValueData: "{cm:CommentsTypeName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\{#CommentsProgId}"; ValueType: string; ValueName: "FriendlyTypeName"; ValueData: "{cm:CommentsTypeName}"
Root: HKA; Subkey: "Software\Classes\{#CommentsProgId}\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"",0"
Root: HKA; Subkey: "Software\Classes\{#CommentsProgId}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""
Root: HKA; Subkey: "Software\Classes\.fdf\OpenWithProgids"; ValueType: string; ValueName: "{#CommentsProgId}"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\.xfdf\OpenWithProgids"; ValueType: string; ValueName: "{#CommentsProgId}"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#AppName}"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".pdf"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".fdf"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\SupportedTypes"; ValueType: string; ValueName: ".xfdf"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExe}\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#AppExe}"" ""%1"""
; Listed in Settings -> Apps -> Default apps.
Root: HKA; Subkey: "{#CapabilitiesKey}"; ValueType: string; ValueName: "ApplicationName"; ValueData: "{#AppName}"
Root: HKA; Subkey: "{#CapabilitiesKey}"; ValueType: string; ValueName: "ApplicationDescription"; ValueData: "{cm:AppDescription}"
Root: HKA; Subkey: "{#CapabilitiesKey}"; ValueType: string; ValueName: "ApplicationIcon"; ValueData: """{app}\{#AppExe}"",0"
Root: HKA; Subkey: "{#CapabilitiesKey}\FileAssociations"; ValueType: string; ValueName: ".pdf"; ValueData: "{#AppProgId}"
Root: HKA; Subkey: "{#CapabilitiesKey}\FileAssociations"; ValueType: string; ValueName: ".fdf"; ValueData: "{#CommentsProgId}"
Root: HKA; Subkey: "{#CapabilitiesKey}\FileAssociations"; ValueType: string; ValueName: ".xfdf"; ValueData: "{#CommentsProgId}"
Root: HKA; Subkey: "Software\RegisteredApplications"; ValueType: string; ValueName: "{#AppName}"; ValueData: "{#CapabilitiesKey}"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Microsoft\Windows\CurrentVersion\App Paths\{#AppExe}"; ValueType: string; ValueName: ""; ValueData: "{app}\{#AppExe}"; Flags: uninsdeletekey

[Run]
; Default apps opens at Atlas's own page, so one click confirms it. Not during silent updates.
Filename: "{code:DefaultAppsUri}"; Flags: shellexec nowait; Tasks: defaultapp; Check: not WizardSilent
Filename: "{app}\{#AppExe}"; Description: "{cm:StartAtlas}"; Flags: nowait postinstall skipifsilent runasoriginaluser
; An update started from inside Atlas runs silently and starts Atlas again afterwards.
; Atlas adds /NOLAUNCH=1 when the reader has closed it, and so does CI.
Filename: "{app}\{#AppExe}"; Flags: nowait runasoriginaluser; Check: WizardSilent and RelaunchAfterSilentSetup

; Uninstall removes only what setup installed and the entries above. The
; profile, libraries, bookmarks and backups in %APPDATA% are never touched.

[Code]
// Atlas started while a silent update runs leaves a note and ends; this name tells it
// (src/app/platform/UpdateInProgress.cpp). Windows lets go of it when setup ends.
function InitializeSetup: Boolean;
begin
  if WizardSilent then
    if IsAdminInstallMode then
      CreateMutex('Global\AtlasReaderUpdating')
    else
      CreateMutex('AtlasReaderUpdating');
  Result := True;
end;

function RelaunchAfterSilentSetup: Boolean;
begin
  Result := (ExpandConstant('{param:NOLAUNCH|0}') <> '1')
    or FileExists(ExpandConstant('{userappdata}\Atlas Reader\Atlas Reader Native\open-after-update.txt'));
end;

function DefaultAppsUri(Param: String): String;
begin
  if IsAdminInstallMode then
    Result := 'ms-settings:defaultapps?registeredAppMachine=Atlas%20Reader'
  else
    Result := 'ms-settings:defaultapps?registeredAppUser=Atlas%20Reader';
end;
