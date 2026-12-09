#ifndef PayloadDir
  #error PayloadDir must point to the installer staging directory.
#endif
#ifndef OutputPath
  #error OutputPath must point to the installer output directory.
#endif
#define AppExe "NotchDock.exe"
#define AppVersion GetVersionNumbersString(PayloadDir + "\" + AppExe)

[Setup]
AppId={{AC0AE498-BF46-4E42-87AF-70293EC7250C}
AppName=NotchDock
AppVersion={#AppVersion}
AppPublisher=NotchDock
LicenseFile=..\LICENSE
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\NotchDock
PrivilegesRequired=lowest
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
MinVersion=10.0.17763
DisableProgramGroupPage=yes
CloseApplications=no
RestartApplications=no
OutputDir={#OutputPath}
OutputBaseFilename=NotchDock-Setup-{#AppVersion}-x64
SetupIconFile=..\NotchDock\src\notchdock.ico
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "german"; MessagesFile: "compiler:Languages\German.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[CustomMessages]
german.DesktopShortcut=Desktop-Verknüpfung erstellen
english.DesktopShortcut=Create a desktop shortcut
german.StartMenuShortcut=Eintrag im Startmenü erstellen
english.StartMenuShortcut=Create a Start menu shortcut
german.Autostart=NotchDock bei der Windows-Anmeldung starten
english.Autostart=Start NotchDock at Windows sign-in
german.Launch=NotchDock starten
english.Launch=Start NotchDock
german.CloseFailed=NotchDock oder sein Taskleisten-Helfer wurde nicht beendet. Schließe NotchDock regulär und versuche es erneut.
english.CloseFailed=NotchDock or its taskbar recovery helper did not exit. Close NotchDock normally and try again.
german.TrayFailed=Die Windows-Taskleiste konnte nicht wieder eingeblendet werden. Stelle sie wieder her und versuche es erneut.
english.TrayFailed=The Windows taskbar could not be shown again. Restore it and try again.
german.MediaMissing=Windows Media Foundation fehlt. Installiere unter Windows N zuerst das Media Feature Pack.
english.MediaMissing=Windows Media Foundation is missing. On Windows N, install the Media Feature Pack first.
german.AutostartFailed=Die Autostart-Einstellung konnte nicht bearbeitet werden.
english.AutostartFailed=The startup setting could not be changed.
german.RemovePreferences=Auch gespeicherte Einstellungen, Launcher-Verknüpfungen, angeheftete Apps und gekoppelte Geräte für dieses Windows-Konto löschen?
english.RemovePreferences=Also remove saved settings, launcher shortcuts, pinned apps and paired devices for this Windows account?
german.RemovePreferencesFailed=Einige NotchDock-Einstellungen konnten nicht aus der Registry entfernt werden.
english.RemovePreferencesFailed=Some NotchDock settings could not be removed from the registry.

[Tasks]
Name: "startmenu"; Description: "{cm:StartMenuShortcut}"
Name: "desktopicon"; Description: "{cm:DesktopShortcut}"; Flags: unchecked
Name: "autostart"; Description: "{cm:Autostart}"; Flags: unchecked

[Files]
Source: "{#PayloadDir}\{#AppExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"

[Icons]
Name: "{userprograms}\NotchDock"; Filename: "{app}\{#AppExe}"; Tasks: startmenu
Name: "{userdesktop}\NotchDock"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:Launch}"; Flags: nowait postinstall skipifsilent; BeforeInstall: ReleaseInstance

[Code]
const
  { Legacy class name also identifies versions already installed before the source folder rename. }
  MainWindowClass = 'IslandOverlay.Window';
  InstanceMutex = 'Local\NotchDock.Instance';
  TrayWindowClass = 'Shell_TrayWnd';
  RunKey = 'Software\Microsoft\Windows\CurrentVersion\Run';
  RunValue = 'Komma'; { Shared with NotchDock settings. }
  WM_CLOSE = $0010;
  SW_SHOWNOACTIVATE = 4;
  ERROR_ALREADY_EXISTS = 183;

var
  Reservation: THandle;

function CreateMutex(Attributes: Integer; Own: Integer; Name: string): THandle;
  external 'CreateMutexW@kernel32.dll stdcall';
function LastWin32Error: Cardinal;
  external 'GetLastError@kernel32.dll stdcall';
function CloseHandle(Handle: THandle): Integer;
  external 'CloseHandle@kernel32.dll stdcall';
function PostMessage(Window: HWND; Msg: Cardinal; WParam, LParam: Integer): Integer;
  external 'PostMessageW@user32.dll stdcall';
function WindowVisible(Window: HWND): Integer;
  external 'IsWindowVisible@user32.dll stdcall';
function ShowWindowAsync(Window: HWND; Command: Integer): Integer;
  external 'ShowWindowAsync@user32.dll stdcall';

procedure ReleaseInstance;
begin
  if Reservation <> 0 then
  begin
    CloseHandle(Reservation);
    Reservation := 0;
  end;
end;

function ReserveInstance: Boolean;
var
  Error: Cardinal;
begin
  if Reservation = 0 then
  begin
    Reservation := CreateMutex(0, 0, InstanceMutex);
    Error := LastWin32Error;
    if Error = ERROR_ALREADY_EXISTS then
      ReleaseInstance;
  end;
  Result := Reservation <> 0;
end;

function CloseNotchDock(EnsureTray: Boolean): string;
var
  Main, LastPosted, Tray: HWND;
  Attempt: Integer;
  WasRunning, NeedTray: Boolean;
begin
  Result := CustomMessage('CloseFailed');
  LastPosted := 0;
  WasRunning := False;
  { Wait up to 30 seconds. The recovery process also holds the instance mutex. }
  for Attempt := 0 to 120 do
  begin
    Main := FindWindowByClassName(MainWindowClass);
    if Main <> 0 then
    begin
      WasRunning := True;
      if (Main <> LastPosted) and (PostMessage(Main, WM_CLOSE, 0, 0) <> 0) then
        LastPosted := Main;
    end
    else if ReserveInstance then
      Break
    else
      WasRunning := True;
    if Attempt < 120 then Sleep(250);
  end;
  if Reservation = 0 then Exit;

  Result := '';
  NeedTray := WasRunning or EnsureTray;
  if not NeedTray then Exit;
  { The instance and its helper have exited. Allow the asynchronous shell show to settle. }
  for Attempt := 0 to 20 do
  begin
    Tray := FindWindowByClassName(TrayWindowClass);
    if (Tray <> 0) and (WindowVisible(Tray) <> 0) then Exit;
    Sleep(100);
  end;
  if Tray <> 0 then
  begin
    Log('Applying the native taskbar visibility fallback after NotchDock exited.');
    ShowWindowAsync(Tray, SW_SHOWNOACTIVATE);
    for Attempt := 0 to 20 do
    begin
      if WindowVisible(Tray) <> 0 then Exit;
      Sleep(100);
    end;
  end;
  Result := CustomMessage('TrayFailed');
  ReleaseInstance;
end;

function InitializeSetup: Boolean;
begin
  Result := FileExists(ExpandConstant('{sys}\MFPlat.dll')) and
            FileExists(ExpandConstant('{sys}\MFReadWrite.dll')) and
            FileExists(ExpandConstant('{sys}\MF.dll'));
  if not Result then SuppressibleMsgBox(CustomMessage('MediaMissing'), mbError, MB_OK, IDOK);
end;

function PrepareToInstall(var NeedsRestart: Boolean): string;
begin
  Result := CloseNotchDock(False);
end;

function RemoveOwnedAutostart: Boolean;
var
  Item, Exe: string;
begin
  Result := True;
  Exe := ExpandConstant('{app}\{#AppExe}');
  if RegQueryStringValue(HKCU, RunKey, RunValue, Item) and
     ((CompareText(Trim(Item), '"' + Exe + '"') = 0) or (CompareText(Trim(Item), Exe) = 0)) then
    Result := RegDeleteValue(HKCU, RunKey, RunValue);
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Success: Boolean;
begin
  if CurStep <> ssPostInstall then Exit;
  if WizardIsTaskSelected('autostart') then
    Success := RegWriteStringValue(HKCU, RunKey, RunValue, ExpandConstant('"{app}\{#AppExe}"'))
  else
    Success := RemoveOwnedAutostart;
  if not Success then
    SuppressibleMsgBox(CustomMessage('AutostartFailed'), mbError, MB_OK, IDOK);
end;

var
  RemovePreferences: Boolean;

function DeletePreferenceKey(const Name: string): Boolean;
var
  Key: string;
begin
  Key := 'Software\IslandOverlay\' + Name;
  Result := not RegKeyExists(HKCU, Key);
  if not Result then Result := RegDeleteKeyIncludingSubkeys(HKCU, Key);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Problem: string;
  Success: Boolean;
begin
  if CurUninstallStep = usUninstall then begin
    Problem := CloseNotchDock(True);
    if Problem <> '' then RaiseException(Problem);
    if not RemoveOwnedAutostart then RaiseException(CustomMessage('AutostartFailed'));
    if not UninstallSilent then
      RemovePreferences := SuppressibleMsgBox(CustomMessage('RemovePreferences'),
        mbConfirmation, MB_YESNO or MB_DEFBUTTON2, IDNO) = IDYES;
  end else if (CurUninstallStep = usPostUninstall) and RemovePreferences then begin
    Success := DeletePreferenceKey('Appearance');
    if not DeletePreferenceKey('Launcher') then Success := False;
    if not DeletePreferenceKey('Taskbar') then Success := False;
    if not DeletePreferenceKey('PhoneShare') then Success := False;
    if not Success then
      SuppressibleMsgBox(CustomMessage('RemovePreferencesFailed'), mbError, MB_OK, IDOK);
  end;
end;
procedure DeinitializeSetup;
begin
  ReleaseInstance;
end;

procedure DeinitializeUninstall;
begin
  ReleaseInstance;
end;
