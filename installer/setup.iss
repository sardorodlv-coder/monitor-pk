; Установщик Monitor PK
#define Ver "1.1.0"
[Setup]
AppId={{B7C1E1B4-52A5-4E0B-9A7E-6D3F0B1C5E21}
AppName=Monitor PK
AppVersion={#Ver}
AppVerName=Monitor PK {#Ver}
AppPublisher=Sardor Odilov
VersionInfoVersion={#Ver}
VersionInfoDescription=Monitor PK: установка
DefaultDirName={autopf}\Monitor PK
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=no
RestartIfNeededByRun=no
SetupIconFile=..\logo\monitor.ico
UninstallDisplayName=Monitor PK
UninstallDisplayIcon={app}\MonitorPK.exe
WizardStyle=modern dynamic
Compression=lzma2/max
SolidCompression=yes
OutputDir=..\release
OutputBaseFilename=MonitorPK_Setup_{#Ver}
[Languages]
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"
[Files]
Source: "..\build\MonitorPK.exe"; DestDir: "{app}"; Flags: ignoreversion
; номер в имени модуля меняется только вместе с самим модулем: старый может быть ещё открыт в проводнике
Source: "..\build\MonitorPKTap1.dll"; DestDir: "{app}"; Flags: onlyifdoesntexist
Source: "..\third_party\PawnIO_setup.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\third_party\modules\COPYING"; DestDir: "{app}"; DestName: "PawnIO modules license (LGPL).txt"; Flags: ignoreversion
[Icons]
Name: "{autoprograms}\Monitor PK"; Filename: "{app}\MonitorPK.exe"; Comment: "Нагрузка и температура у часов"; AppUserModelID: "Sardorodlv.MonitorPK"
[Run]
Filename: "{app}\MonitorPK.exe"; Parameters: "--install"; StatusMsg: "Ставлю датчик процессора..."; Flags: runhidden waituntilterminated
Filename: "{app}\MonitorPK.exe"; Description: "Запустить Monitor PK"; Flags: postinstall nowait runasoriginaluser
[Code]
var DelDriver: Boolean;
function PrepareToInstall(var NeedsRestart: Boolean): String;
var R: Integer;
begin
  if FileExists(ExpandConstant('{app}\MonitorPK.exe')) then
    ExecAsOriginalUser(ExpandConstant('{app}\MonitorPK.exe'), '--stop', '', SW_HIDE, ewWaitUntilTerminated, R);
  Exec(ExpandConstant('{sys}\sc.exe'), 'stop MonitorPkSensor', '', SW_HIDE, ewWaitUntilTerminated, R);
  Sleep(700);
  Result := '';
end;
function InitializeUninstall(): Boolean;
var V: Cardinal;
begin
  Result := True; DelDriver := False;
  if RegQueryDWordValue(HKLM64, 'SOFTWARE\MonitorPK', 'DriverByUs', V) and (V = 1) and not UninstallSilent then
    DelDriver := MsgBox('Удалить и драйвер датчиков PawnIO? Его поставила эта программа. Если им пользуется другая программа, например FanControl, выберите «Нет».', mbConfirmation, MB_YESNO) = IDYES;
end;
procedure CurUninstallStepChanged(S: TUninstallStep);
var R: Integer; P: String;
begin
  if S = usUninstall then begin
    Exec(ExpandConstant('{app}\MonitorPK.exe'), '--stop', '', SW_HIDE, ewWaitUntilTerminated, R);
    P := '--uninstall'; if DelDriver then P := P + ' --driver';
    Exec(ExpandConstant('{app}\MonitorPK.exe'), P, '', SW_HIDE, ewWaitUntilTerminated, R);
    RegDeleteValue(HKCU, 'Software\Microsoft\Windows\CurrentVersion\Run', 'Monitor PK');
    RegDeleteKeyIncludingSubkeys(HKCU, 'Software\MonitorPK');
  end;
end;
