; ft-mausb.iss: the Windows installer of OpenAudio FT MAUSB (Inno Setup 6). Built by src/windows/build-installer.sh, which puts the files beside it:
;   panel\ ours   x64\ x86\ our ASIO part (OA FT MAUSB ASIO.dll), and M-Audio's 6.1.11 as in driver\, unmodified (hashes: maudio-6.1.11.sha256)   redist\ Microsoft's   avid.cer the signer of the driver, taken from its signature
; What it sets up and why: docs/re/notes/R40-windows-installer.md. The entries are those of M-Audio's own installer, without its panel, its firmware updater, its driver replacer and its Pro Tools part.
#define Id "{5ADE9773-A38F-4109-9F8A-C76B5EA73CA7}"
#define IdKey "SOFTWARE\AVID\Audio\Drivers\{" + Id
#define ClassKey "SOFTWARE\Classes\CLSID\{" + Id
#define Exe "OA FT MAUSB.exe"
#ifndef Version
  #error Version is missing: build with src/windows/build-installer.sh
#endif

[Setup]
AppId=OpenAudioFTMAUSB
AppName=OpenAudio FT MAUSB
AppVersion={#Version}
AppPublisher=OpenAudio
AppPublisherURL=https://github.com/bhsardinha/OA-FT-MAUSB
VersionInfoVersion={#Version}
DefaultDirName={commonpf64}\OpenAudio\OA FT MAUSB
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableWelcomePage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0
OutputBaseFilename=OA-FT-MAUSB-{#Version}
OutputDir=out
SetupIconFile=panel\panel.ico
UninstallDisplayIcon={app}\{#Exe}
UninstallDisplayName=OpenAudio FT MAUSB
WizardStyle=modern dynamic
WizardSmallImageFile=small.png
Compression=lzma2/max
SolidCompression=yes
CloseApplications=yes
RestartApplications=no

[Files]
Source: "panel\{#Exe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "x64\*"; DestDir: "{app}"; Flags: ignoreversion uninsrestartdelete
Source: "x86\*"; DestDir: "{app}\x86"; Flags: ignoreversion uninsrestartdelete
Source: "driver\*"; DestDir: "{app}\driver"; Flags: ignoreversion
Source: "licenses\*"; DestDir: "{app}\licenses"; Flags: ignoreversion
Source: "avid.cer"; DestDir: "{tmp}"; Flags: deleteafterinstall
Source: "redist\vcredist_x86.exe"; DestDir: "{tmp}"; Flags: deleteafterinstall; Check: NeedsRuntime('x86')
Source: "redist\vcredist_x64.exe"; DestDir: "{tmp}"; Flags: deleteafterinstall; Check: NeedsRuntime('amd64')

[Tasks]
Name: "desktop"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Icons]
Name: "{commonprograms}\OA FT MAUSB"; Filename: "{app}\{#Exe}"
Name: "{commondesktop}\OA FT MAUSB"; Filename: "{app}\{#Exe}"; Tasks: desktop

[Registry]
Root: HKLM32; Subkey: "SOFTWARE\AVID"; Flags: uninsdeletekeyifempty
Root: HKLM32; Subkey: "SOFTWARE\AVID\Audio"; Flags: uninsdeletekeyifempty
Root: HKLM32; Subkey: "SOFTWARE\AVID\Audio\Drivers"; Flags: uninsdeletekeyifempty
Root: HKLM32; Subkey: "{#IdKey}"; ValueType: string; ValueName: "SoftwarePath"; ValueData: "{app}\x86\"; Flags: uninsdeletekey
Root: HKLM32; Subkey: "{#IdKey}"; ValueType: string; ValueName: "DeviceInterfaceLib"; ValueData: "DeviceInterface.dll"
Root: HKLM32; Subkey: "{#IdKey}"; ValueType: string; ValueName: "DriverInterface"; ValueData: "DriverInterface.exe"
Root: HKLM32; Subkey: "{#IdKey}"; ValueType: string; ValueName: "ControlPanelApp"; ValueData: "..\{#Exe}"
Root: HKLM32; Subkey: "{#IdKey}\DriverReplacerCandidates"; ValueType: string; ValueData: ""
Root: HKLM32; Subkey: "{#IdKey}\FirmwareUpdate\DeviceNeedsFirmwareUpdate"; ValueType: string; ValueData: ""
Root: HKLM64; Subkey: "SOFTWARE\AVID"; Flags: uninsdeletekeyifempty
Root: HKLM64; Subkey: "SOFTWARE\AVID\Audio"; Flags: uninsdeletekeyifempty
Root: HKLM64; Subkey: "SOFTWARE\AVID\Audio\Drivers"; Flags: uninsdeletekeyifempty
Root: HKLM64; Subkey: "{#IdKey}"; ValueType: string; ValueName: "SoftwarePath"; ValueData: "{app}\"; Flags: uninsdeletekey
Root: HKLM64; Subkey: "{#IdKey}"; ValueType: string; ValueName: "DeviceInterfaceLib"; ValueData: "DeviceInterface.dll"
; the name audio programs show; M-Audio's own had "(64-bit)" behind it for the 64-bit one
Root: HKLM32; Subkey: "SOFTWARE\ASIO\Fast Track Pro ASIO"; ValueType: string; ValueName: "CLSID"; ValueData: "{{#Id}"; Flags: uninsdeletekey
Root: HKLM32; Subkey: "SOFTWARE\ASIO\Fast Track Pro ASIO"; ValueType: string; ValueName: "Description"; ValueData: "Fast Track Pro ASIO"
Root: HKLM64; Subkey: "SOFTWARE\ASIO\Fast Track Pro ASIO"; ValueType: string; ValueName: "CLSID"; ValueData: "{{#Id}"; Flags: uninsdeletekey
Root: HKLM64; Subkey: "SOFTWARE\ASIO\Fast Track Pro ASIO"; ValueType: string; ValueName: "Description"; ValueData: "Fast Track Pro ASIO"
Root: HKLM32; Subkey: "{#ClassKey}"; ValueType: string; ValueData: "Fast Track Pro ASIO"; Flags: uninsdeletekey
Root: HKLM32; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueData: "{app}\x86\OA FT MAUSB ASIO.dll"
Root: HKLM32; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"
Root: HKLM64; Subkey: "{#ClassKey}"; ValueType: string; ValueData: "Fast Track Pro ASIO"; Flags: uninsdeletekey
Root: HKLM64; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueData: "{app}\OA FT MAUSB ASIO.dll"
Root: HKLM64; Subkey: "{#ClassKey}\InprocServer32"; ValueType: string; ValueName: "ThreadingModel"; ValueData: "Apartment"

[Run]
Filename: "{app}\{#Exe}"; Description: "Open the control panel"; Flags: postinstall nowait skipifsilent runasoriginaluser

[Code]
const
  Service = 'FastTrackProAudioDevMon';
  Signer = '43CD22ED7C6406A33B3BD1C98818EB365733BF6F';
  Publishers = 'SOFTWARE\Microsoft\SystemCertificates\TrustedPublisher\Certificates\';
  Ours = 'SOFTWARE\OpenAudio\OA FT MAUSB';
  Unit_ = 'USB\VID_0763&PID_2012';
  Uninstalls = 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall';
  Page = 'https://support.microsoft.com/topic/ecd2a78c-750c-415d-93f2-e37302ce0443';

var
  Restart: Boolean;

function CM_Locate_DevNodeW(var Node: DWORD; Id: String; Flags: DWORD): DWORD; external 'CM_Locate_DevNodeW@cfgmgr32.dll stdcall setuponly';
function CM_Get_DevNode_Status(var Status, Problem: DWORD; Node, Flags: DWORD): DWORD; external 'CM_Get_DevNode_Status@cfgmgr32.dll stdcall setuponly';

function Run(const Name, Args: String): Integer;
begin
  if not Exec(ExpandConstant('{sys}\') + Name, Args, '', SW_HIDE, ewWaitUntilTerminated, Result) then Result := -1;
  Log(Format('%s %s: %d', [Name, Args, Result]));
end;

{ Microsoft's Visual C++ 2005 libraries, with MFC: M-Audio's programs need them and Windows does not bring them }
function NeedsRuntime(Kind: String): Boolean;
var F: TFindRec;
begin
  Result := not FindFirst(ExpandConstant('{win}\WinSxS\Fusion\') + Kind + '_microsoft.vc80.mfc_1fc8b3b9a1e18e3b*', F);
  if not Result then FindClose(F) else begin
    Result := not FindFirst(ExpandConstant('{win}\WinSxS\') + Kind + '_microsoft.vc80.mfc_1fc8b3b9a1e18e3b*', F);
    if not Result then FindClose(F);
  end;
end;

{ Ends what runs from our folder, and nothing else: other M-Audio units have a DriverInterface.exe too }
procedure EndOurs;
var Wmi, All, P: Variant; I: Integer; Path: String;
begin
  Run('net.exe', 'stop ' + Service);
  try
    Wmi := CreateOleObject('WbemScripting.SWbemLocator'); Wmi := Wmi.ConnectServer('.', 'root\cimv2');
    All := Wmi.ExecQuery('SELECT * FROM Win32_Process WHERE Name=''OA FT MAUSB.exe'' OR Name=''DriverInterface.exe'' OR Name=''AudioDevMon.exe''');
    for I := 0 to All.Count - 1 do begin
      P := All.ItemIndex(I);
      if not VarIsNull(P.ExecutablePath) then begin
        Path := P.ExecutablePath;
        if Pos(Lowercase(ExpandConstant('{app}\')), Lowercase(Path)) = 1 then begin Log('ended: ' + Path); P.Terminate(); end;
      end;
    end;
  except
    Log('processes: ' + GetExceptionMessage);
  end;
  Sleep(500);
end;

{ M-Audio's own installation of this unit: its entries under "installed programs" }
function Official(Remove: Boolean): String;
var Roots: array[0..1] of Integer; Keys: TArrayOfString; R, I, Code: Integer; Key, Name, Command: String; Msi: Cardinal;
begin
  Result := ''; Roots[0] := HKLM64; Roots[1] := HKLM32;
  for R := 0 to 1 do if RegGetSubkeyNames(Roots[R], Uninstalls, Keys) then
    for I := 0 to GetArrayLength(Keys) - 1 do begin
      Key := Uninstalls + '\' + Keys[I];
      if RegQueryStringValue(Roots[R], Key, 'DisplayName', Name) and (Pos('M-Audio Fast Track Pro', Name) = 1) and (Pos(Name, Result) = 0) then begin
        Result := Result + Name + #13#10;
        if Remove then begin
          Msi := 0; RegQueryDWordValue(Roots[R], Key, 'WindowsInstaller', Msi);
          if Msi = 1 then begin
            Code := Run('msiexec.exe', '/x ' + Keys[I] + ' /qn /norestart'); if Code = 3010 then Restart := True;
          end else if RegQueryStringValue(Roots[R], Key, 'UninstallString', Command) then begin
            Exec(ExpandConstant('{cmd}'), '/c "' + Command + '"', '', SW_SHOW, ewWaitUntilTerminated, Code); Log(Command + ': ' + IntToStr(Code));
          end;
        end;
      end;
    end;
end;

function UpdateReadyMemo(Space, NewLine, UserInfo, Dir, Kind, Components, Group, Tasks: String): String;
begin
  Result := 'Install:' + NewLine + Space + 'M-Audio Fast Track Pro driver 6.1.11' + NewLine + Space + 'OA FT MAUSB control panel {#Version}';
  if NeedsRuntime('x86') or NeedsRuntime('amd64') then Result := Result + NewLine + Space + 'Microsoft Visual C++ 2005 libraries';
  if WizardIsTaskSelected('desktop') then Result := Result + NewLine + Space + 'A desktop shortcut for the panel';
  if Official(False) <> '' then Result := Result + NewLine + NewLine + 'Remove:' + NewLine + Space + Trim(Official(False));
end;

function PageOpened(const Text: String): Boolean;
var Code: Integer;
begin
  Result := SuppressibleMsgBox(Text, mbError, MB_YESNO, IDNO) = IDYES;
  if Result then ShellExec('open', Page, '', '', SW_SHOW, ewNoWait, Code);
end;

function InitializeSetup: Boolean;
begin
  Result := True;
  if FileExists(ExpandConstant('{sys}\CodeIntegrity\CiPolicies\Active\') + '{8F9CB695-5D48-48D6-A329-7202B44607E3}.cip') then
    Result := not PageOpened('Windows on this PC blocks older drivers, and the Fast Track Pro''s is one of them.' + #13#10#13#10 + 'Open Microsoft''s page about it? Choose No to install anyway.');
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := ''; EndOurs; Official(True);
end;

procedure Say(const Text: String);
begin
  WizardForm.StatusLabel.Caption := Text; WizardForm.FilenameLabel.Caption := ''; WizardForm.Refresh;
end;

{ 0: no unit connected, or it runs; else Windows' problem number }
function UnitProblem: DWORD;
var Ids: TArrayOfString; I: Integer; Node, Status, Problem: DWORD;
begin
  Result := 0;
  if RegGetSubkeyNames(HKLM64, 'SYSTEM\CurrentControlSet\Enum\' + Unit_, Ids) then
    for I := 0 to GetArrayLength(Ids) - 1 do
      if (CM_Locate_DevNodeW(Node, Unit_ + '\' + Ids[I], 0) = 0) and (CM_Get_DevNode_Status(Status, Problem, Node, 0) = 0) then begin
        Log(Format('unit %s: status %x, problem %d', [Ids[I], Status, Problem])); if Problem <> 0 then Result := Problem;
      end;
end;

procedure Fail(const What: String; Code: Integer);
begin
  SuppressibleMsgBox(What + ' (' + IntToStr(Code) + ').', mbError, MB_OK, IDOK);
end;

procedure CurStepChanged(Step: TSetupStep);
var Code, I: Integer; Kind: String;
begin
  if Step <> ssPostInstall then exit;
  for I := 0 to 1 do begin
    if I = 0 then Kind := 'x86' else Kind := 'x64';
    if FileExists(ExpandConstant('{tmp}\vcredist_') + Kind + '.exe') then begin
      Say('Installing Microsoft''s libraries...');
      if not Exec(ExpandConstant('{tmp}\vcredist_') + Kind + '.exe', '/Q', '', SW_HIDE, ewWaitUntilTerminated, Code) then Code := -1;
      Log('vcredist_' + Kind + ': ' + IntToStr(Code)); if Code = 3010 then Restart := True else if Code <> 0 then Fail('Microsoft''s libraries could not be installed', Code);
    end;
  end;
  Say('Installing the driver...');
  if not RegKeyExists(HKLM64, Publishers + Signer) then
    if Run('certutil.exe', '-f -addstore TrustedPublisher "' + ExpandConstant('{tmp}\avid.cer') + '"') = 0 then RegWriteDWordValue(HKLM64, Ours, 'Certificate', 1);
  Code := Run('pnputil.exe', '/add-driver "' + ExpandConstant('{app}\driver\MAudioFastTrackPro.inf') + '" /install');
  if Code = 3010 then Restart := True;
  if (Code = 0) or (Code = 259) or (Code = 3010) then begin
    for I := 1 to 10 do begin Sleep(500); if UnitProblem = 0 then break; end;
    if (UnitProblem <> 0) and not Restart then PageOpened('Windows does not start the Fast Track Pro''s driver (problem ' + IntToStr(UnitProblem) + ').' + #13#10#13#10 + 'Open Microsoft''s page about blocked drivers?');
  end else PageOpened('Windows refused the Fast Track Pro''s driver (' + IntToStr(Code) + ').' + #13#10#13#10 + 'Open Microsoft''s page about blocked drivers?');
  Say('Starting the service...');
  if RegKeyExists(HKLM64, 'SYSTEM\CurrentControlSet\Services\' + Service) then Kind := 'config' else Kind := 'create';
  Code := Run('sc.exe', Kind + ' ' + Service + ' binPath= "\"' + ExpandConstant('{app}\x86\AudioDevMon.exe') + '\"" start= auto DisplayName= "Fast Track Pro Audio Device Monitor"');
  if Code = 0 then begin
    Run('sc.exe', 'description ' + Service + ' "Finds the Fast Track Pro when it is plugged in. M-Audio, installed by OpenAudio FT MAUSB."'); Code := Run('net.exe', 'start ' + Service);
  end;
  if Code <> 0 then Fail('The service that finds the Fast Track Pro did not start', Code);
end;

function NeedRestart: Boolean;
begin
  Result := Restart;
end;

{ The driver's package in Windows' own store, under the name Windows gave it }
procedure RemoveDriver;
var F: TFindRec; Text: AnsiString; Folder: String;
begin
  Folder := ExpandConstant('{win}\INF\');
  if FindFirst(Folder + 'oem*.inf', F) then begin
    repeat
      if LoadStringFromFile(Folder + F.Name, Text) and (Pos('MAudioFastTrackPro.cat', Text) > 0) then
        if Run('pnputil.exe', '/delete-driver ' + F.Name + ' /uninstall /force') = 3010 then Restart := True;
    until not FindNext(F);
    FindClose(F);
  end;
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var Added: Cardinal;
begin
  if Step <> usUninstall then exit;
  EndOurs; Run('sc.exe', 'delete ' + Service); RemoveDriver;
  Added := 0; RegQueryDWordValue(HKLM64, Ours, 'Certificate', Added);
  if Added = 1 then Run('certutil.exe', '-delstore TrustedPublisher ' + Signer);
  RegDeleteKeyIncludingSubkeys(HKLM64, Ours); RegDeleteKeyIfEmpty(HKLM64, 'SOFTWARE\OpenAudio');
end;

function UninstallNeedRestart: Boolean;
begin
  Result := Restart;
end;
