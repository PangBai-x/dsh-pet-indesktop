// HDR 显示器抓帧 Windows 实现（M4-T15，移植自旧 Python
// pet/screen_capture/hdr_capture.py）：DisplayConfig 判定 HDR/SDR 白点 +
// DXGI Desktop Duplication 抓 FP16 scRGB → sRGB 8-bit（换算走 core/HdrConvert）。
//
// 旧版是纯 ctypes 手写虚表调用（槽位数错一个就是原生崩溃，其 docstring 有一张
// 逐条核对过的 ABI 表）；C++ 直接用 SDK 头文件的原生 COM 接口（IDXGIFactory1 /
// IDXGIOutput6 / IDXGIOutput5::DuplicateOutput1 / IDXGIOutput1::DuplicateOutput /
// ID3D11Device），槽位错误这一类风险由编译器接管，引用计数由 ComPtr 接管。
// 语义与旧版逐条对应：
//
// - 只有「HDR 已启用（DisplayConfig advancedColorEnabled）+ DXGI 输出是
//   HDR10/PQ + 未旋转」才真正抓；其余情况返回空 QImage 落回 GDI；
// - DuplicateOutput1 优先（FP16 优先格式表），失败退经典 DuplicateOutput；
//   「协商过还给 BGRA8」= 桌面模式级判定 → 退避 900s；「没协商上拿不到 FP16」
//   = 协商通道反复无常 → 退避 60s（旧版 _FormatMismatch 的 negotiated 分流）；
// - 刚开的复制会话第一帧 LastPresentTime 报 0 但带桌面图——判据看资源指针；
//   该帧可能是未初始化的全零 FP16 面——全零再等一帧；
// - 复制会话用完即放（DXGI 每屏复制客户端上限 4），缓存只留设备/上下文/输出
//   （建设备才是贵的那一步，~0.6s；重开复制会话 ~2.3ms）；
// - 会话按屏缓存，元数据（色彩空间/旋转/尺寸）变了或设备掉了整套重建；
// - 失败分级退避（60s / 900s）+ 闲置 30s 回收（旧版 threading.Timer 武装的
//   release_cached_sessions 在这里收拢成「每次抓帧顺带惰性 GC」——识屏不是
//   高频常驻功能，少一条计时线程）；
// - 任何失败返回空 QImage，绝不抛（旧版承诺一致，调用方落回 grabWindow）。
#include "platform/HdrCapture.h"

#include "core/HdrConvert.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QMutex>
#include <QMutexLocker>
#include <QScreen>
#include <QtGlobal>

#include <dxgi1_6.h>
#include <d3d11.h>
#include <windows.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <wchar.h>
#include <vector>

namespace pet::HdrCapture {

using Microsoft::WRL::ComPtr;

namespace {

// ---------------------------------------------------------------- 常量

constexpr int kFrameWaitMs = 500;      // 首帧/重建会话等待桌面帧总预算（旧版同值）
constexpr int kFramePollMs = 100;      // 单次 AcquireNextFrame 轮询
constexpr qint64 kNegativeTtlMs = 60'000;        // 抖动型失败退避（旧版 _NEGATIVE_TTL_S）
constexpr qint64 kFormatVerdictTtlMs = 900'000;  // 「给不出 FP16」判定退避（旧版 900s）
constexpr qint64 kIdleReleaseMs = 30'000;        // 会话闲置回收窗口（旧版 _IDLE_RELEASE_S）

// ---------------------------------------------------------------- 工具

qint64 monotonicMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

QString wideToQString(const WCHAR *chars, int capacity) {
    const int len = int(wcsnlen(chars, size_t(capacity)));
    return QString::fromWCharArray(chars, len);
}

// ------------------------------------------------------- DisplayConfig（只读）

std::vector<DISPLAYCONFIG_PATH_INFO> activePaths() {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    UINT numPaths = 0;
    UINT numModes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) != ERROR_SUCCESS)
        return paths;
    if (numPaths == 0)
        return paths;
    paths.resize(numPaths);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(std::max<UINT>(1, numModes));
    UINT gotPaths = numPaths;
    UINT gotModes = UINT(modes.size());
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &gotPaths, paths.data(), &gotModes,
                           modes.data(), nullptr) != ERROR_SUCCESS) {
        paths.clear();
        return paths;
    }
    paths.resize(gotPaths);
    return paths;
}

bool deviceInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER *header) {
    return DisplayConfigGetDeviceInfo(header) == ERROR_SUCCESS;
}

QString sourceDeviceName(const DISPLAYCONFIG_PATH_INFO &path) {
    DISPLAYCONFIG_SOURCE_DEVICE_NAME request{};
    request.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    request.header.size = sizeof(request);
    request.header.adapterId = path.sourceInfo.adapterId;
    request.header.id = path.sourceInfo.id;
    if (!deviceInfo(&request.header))
        return QString();
    return wideToQString(request.viewGdiDeviceName, CCHDEVICENAME);
}

QString targetFriendlyName(const DISPLAYCONFIG_PATH_INFO &path) {
    DISPLAYCONFIG_TARGET_DEVICE_NAME request{};
    request.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
    request.header.size = sizeof(request);
    request.header.adapterId = path.targetInfo.adapterId;
    request.header.id = path.targetInfo.id;
    if (!deviceInfo(&request.header))
        return QString();
    return wideToQString(request.monitorFriendlyDeviceName, 64);
}

std::optional<DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO> advancedColor(
    const DISPLAYCONFIG_PATH_INFO &path) {
    DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO request{};
    request.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
    request.header.size = sizeof(request);
    request.header.adapterId = path.targetInfo.adapterId;
    request.header.id = path.targetInfo.id;
    if (!deviceInfo(&request.header))
        return std::nullopt;
    return request;
}

std::optional<UINT32> sdrWhiteRaw(const DISPLAYCONFIG_PATH_INFO &path) {
    DISPLAYCONFIG_SDR_WHITE_LEVEL request{};
    request.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL;
    request.header.size = sizeof(request);
    request.header.adapterId = path.targetInfo.adapterId;
    request.header.id = path.targetInfo.id;
    if (!deviceInfo(&request.header))
        return std::nullopt;
    return request.SDRWhiteLevel;
}

// ------------------------------------------------------------ 显示器定位

struct MonitorRect {
    QString deviceName;
    QRect nativeRect;
};

std::vector<MonitorRect> enumerateMonitors() {
    std::vector<MonitorRect> found;
    auto callback = [](HMONITOR handle, HDC, LPRECT, LPARAM lparam) -> BOOL {
        auto *out = reinterpret_cast<std::vector<MonitorRect> *>(lparam);
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(handle, &info)) {
            const RECT &r = info.rcMonitor;
            out->push_back({wideToQString(info.szDevice, CCHDEVICENAME),
                            QRect(r.left, r.top, r.right - r.left, r.bottom - r.top)});
        }
        return TRUE;
    };
    if (!EnumDisplayMonitors(nullptr, nullptr, callback, LPARAM(&found)))
        return {};
    return found;
}

QString gdiNameForScreen(const QScreen *screen) {
    if (screen == nullptr)
        return QString();
    // 两条候选（A=原点也乘 dpr；B=原点原生、只乘宽高）与真实显示器矩形 ±2px
    // 匹配——混合 DPI 下单靠一条约定会把副屏定位到另一块屏（旧版盲审 M5）。
    const HdrConvert::PhysicalRectCandidate candidates =
        HdrConvert::physicalRectCandidates(screen->geometry(), screen->devicePixelRatio());
    const auto matches = [](const QRect &candidate, const QRect &native) {
        return qAbs(native.x() - candidate.x()) <= 2
               && qAbs(native.y() - candidate.y()) <= 2
               && qAbs(native.right() - candidate.right()) <= 2
               && qAbs(native.bottom() - candidate.bottom()) <= 2;
    };
    for (const MonitorRect &monitor : enumerateMonitors()) {
        if (matches(candidates.candidateA, monitor.nativeRect)
            || matches(candidates.candidateB, monitor.nativeRect))
            return monitor.deviceName;
    }
    return QString();  // 都对不上：抓错屏比抓不到更糟，绝不蒙一个
}

QString gdiNameForName(const QString &name, const std::vector<DISPLAYCONFIG_PATH_INFO> &paths) {
    const QString lowered = name.trimmed().toLower();
    if (lowered.isEmpty())
        return QString();
    // 先按显示器友好名匹配（Qt6 的 QScreen.name() 本机返回型号名），再按 GDI
    // 设备名匹配；同名命中多个活动输出返回 ""——多屏同型号无法分辨，宁可退回
    // GDI 抓当前屏，也不猜错屏。
    auto byFriendly = [&]() {
        std::vector<const DISPLAYCONFIG_PATH_INFO *> out;
        for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
            if (targetFriendlyName(path).toLower() == lowered)
                out.push_back(&path);
        }
        return out;
    };
    auto bySource = [&]() {
        std::vector<const DISPLAYCONFIG_PATH_INFO *> out;
        for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
            if (sourceDeviceName(path).toLower() == lowered)
                out.push_back(&path);
        }
        return out;
    };
    auto candidates = byFriendly();
    if (candidates.empty())
        candidates = bySource();
    if (candidates.size() != 1)
        return QString();
    return sourceDeviceName(*candidates.front());
}

QString primaryGdiName(const std::vector<DISPLAYCONFIG_PATH_INFO> &paths) {
    // 主屏的定义 = 桌面原点所在显示器（MonitorFromPoint），拿不到才退回第一条
    // 活动路径——不靠路径顺序猜主屏。
    const POINT origin{0, 0};
    HMONITOR monitor = MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST);
    if (monitor != nullptr) {
        MONITORINFOEXW info{};
        info.cbSize = sizeof(info);
        if (GetMonitorInfoW(monitor, &info))
            return wideToQString(info.szDevice, CCHDEVICENAME);
    }
    return paths.empty() ? QString() : sourceDeviceName(paths.front());
}

QString resolveGdiName(const QScreen *screen, const std::vector<DISPLAYCONFIG_PATH_INFO> &paths) {
    if (screen != nullptr) {
        const QString byGeometry = gdiNameForScreen(screen);
        if (!byGeometry.isEmpty())
            return byGeometry;
        return gdiNameForName(screen->name(), paths);
    }
    return primaryGdiName(paths);
}

std::optional<DISPLAYCONFIG_PATH_INFO> pathForGdiName(
    const QString &gdiName, const std::vector<DISPLAYCONFIG_PATH_INFO> &paths) {
    if (gdiName.isEmpty())
        return std::nullopt;
    for (const DISPLAYCONFIG_PATH_INFO &path : paths) {
        if (sourceDeviceName(path).compare(gdiName, Qt::CaseInsensitive) == 0)
            return path;
    }
    return std::nullopt;
}

// --------------------------------------------------------------- 会话

enum class GrabFail {
    None,
    FormatUnnegotiated,  // 没协商上拿不到 FP16（协商通道抖动）→ 60s
    FormatNegotiated,    // 协商过还给 BGRA8（桌面模式判定）→ 900s
    Other,               // 超时/设备丢/尺寸不符/分配失败 → 60s
};

struct GrabOutcome {
    GrabFail fail = GrabFail::None;
    QImage image;
};

struct Session {
    QString key;
    ComPtr<IDXGIOutput6> output;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    int width = 0;
    int height = 0;
    UINT colorSpace = 0;
    UINT rotation = 0;
    bool negotiated = false;
    ComPtr<IDXGIOutputDuplication> duplication;

    bool deviceAlive() const {
        // GetDeviceRemovedReason 直接返回 HRESULT（不是出参）。
        const HRESULT reason = device->GetDeviceRemovedReason();
        return SUCCEEDED(reason);
    }

    bool outputMetaOk() const {
        // 用户中途关了 HDR 或改了分辨率就重建（尺寸不符会抓到错尺寸的帧）。
        DXGI_OUTPUT_DESC1 desc{};
        if (FAILED(output->GetDesc1(&desc)))
            return false;
        const int w = int(desc.DesktopCoordinates.right - desc.DesktopCoordinates.left);
        const int h = int(desc.DesktopCoordinates.bottom - desc.DesktopCoordinates.top);
        return desc.ColorSpace == colorSpace && desc.Rotation == rotation
               && qAbs(w - width) <= 1 && qAbs(h - height) <= 1;
    }

    bool isReusable() const { return deviceAlive() && outputMetaOk(); }

    void releaseDuplication() { duplication.Reset(); }

    bool restartDuplication() {
        releaseDuplication();
        negotiated = false;
        ComPtr<IDXGIOutput5> output5;
        if (SUCCEEDED(output.As(&output5))) {
            // 格式表按文档要求必须含 B8G8R8A8_UNORM，FP16 放第一位表示优先要它。
            const DXGI_FORMAT formats[2] = {DXGI_FORMAT_R16G16B16A16_FLOAT,
                                            DXGI_FORMAT_B8G8R8A8_UNORM};
            ComPtr<IDXGIOutputDuplication> dup;
            if (SUCCEEDED(output5->DuplicateOutput1(device.Get(), 0, 2, formats, &dup))) {
                duplication = std::move(dup);
                negotiated = true;
                return true;
            }
        }
        ComPtr<IDXGIOutput1> output1;
        if (FAILED(output.As(&output1)))
            return false;
        ComPtr<IDXGIOutputDuplication> dup;
        if (FAILED(output1->DuplicateOutput(device.Get(), &dup)) || !dup)
            return false;
        duplication = std::move(dup);
        return true;
    }

    // 等到一帧桌面图并拷进 staging 纹理；返回映射好的 staging（调用方 Unmap +
    // Reset）。判据看**资源指针**而不是 LastPresentTime（刚开的会话第一帧报 0
    // 但带桌面图，本机实测）。
    std::optional<std::pair<ComPtr<ID3D11Texture2D>, D3D11_MAPPED_SUBRESOURCE>>
    acquire(GrabFail *fail) {
        const qint64 deadline = monotonicMs() + kFrameWaitMs;
        ComPtr<ID3D11Texture2D> texture;
        while (true) {
            DXGI_OUTDUPL_FRAME_INFO info{};
            ComPtr<IDXGIResource> resource;
            HRESULT hr = duplication->AcquireNextFrame(kFramePollMs, &info, &resource);
            if (SUCCEEDED(hr)) {
                if (resource) {
                    if (FAILED(resource.As(&texture))) {
                        *fail = GrabFail::Other;
                        duplication->ReleaseFrame();
                        return std::nullopt;
                    }
                    break;
                }
                duplication->ReleaseFrame();  // 纯指针更新的帧：没有桌面图
            } else if (hr != DXGI_ERROR_WAIT_TIMEOUT) {
                *fail = GrabFail::Other;
                return std::nullopt;
            }
            if (monotonicMs() >= deadline) {
                *fail = GrabFail::Other;  // 超时与其它失败同处置（60s 退避）
                return std::nullopt;
            }
        }

        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT) {
            // 协商过还给 BGRA8 = 这个桌面模式给不出 FP16，判定级退避（长）。
            *fail = negotiated ? GrabFail::FormatNegotiated : GrabFail::FormatUnnegotiated;
            duplication->ReleaseFrame();
            return std::nullopt;
        }
        if (int(desc.Width) != width || int(desc.Height) != height) {
            // 尺寸不符是一过性事件（多半用户刚改分辨率），走抖动级退避——别跟
            // 「给不出 FP16」共用 900s 判定退避（旧版盲审 m8）。
            *fail = GrabFail::Other;
            duplication->ReleaseFrame();
            return std::nullopt;
        }

        D3D11_TEXTURE2D_DESC stagingDesc = desc;
        stagingDesc.MipLevels = 1;
        stagingDesc.ArraySize = 1;
        stagingDesc.SampleDesc.Count = 1;
        stagingDesc.SampleDesc.Quality = 0;
        stagingDesc.Usage = D3D11_USAGE_STAGING;
        stagingDesc.BindFlags = 0;
        stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        stagingDesc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(device->CreateTexture2D(&stagingDesc, nullptr, &staging))) {
            *fail = GrabFail::Other;
            duplication->ReleaseFrame();
            return std::nullopt;
        }
        context->CopyResource(staging.Get(), texture.Get());
        // CopyResource 返回 void：失败只会以「设备丢了」的形式体现，拷完问一句。
        if (!deviceAlive()) {
            *fail = GrabFail::Other;
            duplication->ReleaseFrame();
            return std::nullopt;
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr) || mapped.pData == nullptr) {
            *fail = GrabFail::Other;
            duplication->ReleaseFrame();
            return std::nullopt;
        }
        // 桌面图已拷进 staging：立刻放掉帧，读回期间不再占着 DWM。
        texture.Reset();
        duplication->ReleaseFrame();
        return std::make_pair(std::move(staging), mapped);
    }

    QImage grabRgb8(float sdrWhiteScale, GrabFail *fail, const ComPtr<ID3D11Texture2D> &staging,
                    const D3D11_MAPPED_SUBRESOURCE &mapped) {
        QString convertError;
        const QImage image = HdrConvert::fp16ScrgbToSrgb8(
            static_cast<const std::uint8_t *>(mapped.pData), width, height,
            int(mapped.RowPitch), sdrWhiteScale, &convertError);
        context->Unmap(staging.Get(), 0);
        if (image.isNull()) {
            qWarning("HDR 抓帧：换算失败（%s），回退 GDI", qPrintable(convertError));
            *fail = GrabFail::Other;
        }
        return image;
    }

    GrabOutcome grab(float sdrWhiteScale) {
        GrabOutcome out;
        // 静态桌面上「用过的会话」只交付超时，所以每次抓帧都重开复制会话：
        // 重开的第一帧就是当前桌面图；会话用完即放（DXGI 复制客户端上限 4）。
        if (!restartDuplication()) {
            out.fail = GrabFail::Other;
            return out;
        }
        const auto failOrOther = [](GrabFail fail) {
            return fail == GrabFail::None ? GrabFail::Other : fail;
        };
        GrabFail fail = GrabFail::None;
        auto acquired = acquire(&fail);
        if (!acquired) {
            out.fail = failOrOther(fail);
        } else {
            const QImage rgb = grabRgb8(sdrWhiteScale, &fail, acquired->first, acquired->second);
            if (rgb.isNull()) {
                out.fail = failOrOther(fail);
            } else if (imageHasContent(rgb)) {
                out.image = rgb;
            } else {
                // 全零帧不是桌面内容（未初始化的 FP16 面），再等一帧；还是全零
                // 就回退 GDI——真·全黑桌面在 GDI 那边同样全黑，不会因此丢内容。
                fail = GrabFail::None;
                acquired = acquire(&fail);
                if (!acquired) {
                    out.fail = failOrOther(fail);
                } else {
                    const QImage retry = grabRgb8(sdrWhiteScale, &fail, acquired->first,
                                                  acquired->second);
                    if (retry.isNull())
                        out.fail = failOrOther(fail);
                    else if (imageHasContent(retry))
                        out.image = retry;
                    else
                        out.fail = GrabFail::Other;
                }
            }
        }
        releaseDuplication();
        return out;
    }

    static bool imageHasContent(const QImage &image) {
        const int bytes = int(image.sizeInBytes());
        const auto *bits = image.constBits();
        for (int i = 0; i < bytes; ++i) {
            if (bits[i] != 0)
                return true;
        }
        return false;
    }
};

// --------------------------------------------------------------- HDR 状态

std::pair<bool, float> readHdrState(const QScreen *screen,
                                    const std::vector<DISPLAYCONFIG_PATH_INFO> &paths) {
    const QString gdi = resolveGdiName(screen, paths);
    const auto path = pathForGdiName(gdi, paths);
    if (!path.has_value())
        return {false, 1.0f};
    const auto color = advancedColor(*path);
    if (!color.has_value() || !((color->value >> 1) & 1))  // advancedColorEnabled
        return {false, 1.0f};
    const auto raw = sdrWhiteRaw(*path);
    if (!raw.has_value() || *raw == 0)
        return {false, 1.0f};
    return {true, float(*raw) / 1000.0f};  // SDRWhiteLevel / 1000（scRGB 单位，不做 /80）
}

// ------------------------------------------------------------- 会话缓存

QMutex g_mutex;
std::map<QString, std::unique_ptr<Session>> g_sessions;
std::map<QString, qint64> g_failedUntil;
qint64 g_lastActivityMs = 0;

bool createDevice(IDXGIAdapter1 *adapter, Session *session) {
    constexpr UINT flagChoices[2] = {D3D11_CREATE_DEVICE_BGRA_SUPPORT, 0};
    HRESULT lastHr = S_OK;
    for (UINT flags : flagChoices) {
        ComPtr<ID3D11Device> device;
        ComPtr<ID3D11DeviceContext> context;
        lastHr = D3D11CreateDevice(adapter, D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, nullptr, 0,
                                   D3D11_SDK_VERSION, &device, nullptr, &context);
        if (SUCCEEDED(lastHr) && device && context) {
            session->device = std::move(device);
            session->context = std::move(context);
            return true;
        }
    }
    qWarning("HDR 抓帧：D3D11CreateDevice 失败 hr=%#010x，回退 GDI", UINT(lastHr));
    return false;
}

bool sessionFromOutput(IDXGIAdapter1 *adapter, IDXGIOutput *output, const QString &gdiName,
                       Session &session) {
    DXGI_OUTPUT_DESC desc{};
    if (FAILED(output->GetDesc(&desc)))
        return false;
    if (wideToQString(desc.DeviceName, 32).compare(gdiName, Qt::CaseInsensitive) != 0)
        return false;
    ComPtr<IDXGIOutput6> output6;
    if (FAILED(output->QueryInterface(IID_PPV_ARGS(&output6))))
        return false;
    DXGI_OUTPUT_DESC1 desc1{};
    if (FAILED(output6->GetDesc1(&desc1)))
        return false;
    // 只有 HDR10/PQ 的输出，FP16 才是「scRGB + 本机 SDR 白点」这套解释成立的
    // 场景；旋转过的输出 Desktop Duplication 给的是未旋转的图，也回退 GDI。
    if (desc1.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
        || (desc1.Rotation != DXGI_MODE_ROTATION_IDENTITY
            && desc1.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED))
        return false;
    Session candidate;
    candidate.key = gdiName;
    candidate.output = std::move(output6);
    candidate.width = int(desc1.DesktopCoordinates.right - desc1.DesktopCoordinates.left);
    candidate.height = int(desc1.DesktopCoordinates.bottom - desc1.DesktopCoordinates.top);
    candidate.colorSpace = desc1.ColorSpace;
    candidate.rotation = desc1.Rotation;
    if (!createDevice(adapter, &candidate))
        return false;
    if (!candidate.restartDuplication()) {
        qWarning("HDR 抓帧：开桌面复制会话失败（DuplicateOutput1 与经典 DuplicateOutput 都没成）");
        return false;
    }
    session = std::move(candidate);
    return true;
}

bool scanAdapterOutputs(IDXGIAdapter1 *adapter, const QString &gdiName, Session &session) {
    for (UINT outputIndex = 0; outputIndex < 16; ++outputIndex) {
        ComPtr<IDXGIOutput> output;
        if (FAILED(adapter->EnumOutputs(outputIndex, &output)))
            return false;  // 这块适配器上没有更多输出了
        if (sessionFromOutput(adapter, output.Get(), gdiName, session))
            return true;
    }
    return false;
}

std::unique_ptr<Session> createSession(const QString &gdiName) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return nullptr;
    auto session = std::make_unique<Session>();
    for (UINT adapterIndex = 0; adapterIndex < 16; ++adapterIndex) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(adapterIndex, &adapter)))
            break;  // 枚举到头
        if (scanAdapterOutputs(adapter.Get(), gdiName, *session))
            return session;
    }
    return nullptr;
}

void gcIdleSessions() {
    if (g_lastActivityMs == 0 || monotonicMs() - g_lastActivityMs < kIdleReleaseMs)
        return;
    g_sessions.clear();
    g_failedUntil.clear();
}

}  // namespace

QImage grabScreenSdr(const QScreen *screen, QString *error) {
    Q_UNUSED(error);  // 「这次不走 HDR」是预期回退，不是故障——调用方落回 GDI
    QMutexLocker lock(&g_mutex);
    gcIdleSessions();
    g_lastActivityMs = monotonicMs();
    if (HdrConvert::hdrCaptureDisabled())
        return QImage();
    const std::vector<DISPLAYCONFIG_PATH_INFO> paths = activePaths();
    const auto [enabled, white] = readHdrState(screen, paths);
    if (!enabled || white <= 0.0f)
        return QImage();
    const QString gdi = resolveGdiName(screen, paths);
    if (gdi.isEmpty())
        return QImage();
    const qint64 now = monotonicMs();
    const auto backoffUntil = g_failedUntil.find(gdi);
    if (backoffUntil != g_failedUntil.end() && backoffUntil->second > now)
        return QImage();

    Session *session = nullptr;
    const auto cached = g_sessions.find(gdi);
    if (cached != g_sessions.end()) {
        if (cached->second->isReusable()) {
            session = cached->second.get();
        } else {
            g_sessions.erase(cached);  // 元数据变了/设备掉了：整套重建
        }
    }
    if (session == nullptr) {
        auto created = createSession(gdi);
        if (!created) {
            qWarning("HDR 抓帧通道不可用（%s），回退 GDI", qPrintable(gdi));
            g_failedUntil[gdi] = monotonicMs() + kNegativeTtlMs;
            return QImage();
        }
        session = created.get();
        g_sessions[gdi] = std::move(created);
    }

    const GrabOutcome outcome = session->grab(white);
    if (outcome.fail != GrabFail::None) {
        // 会话已经不可靠：丢掉缓存整套重建，并让这一屏退避一会儿——别让下一张
        // 截图再等一遍同样的超时。
        g_sessions.erase(gdi);
        const qint64 backoff =
            outcome.fail == GrabFail::FormatNegotiated ? kFormatVerdictTtlMs : kNegativeTtlMs;
        g_failedUntil[gdi] = monotonicMs() + backoff;
        return QImage();
    }
    return outcome.image;
}

}  // namespace pet::HdrCapture
