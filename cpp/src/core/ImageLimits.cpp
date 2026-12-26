#include "core/ImageLimits.h"

#include <QDebug>
#include <QImageReader>

namespace pet {

int applyImageAllocationLimit(int limitMb) {
    const int previous = QImageReader::allocationLimit();
    if (limitMb <= 0)
        return previous;
    if (previous <= 0 || previous >= limitMb)
        return previous;
    QImageReader::setAllocationLimit(limitMb);
    qDebug().noquote() << QStringLiteral("QImageReader 分配上限 %1 MB → %2 MB")
                              .arg(previous)
                              .arg(limitMb);
    return previous;
}

}  // namespace pet
