#include "ui/NetworkInfoDialog.h"

#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPushButton>
#include <QRunnable>
#include <QThreadPool>
#include <QVBoxLayout>

namespace pet {

namespace {

class FetchTask : public QRunnable {
public:
    FetchTask(NetworkInfoDialog *owner, QObject *token)
        : m_owner(owner), m_token(token) {
        setAutoDelete(true);
    }
    void run() override {
        const networkinfo::NetworkSnapshot snap =
            networkinfo::fetchOnce(5000);
        NetworkInfoDialog *owner = m_owner;
        QObject *token = m_token;
        QMetaObject::invokeMethod(owner, [owner, token, snap]() {
            if (owner->property("activeFetchToken").value<QObject *>() == token)
                owner->onFetched(snap);
        });
    }

private:
    NetworkInfoDialog *m_owner = nullptr;
    QObject *m_token = nullptr;
};

QLabel *makeValue(QWidget *parent)
{
    auto *label = new QLabel(QStringLiteral("获取中…"), parent);
    label->setObjectName(QStringLiteral("networkInfoValue"));
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    label->setWordWrap(true);
    return label;
}

}  // namespace

NetworkInfoDialog::NetworkInfoDialog(QWidget *parent, bool autoFetch)
    : QDialog(parent) {
    setWindowTitle(QStringLiteral("网络信息"));
    resize(420, 340);
    setStyleSheet(QStringLiteral(
        "QDialog{background:#fcfcfd;color:#252525;font-size:13px;}"
        "QLabel#networkInfoTitle{font-size:15px;font-weight:600;}"
        "QFrame#networkInfoCard{background:#ffffff;border:1px solid #e2e4e8;border-radius:12px;}"
        "QLabel[role=\"label\"]{color:#777777;font-size:12px;}"
        "QLabel#networkInfoValue{color:#252525;font-size:13px;}"
        "QLabel#networkInfoHint,QLabel#networkInfoErrors{color:#777777;font-size:12px;}"
        "QPushButton{background:#ffffff;color:#252525;border:1px solid #e2e4e8;"
        "border-radius:7px;min-height:26px;padding:3px 14px;}"
        "QPushButton:hover{background:#f4f5f6;}"
        "QPushButton:disabled{color:#999999;}"));

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 14);
    root->setSpacing(10);
    auto *title = new QLabel(QStringLiteral("网络信息"), this);
    title->setObjectName(QStringLiteral("networkInfoTitle"));
    root->addWidget(title);

    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("networkInfoCard"));
    auto *form = new QFormLayout(card);
    form->setContentsMargins(14, 12, 14, 12);
    form->setSpacing(8);
    auto addField = [this, form](const QString &label) {
        QLabel *value = makeValue(this);
        auto *key = new QLabel(label, this);
        key->setProperty("role", QStringLiteral("label"));
        form->addRow(key, value);
        return value;
    };
    m_ip = addField(QStringLiteral("公网 IP"));
    m_place = addField(QStringLiteral("IP 属地"));
    m_china = addField(QStringLiteral("在中国大陆"));
    m_isp = addField(QStringLiteral("运营商"));
    m_source = addField(QStringLiteral("数据源"));
    m_google = addField(QStringLiteral("Google 连通性"));
    m_github = addField(QStringLiteral("GitHub 连通性"));
    m_meta = addField(QStringLiteral("取样时间"));
    root->addWidget(card);

    m_errors = new QLabel(this);
    m_errors->setObjectName(QStringLiteral("networkInfoErrors"));
    m_errors->setWordWrap(true);
    m_errors->hide();
    root->addWidget(m_errors);

    auto *hint = new QLabel(QStringLiteral(
        "属地按当前出口 IP 判定：开启系统代理 / VPN 时显示的是出口节点位置，"
        "「在中国大陆：否」也可能由代理造成。打开时取一次，不轮询。"), this);
    hint->setObjectName(QStringLiteral("networkInfoHint"));
    hint->setWordWrap(true);
    root->addWidget(hint);

    auto *btnRow = new QHBoxLayout;
    m_refreshBtn = new QPushButton(QStringLiteral("重新获取"), this);
    m_refreshBtn->setObjectName(QStringLiteral("networkInfoRefresh"));
    auto *closeBtn = new QPushButton(QStringLiteral("关闭"), this);
    connect(m_refreshBtn, &QPushButton::clicked, this, &NetworkInfoDialog::refresh);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);
    btnRow->addWidget(m_refreshBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    if (autoFetch)
        refresh();
}

NetworkInfoDialog::~NetworkInfoDialog() = default;

void NetworkInfoDialog::setField(QLabel *value, const QString &text, bool ok)
{
    value->setText(text.isEmpty() ? QStringLiteral("获取失败") : text);
    value->setStyleSheet(ok ? QString() : QStringLiteral("color:#c0392b;"));
}

void NetworkInfoDialog::refresh()
{
    m_refreshBtn->setEnabled(false);
    for (QLabel *label : {m_ip, m_place, m_china, m_isp, m_source, m_google, m_github, m_meta})
        label->setText(QStringLiteral("获取中…"));
    m_errors->hide();
    auto *token = new QObject(this);
    m_currentTask = token;
    setProperty("activeFetchToken", QVariant::fromValue<QObject *>(token));
    QThreadPool::globalInstance()->start(new FetchTask(this, token));
}

void NetworkInfoDialog::onFetched(const networkinfo::NetworkSnapshot &snap)
{
    m_refreshBtn->setEnabled(true);
    if (snap.geoOk) {
        setField(m_ip, snap.geo.ip);
        setField(m_place, snap.geo.place().isEmpty() ? QStringLiteral("未返回") : snap.geo.place());
        const int china = snap.geo.isChina();
        setField(m_china, china == 1 ? QStringLiteral("是")
                                     : (china == 0 ? QStringLiteral("否") : QStringLiteral("判定不了")));
        setField(m_isp, snap.geo.isp.isEmpty() ? QStringLiteral("未返回") : snap.geo.isp);
        setField(m_source, snap.geo.source);
    } else {
        setField(m_ip, QString(), false);
        setField(m_place, QString(), false);
        setField(m_china, QString(), false);
        setField(m_isp, QString(), false);
        setField(m_source, QString(), false);
    }
    if (snap.reachability.size() > 0)
        setField(m_google, snap.reachability.at(0).detail,
                 snap.reachability.at(0).ok);
    if (snap.reachability.size() > 1)
        setField(m_github, snap.reachability.at(1).detail,
                 snap.reachability.at(1).ok);
    setField(m_meta, QStringLiteral("%1（%2 秒）")
                         .arg(snap.fetchedAtText)
                         .arg(snap.elapsedSeconds, 0, 'f', 1));
    QStringList errors;
    if (!snap.geoError.isEmpty())
        errors.append(snap.geoError);
    errors.append(snap.sourceErrors);
    if (!errors.isEmpty()) {
        m_errors->setText(QStringLiteral("取数说明：") + errors.join(QStringLiteral("；")));
        m_errors->show();
    }
}

}  // namespace pet
