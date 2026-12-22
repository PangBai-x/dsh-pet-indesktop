#include "platform/SoundPlayer.h"

#include <QFileInfo>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <mmsystem.h>
#endif

namespace pet {

bool SoundPlayer::playWav(const QString &absolutePath) {
    if (absolutePath.isEmpty() || !QFileInfo::exists(absolutePath))
        return false;
#ifdef Q_OS_WIN
    // SND_ASYNC：立即返回不阻塞交互；SND_NODEFAULT：文件缺失/失败时绝不播
    // 系统默认提示音（红线：失败显式降级，不拿系统提示音冒充）。
    const BOOL ok = ::PlaySoundW(reinterpret_cast<LPCWSTR>(absolutePath.utf16()), nullptr,
                                 SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
    return ok != FALSE;
#else
    return false;
#endif
}

}  // namespace pet
