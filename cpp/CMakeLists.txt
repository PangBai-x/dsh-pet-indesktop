cmake_minimum_required(VERSION 3.24)

project(whale_pet_cpp
    VERSION 0.15.97
    DESCRIPTION "鲸鱼娘桌宠 C++ (Qt 6) 重构版"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Widgets Network WebSockets Sql)
qt_standard_project_setup()

# FFmpeg（LGPL 共享开发包，8.x）：只用来解角色 webm 的 VP9+alpha（libvpx-vp9）。
# QtMultimedia 的播放器实测会丢 alpha，所以解码器直接走 libav*；运行时 DLL
# 随构建产物拷贝到可执行文件旁（部署/打包见 README）。
set(PET_FFMPEG_ROOT "" CACHE PATH "FFmpeg 共享开发包根目录（含 include/ lib/ bin/）")
if(NOT PET_FFMPEG_ROOT AND DEFINED ENV{FFMPEG_ROOT})
    file(TO_CMAKE_PATH "$ENV{FFMPEG_ROOT}" _pet_env_ffmpeg)
    set(PET_FFMPEG_ROOT "${_pet_env_ffmpeg}")
endif()
if(NOT PET_FFMPEG_ROOT AND WIN32 AND EXISTS "F:/ffmpeg/8.1/trimmed-shared/include/libavcodec/avcodec.h")
    # 裁剪版优先（M4-T9-2：avcodec 等五件套 ~7 MB，只含 matroska/vp9/mp3 链路）；
    # 完整 lgpl-shared（~126 MB）作为回退。
    set(PET_FFMPEG_ROOT "F:/ffmpeg/8.1/trimmed-shared")
endif()
if(NOT PET_FFMPEG_ROOT AND WIN32 AND EXISTS "F:/ffmpeg/8.1/lgpl-shared/include/libavcodec/avcodec.h")
    set(PET_FFMPEG_ROOT "F:/ffmpeg/8.1/lgpl-shared")
endif()
if(NOT PET_FFMPEG_ROOT OR NOT EXISTS "${PET_FFMPEG_ROOT}/include/libavcodec/avcodec.h")
    message(FATAL_ERROR
        "未找到 FFmpeg 开发包（LGPL 共享版）。请用 -DPET_FFMPEG_ROOT=<路径> 或环境变量 "
        "FFMPEG_ROOT 指定（说明见 cpp/README.md「FFmpeg 开发包」一节）。")
endif()
message(STATUS "FFmpeg root: ${PET_FFMPEG_ROOT}")

# ONNXRuntime（MIT，1.32.0 C++ 开发包）：本地 OCR（PP-OCRv6 det/rec + cls）。
# 头文件 + onnxruntime.lib + onnxruntime.dll；运行时 DLL 随构建产物拷贝到可执行
# 文件旁（部署/打包见 README）。来源与许可见 THIRD_PARTY_NOTICES.md。
set(PET_ONNXRUNTIME_ROOT "" CACHE PATH "ONNXRuntime C++ 开发包根目录（含 include/ lib/ bin/）")
if(NOT PET_ONNXRUNTIME_ROOT AND DEFINED ENV{ONNXRUNTIME_ROOT})
    file(TO_CMAKE_PATH "$ENV{ONNXRUNTIME_ROOT}" _pet_env_ort)
    set(PET_ONNXRUNTIME_ROOT "${_pet_env_ort}")
endif()
if(NOT PET_ONNXRUNTIME_ROOT AND WIN32 AND EXISTS "F:/onnxruntime/1.32.0/include/onnxruntime_cxx_api.h")
    set(PET_ONNXRUNTIME_ROOT "F:/onnxruntime/1.32.0")
endif()
if(NOT PET_ONNXRUNTIME_ROOT OR NOT EXISTS "${PET_ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR
        "未找到 ONNXRuntime C++ 开发包。请用 -DPET_ONNXRUNTIME_ROOT=<路径> 或环境变量 "
        "ONNXRUNTIME_ROOT 指定（说明见 cpp/README.md「ONNXRuntime 开发包」一节）。")
endif()
message(STATUS "ONNXRuntime root: ${PET_ONNXRUNTIME_ROOT}")

# 平台层（M4-T7 / M4-T64 / M4-T68~T70）：公共头在 src/platform/，实现按平台分目录，
# CMake 只编译当前平台目录。Windows = winmm waveOut/waveIn + Raw Input 热键 +
# Credential Manager；Linux = XDG autostart + aplay/arecord + X11 XGrabKey + libsecret；
# macOS = LaunchAgent + afplay + AudioQueue + CGEventTap + Keychain（共享纯逻辑在
# core/AutoStartSpec / core/PosixAudio / core/PosixHotkeys，Windows 侧可编译单测）。
if(WIN32)
    set(PET_PLATFORM_SOURCES
        src/platform/win/AudioOut.cpp
        src/platform/win/AudioIn.cpp
        src/platform/win/SoundPlayer.cpp
        src/platform/win/RawInputHotkeys.cpp
        src/platform/win/ScreenCapture.cpp
        src/platform/win/ForegroundWindow.cpp
        src/platform/win/CaptureExclusion.cpp
        src/platform/win/HdrCapture.cpp
        src/platform/win/MemoryTrim.cpp
        src/platform/win/AutoStart.cpp
        src/platform/win/Elevation.cpp
        src/platform/win/DockIcon.cpp
        src/platform/win/SecretStore.cpp
        src/platform/win/WindowBehavior.cpp)
elseif(APPLE)
    set(PET_PLATFORM_SOURCES
        src/platform/macos/AudioOut.cpp
        src/platform/macos/AudioIn.cpp
        src/platform/macos/SoundPlayer.cpp
        src/platform/macos/RawInputHotkeys.cpp
        src/platform/macos/ScreenCapture.cpp
        src/platform/macos/ForegroundWindow.cpp
        src/platform/macos/CaptureExclusion.cpp
        src/platform/macos/HdrCapture.cpp
        src/platform/macos/MemoryTrim.cpp
        src/platform/macos/AutoStart.cpp
        src/platform/macos/Elevation.cpp
        src/platform/macos/DockIcon.cpp
        src/platform/macos/SecretStore.cpp
        src/platform/macos/WindowBehavior.cpp)
else()
    set(PET_PLATFORM_SOURCES
        src/platform/linux/AudioOut.cpp
        src/platform/linux/AudioIn.cpp
        src/platform/linux/SoundPlayer.cpp
        src/platform/linux/RawInputHotkeys.cpp
        src/platform/linux/ScreenCapture.cpp
        src/platform/linux/ForegroundWindow.cpp
        src/platform/linux/CaptureExclusion.cpp
        src/platform/linux/HdrCapture.cpp
        src/platform/linux/MemoryTrim.cpp
        src/platform/linux/AutoStart.cpp
        src/platform/linux/Elevation.cpp
        src/platform/linux/DockIcon.cpp
        src/platform/linux/SecretStore.cpp
        src/platform/linux/WindowBehavior.cpp)
endif()

# 可复用的核心库（窗口/配置/日志/动画/后续的语音、DSH、OCR 等都挂这里，便于单测）
add_library(pet_cpp_core STATIC
    src/core/Paths.cpp
    src/core/Paths.h
    src/core/AppIcon.cpp
    src/core/AppIcon.h
    src/core/ImageLimits.cpp
    src/core/ImageLimits.h
    src/core/QtEnvSanitizer.cpp
    src/core/QtEnvSanitizer.h
    src/core/Config.cpp
    src/core/Config.h
    src/core/FullscreenPolicy.cpp
    src/core/FullscreenPolicy.h
    src/core/EdgeProbe.cpp
    src/core/EdgeProbe.h
    src/core/AnimationMenu.cpp
    src/core/AnimationMenu.h
    src/core/AnimationThumbnail.cpp
    src/core/AnimationThumbnail.h
    src/core/FunEntry.cpp
    src/core/FunEntry.h
    src/core/ClickSound.cpp
    src/core/ClickSound.h
    src/core/LegacyConfigImport.cpp
    src/core/LegacyConfigImport.h
    src/core/Physics.cpp
    src/core/Physics.h
    src/core/Movement.cpp
    src/core/Movement.h
    src/core/DshProtocol.cpp
    src/core/DshProtocol.h
    src/core/DshClient.cpp
    src/core/DshClient.h
    src/core/ChatHistoryCache.cpp
    src/core/ChatHistoryCache.h
    src/core/FileInterpret.cpp
    src/core/FileInterpret.h
    src/core/SpeechText.cpp
    src/core/SpeechText.h
    src/core/CrashDiagnostics.cpp
    src/core/CrashDiagnostics.h
    src/core/HotkeySpec.cpp
    src/core/HotkeySpec.h
    src/core/VoiceInput.cpp
    src/core/VoiceInput.h
    src/core/DshTts.cpp
    src/core/DshTts.h
    src/core/Elevation.cpp
    src/core/Elevation.h
    src/core/EdgeTts.cpp
    src/core/EdgeTts.h
    src/core/AudioClip.cpp
    src/core/AudioClip.h
    src/core/VoicePlayer.h
    src/core/VoiceChannel.cpp
    src/core/VoiceChannel.h
    src/core/ReplySpeechReader.cpp
    src/core/ReplySpeechReader.h
    src/core/ProactiveData.cpp
    src/core/ProactiveData.h
    src/core/HdrConvert.cpp
    src/core/HdrConvert.h
    src/core/AgentLinkDshState.cpp
    src/core/AgentLinkDshState.h
    src/core/AgentCompletionGuard.cpp
    src/core/AgentCompletionGuard.h
    src/core/AgentLinkAnim.cpp
    src/core/AgentLinkAnim.h
    src/core/AlertQueue.cpp
    src/core/AlertQueue.h
    src/core/AgentActivity.cpp
    src/core/AgentActivity.h
    src/core/WriterLiveness.cpp
    src/core/WriterLiveness.h
    src/core/ProactiveScreen.cpp
    src/core/ProactiveScreen.h
    src/core/ProactiveWatcher.cpp
    src/core/ProactiveWatcher.h
    src/core/FestivalTables.h
    src/core/FestivalCalendar.cpp
    src/core/FestivalCalendar.h
    src/core/Chime.cpp
    src/core/Chime.h
    src/core/Festival.cpp
    src/core/Festival.h
    src/core/Divination.cpp
    src/core/Divination.h
    src/core/ProactiveScheduler.cpp
    src/core/ProactiveScheduler.h
    src/core/QuietMode.cpp
    src/core/QuietMode.h
    src/core/AgentLink.cpp
    src/core/AgentLink.h
    src/core/AgentLinkMonitors.cpp
    src/core/AgentLinkMonitors.h
    src/core/SettingsIO.cpp
    src/core/SettingsIO.h
    src/core/SettingsSearch.cpp
    src/core/SettingsSearch.h
    src/core/ScreenAskSession.cpp
    src/core/ScreenAskSession.h
    src/core/BubbleStyle.cpp
    src/core/BubbleStyle.h
    src/core/BubbleText.cpp
    src/core/BubbleText.h
    src/core/ChatLink.cpp
    src/core/ChatLink.h
    src/core/ClientVersion.h.in
    src/core/DshBridge.cpp
    src/core/DshBridge.h
    src/core/SessionGuard.cpp
    src/core/SessionGuard.h
    src/core/ModelAccessTracker.cpp
    src/core/ModelAccessTracker.h
    src/core/PersonaTemplate.cpp
    src/core/PersonaTemplate.h
    src/core/WindowPlacement.cpp
    src/core/WindowPlacement.h
    src/core/ConfigWatcher.cpp
    src/core/ConfigWatcher.h
    src/core/CollisionSettings.cpp
    src/core/CollisionSettings.h
    src/core/AutoStartSpec.cpp
    src/core/AutoStartSpec.h
    src/core/PosixAudio.cpp
    src/core/PosixAudio.h
    src/core/PosixHotkeys.cpp
    src/core/PosixHotkeys.h
    src/core/PosixSecrets.cpp
    src/core/PosixSecrets.h
    src/core/PetLifecycle.cpp
    src/core/PetLifecycle.h
    src/core/MacWindowSpec.cpp
    src/core/MacWindowSpec.h
    src/core/FeatureActivation.cpp
    src/core/FeatureActivation.h
    src/core/NetworkInfo.cpp
    src/core/NetworkInfo.h
    src/core/MemoryTrim.cpp
    src/core/MemoryTrim.h
    src/core/PersonaPhrases.cpp
    src/core/PersonaPhrases.h
    src/core/PersonaPresetData.cpp
    src/core/MenuAppearance.cpp
    src/core/MenuAppearance.h
    src/core/MarkdownView.cpp
    src/core/MarkdownView.h
    src/core/ChatBackground.cpp
    src/core/ChatBackground.h
    src/core/ClickTalk.cpp
    src/core/ClickTalk.h
    src/core/SelfTalkVoice.cpp
    src/core/SelfTalkVoice.h
    src/core/MenuLayout.cpp
    src/core/MenuLayout.h
    src/core/MenuIcons.cpp
    src/core/MenuIcons.h
    src/core/OcrService.cpp
    src/core/TranslateService.cpp
    src/core/TranslateService.h
    src/core/TodoReminder.cpp
    src/core/Weather.cpp
    src/core/WeatherService.cpp
    src/core/OcrService.h
    src/core/TodoReminder.h
    src/core/Weather.h
    src/core/WeatherService.h
    src/core/Logging.cpp
    src/core/Logging.h
    src/core/WebmClip.cpp
    src/core/WebmClip.h
    src/core/ClipPlayer.cpp
    src/core/ClipPlayer.h
    src/core/MediaCache.cpp
    src/core/MediaCache.h
    src/core/FrameSeqClip.cpp
    src/core/FrameSeqClip.h
    src/core/CharacterAlias.cpp
    src/core/CharacterAlias.h
    src/core/CharacterPack.cpp
    src/core/CharacterPack.h
    src/core/CharacterLibrary.cpp
    src/core/CharacterLibrary.h
    src/core/CharacterRoots.cpp
    src/core/CharacterRoots.h
    src/core/PackRegistry.cpp
    src/core/PackRegistry.h
    src/core/PackZip.cpp
    src/core/PackZip.h
    src/core/PackInstall.cpp
    src/core/PackInstall.h
    src/core/PackLock.cpp
    src/core/PackLock.h
    src/core/TtsDiagnostics.cpp
    src/core/TtsDiagnostics.h
    src/platform/SoundPlayer.h
    src/platform/DockIcon.h
    src/platform/AudioOut.h
    src/platform/AudioIn.h
    src/platform/RawInputHotkeys.h
    src/platform/ScreenCapture.h
    src/platform/ScreenCaptureAll.cpp
    src/platform/MemoryTrim.h
    src/platform/AutoStart.h
    src/platform/SecretStore.h
    src/platform/WindowBehavior.h
    src/platform/CaptureExclusion.h
    ${PET_PLATFORM_SOURCES}
    src/ui/TodoPanelDialog.cpp
    src/ui/SpeechBubble.cpp
    src/ui/TodoPanelDialog.h
    src/ui/SpeechBubble.h
    src/ui/QuickChatBubble.cpp
    src/ui/QuickChatBubble.h
    src/ui/FileInterpretPrompt.cpp
    src/ui/FileInterpretPrompt.h
    src/ui/PacksPanel.cpp
    src/ui/PacksPanel.h
    src/ui/SettingsDialog.cpp
    src/ui/SettingsDialog.h
    src/ui/UiTheme.cpp
    src/ui/UiTheme.h
    src/ui/WeatherCityDialog.cpp
    src/ui/WeatherCityDialog.h
    src/ui/NotificationPopup.cpp
    src/ui/NotificationPopup.h
    src/ui/FunImageWindow.cpp
    src/ui/FunImageWindow.h
    src/ui/OjingjingMenuEntry.cpp
    src/ui/OjingjingMenuEntry.h
    src/ui/MenuLayoutEditor.cpp
    src/ui/MenuLayoutEditor.h
    src/ui/MenuCheckLayer.cpp
    src/ui/MenuCheckLayer.h
    src/ui/SettingsDefaultMarks.cpp
    src/ui/SettingsDefaultMarks.h
    src/ui/SettingsSectionGuide.cpp
    src/ui/SettingsSectionGuide.h
    src/ui/ReleaseOnCloseHost.cpp
    src/ui/ReleaseOnCloseHost.h
    src/ui/SelectionOverlay.cpp
    src/ui/SelectionOverlay.h
    src/ui/TranslatePanel.cpp
    src/ui/TranslatePanel.h
    src/core/Feeding.cpp
    src/core/Feeding.h
    src/core/LiveRelay.cpp
    src/core/LiveRelay.h
    src/core/Updater.cpp
    src/core/Updater.h
    src/core/WindowHider.cpp
    src/core/WindowHider.h
    src/core/AuthorAccounts.cpp
    src/core/AuthorAccounts.h
    src/core/UninstallCleanup.cpp
    src/core/UninstallCleanup.h
    src/core/ChatSessionPins.cpp
    src/core/ChatSessionPins.h
    src/core/CharacterMigration.cpp
    src/core/CharacterMigration.h
    src/ui/ChatWindow.cpp
    src/ui/ChatWindow.h
    src/ui/CropDialog.cpp
    src/ui/CropDialog.h
    src/ui/NetworkInfoDialog.cpp
    src/ui/NetworkInfoDialog.h
    src/ui/ScreenAskDialog.cpp
    src/ui/ScreenAskDialog.h
    src/ui/ClickTalkBindingsDialog.cpp
    src/ui/ClickTalkBindingsDialog.h
    src/ui/PetWindow.cpp
    src/ui/PetWindow.h
    src/app/AppController.cpp
    src/app/AppController.h
)
target_include_directories(pet_cpp_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# 版本号走生成头 core/ClientVersion.h：版本 bump 只重编用到它的几个文件，不再因为
# 编译定义变化触发全量重编（改一次版本号 ≈ 20 分钟）。
set(PET_GENERATED_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
configure_file(src/core/ClientVersion.h.in ${PET_GENERATED_DIR}/core/ClientVersion.h @ONLY)
target_include_directories(pet_cpp_core PUBLIC ${PET_GENERATED_DIR})
target_include_directories(pet_cpp_core PRIVATE ${PET_FFMPEG_ROOT}/include)
target_include_directories(pet_cpp_core PRIVATE ${PET_ONNXRUNTIME_ROOT}/include)
target_link_libraries(pet_cpp_core PUBLIC Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::WebSockets Qt6::Sql)
if(WIN32)
    # 用导入库全路径：静态库的 PRIVATE 依赖会传给最终可执行文件，链接目录不会。
    target_link_libraries(pet_cpp_core PRIVATE
        "${PET_FFMPEG_ROOT}/lib/avformat.lib"
        "${PET_FFMPEG_ROOT}/lib/avcodec.lib"
        "${PET_FFMPEG_ROOT}/lib/avutil.lib"
        "${PET_FFMPEG_ROOT}/lib/swscale.lib"
        "${PET_FFMPEG_ROOT}/lib/swresample.lib"
        "${PET_ONNXRUNTIME_ROOT}/lib/onnxruntime.lib"
        winmm
        advapi32
        user32
        shell32
        shell32
        psapi
        dwmapi
        d3d11
        dxgi)
else()
    target_link_directories(pet_cpp_core PRIVATE ${PET_FFMPEG_ROOT}/lib ${PET_ONNXRUNTIME_ROOT}/lib)
    target_link_libraries(pet_cpp_core PRIVATE avformat avcodec avutil swscale swresample onnxruntime)
    if(APPLE)
        # M4-T68~T70：CGEventTap / Keychain / AudioQueue 所需系统框架。
        target_link_libraries(pet_cpp_core PRIVATE
            "-framework ApplicationServices"
            "-framework CoreFoundation"
            "-framework Security"
            "-framework AudioToolbox"
            "-framework CoreAudio")
    else()
        # M4-T68/T70：libX11 / libsecret 走 dlopen 动态解析，链接 dl。
        target_link_libraries(pet_cpp_core PRIVATE dl)
    endif()
endif()
if(MSVC)
    target_compile_options(pet_cpp_core PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
endif()

# 把 FFmpeg 运行库拷到目标可执行文件旁（只拷实际链接到的 5 个库，不拷 avfilter/avdevice）。
function(pet_copy_ffmpeg_runtime target)
    if(WIN32)
        file(GLOB _pet_ffmpeg_dlls
            "${PET_FFMPEG_ROOT}/bin/avcodec*.dll"
            "${PET_FFMPEG_ROOT}/bin/avformat*.dll"
            "${PET_FFMPEG_ROOT}/bin/avutil*.dll"
            "${PET_FFMPEG_ROOT}/bin/swscale*.dll"
            "${PET_FFMPEG_ROOT}/bin/swresample*.dll"
            # 裁剪版（M4-T9-2）额外运行库：libvpx（vp9 alpha 解码）与 mingw 线程运行时
            "${PET_FFMPEG_ROOT}/bin/libvpx*.dll"
            "${PET_FFMPEG_ROOT}/bin/libwinpthread*.dll")
        if(NOT _pet_ffmpeg_dlls)
            message(FATAL_ERROR "在 ${PET_FFMPEG_ROOT}/bin 下找不到 FFmpeg 运行库 DLL")
        endif()
        foreach(_dll ${_pet_ffmpeg_dlls})
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}"
                        "$<TARGET_FILE_DIR:${target}>/"
                COMMENT "Copy FFmpeg runtime DLLs next to ${target}")
        endforeach()
    endif()
endfunction()

function(pet_copy_onnxruntime_runtime target)
    if(WIN32)
        set(_pet_ort_dlls
            "${PET_ONNXRUNTIME_ROOT}/bin/onnxruntime.dll"
            "${PET_ONNXRUNTIME_ROOT}/bin/onnxruntime_providers_shared.dll")
        foreach(_dll ${_pet_ort_dlls})
            if(NOT EXISTS "${_dll}")
                message(FATAL_ERROR "找不到 ONNXRuntime 运行库 DLL：${_dll}")
            endif()
            add_custom_command(TARGET ${target} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different "${_dll}"
                        "$<TARGET_FILE_DIR:${target}>/"
                COMMENT "Copy ONNXRuntime runtime DLLs next to ${target}")
        endforeach()
    endif()
endfunction()

qt_add_executable(whale_pet_cpp WIN32 src/main.cpp)
set_target_properties(whale_pet_cpp PROPERTIES
    OUTPUT_NAME "whale-pet-cpp"
    WIN32_EXECUTABLE TRUE
)
target_link_libraries(whale_pet_cpp PRIVATE pet_cpp_core)
pet_copy_ffmpeg_runtime(whale_pet_cpp)
pet_copy_onnxruntime_runtime(whale_pet_cpp)
if(MSVC)
    target_compile_options(whale_pet_cpp PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
endif()

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(pet_cpp_tests tests/test_core.cpp)
    set_target_properties(pet_cpp_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_tests PRIVATE pet_cpp_core Qt6::Test)
    target_compile_definitions(pet_cpp_tests PRIVATE PET_CPP_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/..")
    pet_copy_ffmpeg_runtime(pet_cpp_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_tests)
    if(MSVC)
        target_compile_options(pet_cpp_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_tests COMMAND pet_cpp_tests)
    set_tests_properties(pet_cpp_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # 语音/朗读单测（M3a）：独立可执行（每个 Qt Test 文件只能有一个 QTEST_MAIN）。
    qt_add_executable(pet_cpp_voice_tests tests/test_voice.cpp)
    set_target_properties(pet_cpp_voice_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_voice_tests PRIVATE pet_cpp_core Qt6::Test)
    target_compile_definitions(pet_cpp_voice_tests PRIVATE
        PET_CPP_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    pet_copy_ffmpeg_runtime(pet_cpp_voice_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_voice_tests)
    if(MSVC)
        target_compile_options(pet_cpp_voice_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_voice_tests COMMAND pet_cpp_voice_tests)
    set_tests_properties(pet_cpp_voice_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # M3b 单测（热键/语音输入/手动朗读/音量）：独立可执行。
    qt_add_executable(pet_cpp_m3b_tests tests/test_m3b.cpp)
    set_target_properties(pet_cpp_m3b_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_m3b_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_m3b_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_m3b_tests)
    if(MSVC)
        target_compile_options(pet_cpp_m3b_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_m3b_tests COMMAND pet_cpp_m3b_tests)
    set_tests_properties(pet_cpp_m3b_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # M3b-2 单测（本地 edge TTS 兜底：Sec-MS-GEC v2 / SSML / 假 WebSocket 服务器 / 重试音色回落 / 兜底链）。
    qt_add_executable(pet_cpp_m3b2_tests tests/test_m3b2.cpp)
    set_target_properties(pet_cpp_m3b2_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_m3b2_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_m3b2_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_m3b2_tests)
    if(MSVC)
        target_compile_options(pet_cpp_m3b2_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_m3b2_tests COMMAND pet_cpp_m3b2_tests)
    set_tests_properties(pet_cpp_m3b2_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # M3c-1 单测（报时 / 节日提醒 / 每日一签 / 主动唤醒取件与调度）：独立可执行。
    qt_add_executable(pet_cpp_m3c1_tests tests/test_m3c1.cpp)
    set_target_properties(pet_cpp_m3c1_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_m3c1_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_m3c1_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_m3c1_tests)
    if(MSVC)
        target_compile_options(pet_cpp_m3c1_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_m3c1_tests COMMAND pet_cpp_m3c1_tests)
    set_tests_properties(pet_cpp_m3c1_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # 天气单测（M4-T12b：城市名/列表/码表、WMO 文案、双源解析、假 HTTP 双源取数、
    # 配置往返、服务忙门与显式失败文案）。
    qt_add_executable(pet_cpp_weather_tests tests/test_weather.cpp)
    set_target_properties(pet_cpp_weather_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_weather_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_weather_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_weather_tests)
    if(MSVC)
        target_compile_options(pet_cpp_weather_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_weather_tests COMMAND pet_cpp_weather_tests)
    set_tests_properties(pet_cpp_weather_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # 待办单测（M4-T12c：字段归一化/清洗钳制、once 归档、daily 三选一与跨日、
    # 盖戳去重、开关关闭原样返回、文案与摘要、存储往返、配置钳制）。
    qt_add_executable(pet_cpp_todo_tests tests/test_todo.cpp)
    set_target_properties(pet_cpp_todo_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_todo_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_todo_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_todo_tests)
    if(MSVC)
        target_compile_options(pet_cpp_todo_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_todo_tests COMMAND pet_cpp_todo_tests)
    set_tests_properties(pet_cpp_todo_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # 主动识屏单测（M4-T12d：白名单 fnmatch、有效配置 clamp、dHash、活动分类、
    # 守卫谓词、频控预算/冷却/熔断/跨天重置/损坏回退、陪伴记忆往返、配置往返、
    # legacy 嵌套 dict 展平）。
    qt_add_executable(pet_cpp_proactive_tests tests/test_proactive.cpp)
    set_target_properties(pet_cpp_proactive_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_proactive_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_proactive_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_proactive_tests)
    if(MSVC)
        target_compile_options(pet_cpp_proactive_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_proactive_tests COMMAND pet_cpp_proactive_tests)
    set_tests_properties(pet_cpp_proactive_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Agent 联动核心单测（M4-T12e：状态映射/回合分流/真人白名单/端口候选/
    # 写者状态折叠/回合身份追踪与镜像去重/收敛器多实例折叠/审批问题锁存/
    # 中止与失败收尾/离线基线与写者退役）。
    qt_add_executable(pet_cpp_agent_link_tests tests/test_agent_link.cpp)
    set_target_properties(pet_cpp_agent_link_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_agent_link_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_agent_link_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_agent_link_tests)
    if(MSVC)
        target_compile_options(pet_cpp_agent_link_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_agent_link_tests COMMAND pet_cpp_agent_link_tests)
    set_tests_properties(pet_cpp_agent_link_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # HDR 抓帧纯逻辑单测（M4-T15：halfToFloat 位模式、LUT 与逐像素参考算法全
    # 65536 位模式等价、已知亮度值、非法参数显式报错、逃生门环境变量、QScreen
    # 物理矩形候选两条约定）。
    qt_add_executable(pet_cpp_hdr_tests tests/test_hdr.cpp)
    set_target_properties(pet_cpp_hdr_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_hdr_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_hdr_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_hdr_tests)
    if(MSVC)
        target_compile_options(pet_cpp_hdr_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_hdr_tests COMMAND pet_cpp_hdr_tests)
    set_tests_properties(pet_cpp_hdr_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # M3c-2 单测（本地 OCR：阅读顺序 / 模型目录 / 真实模型识别 / 识屏提示词与 DSH 附件链路）。
    qt_add_executable(pet_cpp_m3c2_tests tests/test_m3c2.cpp)
    set_target_properties(pet_cpp_m3c2_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_m3c2_tests PRIVATE pet_cpp_core Qt6::Test)
    target_compile_definitions(pet_cpp_m3c2_tests PRIVATE
        PET_CPP_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    pet_copy_ffmpeg_runtime(pet_cpp_m3c2_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_m3c2_tests)
    if(MSVC)
        target_compile_options(pet_cpp_m3c2_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_m3c2_tests COMMAND pet_cpp_m3c2_tests)
    set_tests_properties(pet_cpp_m3c2_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # 卸载清理单测（M4-T65：保留/purge 两模式、其他实例保护、符号链接拒绝、留痕）。
    qt_add_executable(pet_cpp_uninstall_tests tests/test_uninstall.cpp)
    set_target_properties(pet_cpp_uninstall_tests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_link_libraries(pet_cpp_uninstall_tests PRIVATE pet_cpp_core Qt6::Test)
    pet_copy_ffmpeg_runtime(pet_cpp_uninstall_tests)
    pet_copy_onnxruntime_runtime(pet_cpp_uninstall_tests)
    if(MSVC)
        target_compile_options(pet_cpp_uninstall_tests PRIVATE /W4 /permissive- /utf-8 /Zc:__cplusplus)
    endif()
    add_test(NAME pet_cpp_uninstall_tests COMMAND pet_cpp_uninstall_tests)
    set_tests_properties(pet_cpp_uninstall_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
