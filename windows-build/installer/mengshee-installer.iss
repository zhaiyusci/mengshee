#define AppName "Mengshee"
#define AppIconFile AddBackslash(SourcePath) + "..\..\icons\mengshee.ico"
#define MengsheeVersionFile AddBackslash(SourcePath) + "..\..\VERSION.txt"
#define MengsheeVersionHandle FileOpen(MengsheeVersionFile)
#define MengsheeVersionFromFile Trim(FileRead(MengsheeVersionHandle))
#expr FileClose(MengsheeVersionHandle)
#define AppVersion GetEnv("MENGSHEE_VERSION")
#if AppVersion == ""
#define AppVersion MengsheeVersionFromFile
#endif
#define FileVersion GetEnv("MENGSHEE_FILE_VERSION")
#if FileVersion == ""
#define FileVersion MengsheeVersionFromFile
#endif
#define SourceDir GetEnv("MENGSHEE_STAGE")
#if SourceDir == ""
#define SourceDir "..\..\..\dist\mengshee-pdf\app"
#endif
#define SkipStemTeX (GetEnv("MENGSHEE_SKIP_STEMTEX") == "1")
#if SkipStemTeX
#if DirExists(AddBackslash(SourceDir) + "StemTeX") || FileExists(AddBackslash(SourceDir) + "bin\stemtex-profile-creator.exe")
#error Restage with SKIP_STEMTEX=ON before building this installer.
#endif
#else
#define StemTeXSupportDir GetEnv("MENGSHEE_STEMTEX_SUPPORT_STAGE")
#if StemTeXSupportDir == ""
#define StemTeXSupportDir "..\..\..\dist\mengshee-pdf\optional\stemtex-support"
#endif
#endif
#define OutputDir GetEnv("MENGSHEE_OUTPUT")
#if OutputDir == ""
#define OutputDir "..\..\..\dist"
#endif

[Setup]
AppId={{06A28C09-9BB5-47D0-8F43-24BC9019C8E4}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Yu Zhai
VersionInfoVersion={#FileVersion}
VersionInfoProductVersion={#FileVersion}
VersionInfoProductName={#AppName}
VersionInfoDescription={#AppName} Setup
VersionInfoOriginalFileName=Mengshee-{#AppVersion}-Setup.exe
DefaultDirName={autopf}\Mengshee
DefaultGroupName=Mengshee
DisableDirPage=no
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=Mengshee-{#AppVersion}-Setup
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
SetupIconFile={#AppIconFile}
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
UninstallDisplayIcon={app}\bin\mengshee.exe
ChangesAssociations=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

#if !SkipStemTeX
[Types]
Name: "full"; Description: "Recommended (with bundled StemTeX TeX tree)"
Name: "compact"; Description: "Compact (use an external TeX tree)"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "core"; Description: "Mengshee application"; Types: full compact custom; Flags: fixed
Name: "stemtexsupport"; Description: "Bundled StemTeX TeX tree"; Types: full
#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "associatepdf"; Description: "Associate .pdf files with Mengshee"; GroupDescription: "File associations:"

[Files]
#if SkipStemTeX
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
#else
Source: "{#SourceDir}\*"; DestDir: "{app}"; Components: core; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#StemTeXSupportDir}\*"; DestDir: "{app}"; Components: stemtexsupport; Flags: ignoreversion recursesubdirs createallsubdirs
#endif

[InstallDelete]
; Cleanup is stage-driven: remove a previous PDF subsystem only when the new
; stage ships neither its legacy plugin nor its runtime engine module. This
; keeps the phase-2 dual-engine stage intact and still cleans up a real rollback.
#if !FileExists(AddBackslash(SourceDir) + "bin\plugins\okular_generators\okularGenerator_mupdf.dll") && !FileExists(AddBackslash(SourceDir) + "bin\plugins\mengshee_pdf\MengsheePdfEngineMuPdf.dll")
Type: files; Name: "{app}\bin\plugins\okular_generators\okularGenerator_mupdf.dll"
Type: files; Name: "{app}\bin\plugins\mengshee_pdf\MengsheePdfEngineMuPdf.dll"
Type: files; Name: "{app}\bin\MengsheePdfRuntime.dll"
#endif
#if !FileExists(AddBackslash(SourceDir) + "bin\plugins\okular_generators\okularGenerator_poppler.dll") && !FileExists(AddBackslash(SourceDir) + "bin\plugins\mengshee_pdf\MengsheePdfEnginePoppler.dll")
Type: files; Name: "{app}\bin\plugins\okular_generators\okularGenerator_poppler.dll"
Type: files; Name: "{app}\bin\plugins\mengshee_pdf\MengsheePdfEnginePoppler.dll"
Type: files; Name: "{app}\bin\tesseract55.dll"
Type: files; Name: "{app}\bin\leptonica-1.87.0.dll"
Type: files; Name: "{app}\bin\poppler.dll"
Type: files; Name: "{app}\bin\poppler-qt6.dll"
#endif
; A single-backend stage must remove a previous phase-2 single plugin; otherwise
; its higher priority would keep winning after a rollback.
#if !FileExists(AddBackslash(SourceDir) + "bin\plugins\okular_generators\okularGenerator_mengshee_pdf.dll")
Type: files; Name: "{app}\bin\plugins\okular_generators\okularGenerator_mengshee_pdf.dll"
#endif
; Remove the whole engine directory only when the new stage ships no engine
; module at all; otherwise this would delete a module the stage needs.
#if !FileExists(AddBackslash(SourceDir) + "bin\plugins\mengshee_pdf\MengsheePdfEngineMuPdf.dll") && !FileExists(AddBackslash(SourceDir) + "bin\plugins\mengshee_pdf\MengsheePdfEnginePoppler.dll")
Type: filesandordirs; Name: "{app}\bin\plugins\mengshee_pdf"
#endif
#if SkipStemTeX
Type: filesandordirs; Name: "{app}\StemTeX"; Check: HasBundledStemTeX
Type: files; Name: "{app}\bin\stemtex-profile-creator.exe"; Check: HasInstalledMengshee
#else
Type: filesandordirs; Name: "{app}\StemTeX\runtime\texmf-dist"
#endif

[Icons]
Name: "{group}\Mengshee"; Filename: "{app}\bin\mengshee.exe"; IconFilename: "{app}\bin\mengshee.ico"
Name: "{autodesktop}\Mengshee"; Filename: "{app}\bin\mengshee.exe"; IconFilename: "{app}\bin\mengshee.ico"; Tasks: desktopicon

[Registry]
Root: HKCR; Subkey: ".pdf"; ValueType: string; ValueName: ""; ValueData: "Mengshee.Document"; Flags: uninsdeletevalue; Tasks: associatepdf
Root: HKCR; Subkey: "Mengshee.Document"; ValueType: string; ValueName: ""; ValueData: "PDF Document"; Flags: uninsdeletekey; Tasks: associatepdf
Root: HKCR; Subkey: "Mengshee.Document\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\application-pdf.ico"; Tasks: associatepdf
Root: HKCR; Subkey: "Mengshee.Document\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\mengshee.exe"" ""%1"""; Tasks: associatepdf

[Run]
Filename: "{tmp}\vc_redist.x64.exe"; Parameters: "/install /quiet /norestart"; StatusMsg: "Installing Microsoft Visual C++ Runtime..."; Flags: waituntilterminated runhidden; Check: NeedsMsvcRuntime
Filename: "{app}\bin\mengshee.exe"; Description: "Launch Mengshee"; Flags: nowait postinstall skipifsilent

[Code]
var
  DownloadPage: TDownloadWizardPage;

#if SkipStemTeX
function HasInstalledMengshee: Boolean;
begin
  Result := FileExists(ExpandConstant('{app}\bin\mengshee.exe'));
end;

function HasBundledStemTeX: Boolean;
begin
  Result := HasInstalledMengshee and
    FileExists(ExpandConstant('{app}\bin\stemtex-profile-creator.exe')) and
    FileExists(ExpandConstant('{app}\StemTeX\runtime\VERSION')) and
    not FileExists(ExpandConstant('{app}\StemTeX\gui\stemtex-profile-creator.exe'));
end;
#endif

function NeedsMsvcRuntime: Boolean;
var
  Installed: Cardinal;
begin
  Result := not (RegQueryDWordValue(HKLM64, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) and (Installed = 1));
end;

procedure InitializeWizard;
begin
  DownloadPage := CreateDownloadPage(SetupMessage(msgWizardPreparing), SetupMessage(msgPreparingDesc), nil);
  DownloadPage.ShowBaseNameInsteadOfUrl := True;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Error: String;
begin
  Result := True;
  if (CurPageID = wpReady) and NeedsMsvcRuntime then begin
    DownloadPage.Clear;
    DownloadPage.Add('https://aka.ms/vs/17/release/vc_redist.x64.exe', 'vc_redist.x64.exe', '');
    DownloadPage.Show;
    try
      try
        DownloadPage.Download;
      except
        if DownloadPage.AbortedByUser then
          Log('Microsoft Visual C++ Runtime download was aborted by user.')
        else begin
          Error := Format('%s: %s', [DownloadPage.LastBaseNameOrUrl, GetExceptionMessage]);
          SuppressibleMsgBox(AddPeriod(Error), mbCriticalError, MB_OK, IDOK);
        end;
        Result := False;
      end;
    finally
      DownloadPage.Hide;
    end;
  end;
end;
