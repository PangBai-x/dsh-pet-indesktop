// Linux 回收内存桩（M4-T19）：没有 EmptyWorkingSet，菜单整条不显示；
// 返回 supported()==false 的替身，编排层会给出「回收内存只支持 Windows 系统」。

#include "platform/MemoryTrim.h"

namespace pet {
namespace {

class UnsupportedTrimApi : public TrimApi {
public:
    bool supported() const override { return false; }
    QList<int> listPids() override { return {}; }
    quintptr openProcess(int) override { return 0; }
    void closeHandle(quintptr) override {}
    QString imageName(quintptr) override { return {}; }
    qint64 workingSetBytes(quintptr) override { return -1; }
    bool emptyWorkingSet(quintptr) override { return false; }
    std::optional<int> foregroundPid() override { return std::nullopt; }
    QSet<int> ownChildPids(int) override { return {}; }
};

}  // namespace

std::unique_ptr<TrimApi> createPlatformTrimApi() {
    return std::make_unique<UnsupportedTrimApi>();
}

}  // namespace pet
