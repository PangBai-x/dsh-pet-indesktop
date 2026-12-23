; 鲸鱼娘桌宠 C++ 版 Windows 安装包（M4-T9-1）。
; 源目录 = cpp/build/deploy（由 cpp/scripts/package_windows.py 组装：windeployqt
; + FFmpeg/ONNXRuntime DLL + 许可文件 + resources/rapidocr_models（含 SHA256SUMS））。
; 版本由打包脚本经 /DMyAppVersion 注入（取自 cpp/CMakeLists.txt project VERSION），
; 本文件不需要随版本改动。
; 编码约定与旧 Python 安装包一致：UTF-8 BOM + CRLF。

#define MyAppNameEn "whale-pet-cpp"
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
UninstallDisplayIcon={app}\{#MyAppNameEn}.exe
LicenseFile=..\..\LICENSE
; 桌宠是常驻小工具：不查询 RestartManager（非交互/静默升级时 CloseApplications=yes
; 会卡在 RmStartSession），冲突文件由 ignoreversion 直接覆盖、重启后自然生效。
CloseApplications=no
RestartApplications=no

[Messages]
; 安装前提示：旧 Python 版桌宠与本包数据目录隔离，并存不冲突。

[Files]
Source: "..\build\deploy\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\{#MyAppNameEn}"; Filename: "{app}\{#MyAppNameEn}.exe"
Name: "{group}\{#MyAppNameEn} 卸载"; Filename: "{uninstallexe}"

[Run]
Filename: "{app}\{#MyAppNameEn}.exe"; Description: "启动 {#MyAppNameEn}"; Flags: nowait postinstall skipifsilent
