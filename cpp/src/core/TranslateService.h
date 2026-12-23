#pragma once

#include <QList>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "core/Config.h"

class QNetworkReply;

namespace pet {

/// 截图翻译引擎的纯逻辑部分（M4-T20，移植自旧版 `pet/screen_capture/translate_api.py`）：
/// 官方翻译 API 三家供应商——百度通用文本翻译 / 百度大模型文本翻译 / 阿里云机器
/// 翻译通用版。只发 OCR 识别出的纯文本（原图不出本机，隐私口径与本地 OCR 一致）。
namespace translate {

/// 一家都没配齐时的如实说明（旧版 reasons.py 同一句，多个出口共用）。
QString unavailableReason();

/// 文本是否以中日韩文字为主（CJK 占非空白字符一半以上）。
bool isCjkMajority(const QString &text);

/// 把目标语言选择归一成 `中文 / English / 日本語`：
/// 空 / "auto" → 中日韩占多数取 English，否则中文；显式选择接受三项正式名、
/// 语言代码与中文别名（兼容旧版 `resolve_target_label`）。非法值返回空串并写 error。
QString resolveTargetLabel(const QString &source, const QString &target,
                           QString *error = nullptr);

/// 按行把文本切成不超过 limit 字符的块（保留行边界；单行超限硬切）。
QStringList splitText(const QString &text, int limit);

/// 百度签名：md5(appid + q + salt + secret) 32 位小写（q 拼签名前不 URL encode）。
QString baiduSign(const QString &appid, const QString &text, const QString &salt,
                  const QString &secret);

/// 阿里云 RPC 签名：HMAC-SHA1(secret + "&", method + "&%2F&" + 编码后的规范化查询)。
QString aliyunSignature(const QMap<QString, QString> &params, const QString &secret,
                        const QString &method = QStringLiteral("POST"));

/// 目标语言 → 各家接口的语言代码（zh / en / jp|ja）；未知标签返回空串。
QString targetCode(const QString &provider, const QString &label);

}  // namespace translate

/// 异步翻译服务（M4-T20）：按供应商顺序依次尝试（列表顺序即优先级；一家失败换
/// 下一家；全部失败显式报错，不回退聊天模型——旧版 D15 口径）。
///
/// 密钥不经过本类入参：调用方传 Config 里的供应商条目，密钥在请求时按条目 id
/// 从系统钥匙串读取（`pet::secret::readSecret("translate.<id>.secret")`）；缺编号
/// 或密钥的条目自动跳过。全都未配齐 → `finished(false, "", unavailableReason())`。
///
/// 分块串行：百度通用 900 字符/块、百度大模型 1800、阿里云 4500；百度系分块
/// 之间隔 1.05s（标准版 QPS=1 口径），单块路径零等待。
class TranslateService : public QObject {
    Q_OBJECT

public:
    explicit TranslateService(QObject *parent = nullptr);

    bool isBusy() const { return m_busy; }

    /// 发起一次翻译（target：auto / 中文 / English / 日本語）。正忙时返回 false（不产生信号）。
    bool translate(const QString &text, const QList<TranslationProvider> &providers,
                   const QString &target = QStringLiteral("auto"));

    /// 中止在飞请求（切语言/关闭时调用）；不产生 finished。
    void cancel();

signals:
    /// 翻译结束。ok=true 时 translated 为译文；ok=false 时 error 是可直接给用户
    /// 看的人话（不含密钥与 URL）。
    void finished(bool ok, const QString &translated, const QString &error);

private:
    struct Entry {
        TranslationProvider provider;
        QString secret;
    };
    QString displayName(const QString &type) const;
    void startProvider();
    void sendChunk();
    void onReplyFinished(QNetworkReply *reply);
    void finishSuccess(const QString &translated);
    void finishFailure(const QString &error);
    void failProvider(const QString &message);

    QNetworkAccessManager m_nam;
    QTimer m_delayTimer;
    bool m_busy = false;
    QString m_source;
    QString m_targetLabel;
    QList<Entry> m_entries;
    int m_entryIndex = -1;
    QStringList m_chunks;
    int m_chunkIndex = 0;
    QStringList m_translatedParts;
    QStringList m_failures;
    bool m_retryBearer = false;
    QNetworkReply *m_reply = nullptr;
};

}  // namespace pet
