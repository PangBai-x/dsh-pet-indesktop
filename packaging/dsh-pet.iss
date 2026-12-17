; -*- mode: ini -*-
; Generic whale-pet onedir installer (Inno Setup 6, fork 独立身份)
;
; 身份隔离说明：AppId / 安装目录 / 快捷方式名 / 显示名全部使用 fork 专属值，
; 与上游 dsh-pet-standalone 互不识别；同一台机器上可并存，不会互相覆盖安装，
; 卸载一边也不影响另一边。
;
; Compile (defaults build the webm-chat variant):
;   E:\tools\InnoSetup6\ISCC.exe packaging\dsh-pet.iss
;
; Other variants (override defines on the command line):
;   E:\tools\InnoSetup6\ISCC.exe /DMyAppShortName=whale-pet-standalone-webm `
;       /DMyAppExeName=whale-pet-standalone-webm.exe `
;       /DMyAppDir=..\dist-onedir\whale-pet-standalone-webm `
;       /DMyAppId=xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx `
;       /DMyAppDisplay="Whale Pet (WebM)" packaging\dsh-pet.iss
;
; Output: dist-onedir\<shortname>-setup.exe

#ifndef MyAppShortName
#define MyAppShortName "whale-pet-standalone-webm-chat"
#endif
#ifndef MyAppExeName
#define MyAppExeName "whale-pet-standalone-webm-chat.exe"
#endif
#ifndef MyAppDir
#define MyAppDir "..\dist-onedir\whale-pet-standalone-webm-chat"
#endif
#ifndef MyAppId
; NOTE: value must include the double-brace escaping required by AppId ({{GUID})
; fork 专属 AppId（与上游 {{3424d6cc-...}} 不同）：装 fork 不会检测/覆盖上游安装。
#define MyAppId "{{e35c4f78-1581-45c6-be60-f875cab84a40}"
#endif
#ifndef MyAppDisplay
#define MyAppDisplay "Whale Pet (WebM Chat)"
#endif
#ifndef MyAppVersion
; 默认版本与 pet/__init__.py 的 __version__ 一致；CI 构建时通过
; /DMyAppVersion=<版本> 从单一来源注入（见 build-windows.yml）。
#define MyAppVersion "4.4.61"
#endif

[Setup]
AppId={#MyAppId}
AppName={#MyAppDisplay}
AppVersion={#MyAppVersion}
AppPublisher=PangBai-x
; 安装包图标（待机封面帧生成，scripts/make_icon.py）
SetupIconFile=..\assets\icon.ico
; Per-user install, no admin needed; user may pick any drive in the wizard
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\{#MyAppShortName}
; 用户在安装向导里选中的目录就是最终安装目录：不再在所选目录下自动追加一层
; 产品名子目录（AppendDefaultDirName 默认 yes 会追加，实测用户选 D:\apps 后
; 被装成 D:\apps\whale-pet-standalone-webm-chat，不符合预期）。默认路径已含
; 产品短名，不改路径时仍装在 Programs\<产品名> 下。
AppendDefaultDirName=no
DisableProgramGroupPage=yes
OutputDir=..\dist-onedir
OutputBaseFilename={#MyAppShortName}-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; 在线更新会以静默方式覆盖现有 onedir；由 Inno 负责关闭占用文件的旧进程。
CloseApplications=yes
CloseApplicationsFilter=*.exe
RestartApplications=no
UninstallDisplayName={#MyAppDisplay}

[Languages]
Name: "chinesesimp"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#MyAppDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#MyAppDisplay}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppDisplay}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppDisplay}}"; Flags: nowait postinstall

; 注：这里刻意没有 [UninstallDelete]。
; 旧版有一条 `Type: filesandordirs; Name: "{app}\_MEI*"`，是按名字通配删除——
; `_MEI数字` 是 PyInstaller 的解包目录命名，安装目录里出现的同名目录并不保证是
; 本产品的（任何以本目录为工作目录启动的 onefile 程序都会在这里解包）。没有归属
; 证据就不删：本产品自己的 onefile 运行目录由 pet/runtime_cleanup.py 按归属标记
; 清理（见下方 [Code] 的卸载清理调用）。

[Code]
{ 卸载前先结束正在运行的桌宠进程：Windows 下运行中的 exe 会占着安装目录里的
  文件，直接卸载会删不干净。只按当前变体的 exe 名结束（名字按变体唯一），
  多开实例 / 设置页独立进程 / 子进程树一并结束，不碰同机其他变体与上游版本。 }
function IsProcessRunning(const ExeName: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := False;
  { tasklist 默认表格会把过长的 exe 名截断到 25 字符，必须用 CSV 输出保留
    完整 image name，再由 findstr 找它：命中返回 0（还在运行），无匹配返回 1
    （INFO 行不含 exe 名）。不依赖系统语言，也不读临时文件。 }
  if Exec(ExpandConstant('{sys}\cmd.exe'),
    '/C tasklist /FI "IMAGENAME eq ' + ExeName
    + '" /FO CSV /NH | findstr /I /C:"' + ExeName
    + '" >nul', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := ResultCode = 0;
end;

function StopRunningApp(): Boolean;
var
  ExeName: String;
  ResultCode: Integer;
  Attempt: Integer;
begin
  ExeName := '{#MyAppExeName}';
  Result := True;
  if not IsProcessRunning(ExeName) then
    exit;
  Log('whale-pet uninstall: running instance detected, stopping: ' + ExeName);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM "' + ExeName + '"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  for Attempt := 1 to 20 do
  begin
    if not IsProcessRunning(ExeName) then
    begin
      Log('whale-pet uninstall: running instance stopped');
      exit;
    end;
    Sleep(250);
  end;
  { 进程树杀不掉（例如桌宠以管理员权限运行而卸载器未提权）：再试一次并中止
    卸载，避免在程序仍占用文件时删出半残安装目录。 }
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM "' + ExeName + '"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(500);
  if IsProcessRunning(ExeName) then
  begin
    Log('whale-pet uninstall: could not stop running instance: ' + ExeName);
    SuppressibleMsgBox('Whale Pet is still running. Please exit it from the system'
      + ' tray and run the uninstaller again.', mbError, MB_OK, IDOK);
    Result := False;
  end;
end;

function InitializeUninstall(): Boolean;
begin
  Result := StopRunningApp();
end;

{ 卸载清理必须在删除 exe 之前跑：exe 一旦被删，清理实现就没了。
  usUninstall 是卸载流程里最早的步骤，此处的 Exec 先于文件删除。
  是否保留用户配置：
  - 命令行 /PURGE=1 直接彻底清理；/PURGE=0 直接保留配置；
  - 交互式卸载询问一次（默认「是」=保留，避免误删）；
  - 静默卸载 / 卸载器无法弹框时按默认走「保留」。
  保留模式：删自启项 / Claude hooks / DSH 桥接插件，数据目录与凭据保留；
  彻底清理模式：追加删除当前变体数据目录、系统钥匙串凭据、产品临时缓存、
  全局桥接事件目录。失败必须留痕：退出码写进卸载日志，交互式卸载还会弹提示。
  注：本 .iss 是 UTF-8 无 BOM（Inno 按 ANSI 读取），因此**字符串字面量只用 ASCII**，
  中文说明留在注释里；面向用户的详细结果由 Python 侧写进 uninstall-cleanup.log
  或临时目录下的 whale-pet-uninstall-cleanup.log。 }
procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  CleanupExe: String;
  WorkDir: String;
  ResultCode: Integer;
  PurgeParam: String;
  Purge: Boolean;
  CleanupArgs: String;
begin
  if CurUninstallStep <> usUninstall then
    exit;
  CleanupExe := ExpandConstant('{app}\{#MyAppExeName}');
  if not FileExists(CleanupExe) then
  begin
    Log('whale-pet uninstall cleanup skipped: executable not found: ' + CleanupExe);
    exit;
  end;

  PurgeParam := ExpandConstant('{param:purge|}');
  if PurgeParam = '1' then
    Purge := True
  else if PurgeParam = '0' then
    Purge := False
  else
    Purge := SuppressibleMsgBox(
      'Keep your personal settings, chat history, characters and saved credentials'
      + ' for a future reinstall?'
      + #13#10 + #13#10
      + 'Yes: keep personal data (recommended).' + #13#10
      + 'No: remove everything, including personal data, app caches, saved'
      + ' credentials, Claude hooks and the DSH bridge plugin.',
      mbConfirmation, MB_YESNO, IDYES) = IDNO;

  if Purge then
  begin
    CleanupArgs := '--uninstall-cleanup --purge';
    Log('whale-pet uninstall: personal data will NOT be kept (purge mode)');
  end
  else
  begin
    CleanupArgs := '--uninstall-cleanup';
    Log('whale-pet uninstall: personal data will be kept');
  end;

  { 工作目录先取系统临时目录：onefile 形态会用 --runtime-tmpdir 在当前目录解包，
    指到安装目录会在卸载过程中再造一个解包目录；TEMP 不可用时退回安装目录本身
    （它一定存在，因为 exe 就在那里）。 }
  WorkDir := ExpandConstant('{%TEMP}');
  if (WorkDir = '') or (not DirExists(WorkDir)) then
    WorkDir := ExpandConstant('{app}');
  if Exec(CleanupExe, CleanupArgs, WorkDir,
          SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    if ResultCode = 0 then
      Log('whale-pet uninstall cleanup finished (exit 0)')
    else
    begin
      Log('whale-pet uninstall cleanup failed for some steps (exit '
        + IntToStr(ResultCode) + ')');
      SuppressibleMsgBox('Whale Pet uninstall cleanup did not fully succeed (exit code '
        + IntToStr(ResultCode) + '). Some items (autostart, Claude hooks, the DSH'
        + ' bridge plugin, saved credentials, cached or personal data) may still be'
        + ' present; see uninstall-cleanup.log or whale-pet-uninstall-cleanup.log'
        + ' in the configuration or temp directory for details.', mbError, MB_OK, IDOK);
    end;
  end
  else
  begin
    Log('whale-pet uninstall cleanup could not start: ' + SysErrorMessage(ResultCode));
    SuppressibleMsgBox('Could not run the Whale Pet uninstall cleanup program: '
      + SysErrorMessage(ResultCode), mbError, MB_OK, IDOK);
  end;
end;
