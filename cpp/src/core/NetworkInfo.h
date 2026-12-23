#pragma once

/// 「网络信息」弹窗数据层（M4-T37，移植自旧版 `pet/network_info.py`）：
/// 打开时取一次（约 1KB，不轮询），公网 IP + 属地 + 外网连通性；
/// 境内优先 pconline（GBK/GB18030 响应），失败回退 ip-api.com（中文）；
/// 外网连通性对 Google 204 与 GitHub 各发一次 HEAD，拿到响应（含 4xx/5xx）即算达。
/// 属地按当前出口 IP 判定（开代理/VPN 时显示的是出口节点位置）。
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace pet::networkinfo {

struct GeoInfo {
    QString ip;
    QString country;
    QString countryCode;
    QString region;
    QString city;
    QString isp;
    QString source;
    QString place() const;
    /// 是否在中国大陆；判不出来返回 -1（不猜）。
    int isChina() const;
};

struct ReachabilityResult {
    QString label;
    bool ok = false;
    QString detail;
};

struct NetworkSnapshot {
    GeoInfo geo;
    bool geoOk = false;
    QString geoError;
    QStringList sourceErrors;
    QList<ReachabilityResult> reachability;
    double elapsedSeconds = 0.0;
    QString fetchedAtText;
};

/// 属地是否在中国大陆：true=是、false=否、-1=判不了（港澳台按非大陆）。
int isChinaGeo(const QString &country = {}, const QString &countryCode = {},
               const QString &region = {});
/// 响应体 → JSON 对象，按 UTF-8 → GB18030 依次尝试，容错提取首个 {...} 子串。
QJsonObject decodeJsonBody(const QByteArray &raw);
/// 太平洋 IP 库字段映射（缺 IP 视为失败）。
GeoInfo parsePconline(const QJsonObject &payload);
/// ip-api.com 字段映射（status != success 视为失败）。
GeoInfo parseIpApi(const QJsonObject &payload);
/// 异常/失败描述 → 用户看得懂的短说明。
QString describeError(const QString &raw);

/// 同步取数（由调用方放到后台线程执行；内部 5s 超时、单次响应 ≤64KB）。
NetworkSnapshot fetchOnce(int timeoutMs = 5000);

}  // namespace pet::networkinfo
