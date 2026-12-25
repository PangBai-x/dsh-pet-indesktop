; 鲸鱼娘桌宠 C++ 版 Windows 安装包（M4-T9-1 / M4-T65）。
; 源目录 = cpp/build/deploy（由 cpp/scripts/package_windows.py 组装：windeployqt
; + FFmpeg/ONNXRuntime DLL + 许可文件 + resources/rapidocr_models（含 SHA256SUMS））。
; 版本由打包脚本经 /DMyAppVersion 注入（取自 cpp/CMakeLists.txt project VERSION），
; 本文件不需要随版本改动。
; 编码约定与旧 Python 安装包一致：UTF-8 BOM + CRLF。

#define MyAppNameEn "whale-pet-cpp"
#define MyAppExeName "whale-pet-cpp.exe"
#ifndef MyAppVersion
#define MyAppVersion "0.0.0"
#endif

[Setup]
AppId={{4666F451-B2F2-4A32-ABCF-A66DE6BA1841}
AppName={#MyAppNameEn}
AppVersion={#MyAppVersion}
AppVerName=whale-pet-cpp {#MyAppVersion}
DefaultDirName={localappdata}\Programs\{#MyAppNameEn}
DefaultGroupName={#MyAppNameEn}
; 按用户安装（不需要管理员权限），与桌宠个人软件定位一致。
PrivilegesRequired=lowest
OutputDir=..\build\package
OutputBaseFilename={#MyAppNameEn}-{#MyAppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesInstallIn64BitMode=x64compatible
UninstallDisplayIcon={app}\{#MyAppExeName}
LicenseFile=..\..\LICENSE
; 桌宠是常驻小工具：不查询 RestartManager（非交互/静默升级时 CloseApplications=yes
; 会卡在 RmStartSession），由下方 [Code] 的 PrepareToInstall / InitializeUninstall
; 先结束运行中的本变体进程再覆盖/删除文件。
CloseApplications=no
RestartApplications=no

[Messages]
; 安装前提示：旧 Python 版桌宠与本包数据目录隔离，并存不冲突。

[Files]
Source: "..\build\deploy\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\{#MyAppNameEn}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{#MyAppNameEn} 卸载"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "启动 {#MyAppNameEn}"; Flags: nowait postinstall skipifsilent

[Code]
{ M4-T65：安装/卸载前结束运行中的本变体进程，避免 Windows 文件锁导致覆盖失败或
  卸载残留；卸载时在删除 exe 之前先调用 exe 自身的 --uninstall-cleanup。
  只按当前变体唯一 exe 名结束，不碰同机 Python 版或其他变体。 }

function IsProcessRunning(const ExeName: String): Boolean;
var
  ResultCode: Integer;
begin
  Result := False;
  { tasklist 默认表格会截断长 exe 名，必须用 CSV 输出保留完整 image name。 }
  if Exec(ExpandConstant('{sys}\cmd.exe'),
    '/C tasklist /FI "IMAGENAME eq ' + ExeName
    + '" /FO CSV /NH | findstr /I /C:"' + ExeName
    + '" >nul', '', SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    Result := ResultCode = 0;
end;

function StopProcessQuiet(const ExeName: String): Boolean;
var
  ResultCode: Integer;
  Attempt: Integer;
begin
  Result := True;
  if not IsProcessRunning(ExeName) then
    exit;
  Log('whale-pet-cpp: running instance detected, stopping: ' + ExeName);
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /T /IM "' + ExeName + '"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  for Attempt := 1 to 20 do
  begin
    if not IsProcessRunning(ExeName) then
    begin
      Log('whale-pet-cpp: running instance stopped');
      exit;
    end;
    Sleep(250);
  end;
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM "' + ExeName + '"',
    '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(500);
  if IsProcessRunning(ExeName) then
  begin
    Log('whale-pet-cpp: could not stop running instance: ' + ExeName);
    Result := False;
  end;
end;

function StopRunningAppQuiet(): Boolean;
begin
  Result := StopProcessQuiet('{#MyAppExeName}');
end;

function StopRunningApp(): Boolean;
begin
  Result := StopRunningAppQuiet();
  if not Result then
    SuppressibleMsgBox('桌宠仍在运行。请先从系统托盘退出桌宠，然后重新运行卸载程序。',
      mbError, MB_OK, IDOK);
end;

function InitializeUninstall(): Boolean;
begin
  Result := StopRunningApp();
end;

{ 升级安装时旧 exe 正占着文件，MoveFile 会报「错误代码 5 拒绝访问」。
  返回非空字符串 = Inno 中止安装并显示这条错误。 }
function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not StopRunningAppQuiet() then
    Result := '桌宠仍在运行，无法继续安装。请先从系统托盘退出桌宠，然后重新运行安装程序。';
end;

{ 卸载清理必须在删除 exe 之前跑：exe 一旦被删，清理实现就没了。
  - /PURGE=1 彻底清理；/PURGE=0 保留配置；
  - 交互式卸载询问一次（默认「是」=保留，避免误删）；
  - 静默卸载按默认「保留」走。
  保留模式：删自启项 / Claude hooks / DSH 桥接插件，数据与凭据保留；
  彻底清理模式：追加删除当前变体数据目录、系统凭据、产品临时缓存、全局桥接事件目录。
  注：本 .iss 存为 UTF-8 带 BOM，Inno Setup 6 据此识别 UTF-8 中文提示。 }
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
    Log('whale-pet-cpp uninstall cleanup skipped: executable not found: ' + CleanupExe);
    exit;
  end;

  PurgeParam := ExpandConstant('{param:purge|}');
  if PurgeParam = '1' then
    Purge := True
  else if PurgeParam = '0' then
    Purge := False
  else
    Purge := SuppressibleMsgBox(
      '是否保留个人设置、聊天记录、角色与已保存的凭据，以便日后重新安装时继续使用？'
      + #13#10 + #13#10
      + '是：保留个人数据（推荐）。' + #13#10
      + '否：彻底清理所有内容，包括个人数据、应用缓存、已保存的凭据、'
      + 'Claude hooks 与 DSH 桥接插件。',
      mbConfirmation, MB_YESNO, IDYES) = IDNO;

  if Purge then
  begin
    CleanupArgs := '--uninstall-cleanup --purge';
    Log('whale-pet-cpp uninstall: personal data will NOT be kept (purge mode)');
  end
  else
  begin
    CleanupArgs := '--uninstall-cleanup';
    Log('whale-pet-cpp uninstall: personal data will be kept');
  end;

  WorkDir := ExpandConstant('{%TEMP}');
  if (WorkDir = '') or (not DirExists(WorkDir)) then
    WorkDir := ExpandConstant('{app}');
  if Exec(CleanupExe, CleanupArgs, WorkDir,
          SW_HIDE, ewWaitUntilTerminated, ResultCode) then
  begin
    if ResultCode = 0 then
      Log('whale-pet-cpp uninstall cleanup finished (exit 0)')
    else
    begin
      Log('whale-pet-cpp uninstall cleanup failed for some steps (exit '
        + IntToStr(ResultCode) + ')');
      SuppressibleMsgBox('桌宠卸载清理未完全成功（退出码 '
        + IntToStr(ResultCode) + '）。开机自启、Claude hooks、DSH 桥接插件、'
        + '已保存的凭据、缓存或个人数据可能仍有残留；详情见配置目录下的'
        + ' uninstall-cleanup.log 或临时目录下的 whale-pet-uninstall-cleanup.log。',
        mbError, MB_OK, IDOK);
    end;
  end
  else
  begin
    Log('whale-pet-cpp uninstall cleanup could not start: ' + SysErrorMessage(ResultCode));
    SuppressibleMsgBox('无法运行桌宠卸载清理程序：'
      + SysErrorMessage(ResultCode), mbError, MB_OK, IDOK);
  end;
end;
