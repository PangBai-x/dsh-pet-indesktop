#pragma once

/// 右键菜单「网络信息」弹窗（M4-T37，对齐旧版 `pet/network_info_dialog.py`）：
/// 非模态小窗；打开时取一次数据（后台线程），失败如实显示原因，不轮询；
/// 仅点「重新获取」才再取一次。属地按当前出口 IP 判定。
#include <QDialog>

#include "core/NetworkInfo.h"

class QLabel;
class QPushButton;

namespace pet {

class NetworkInfoDialog : public QDialog {
    Q_OBJECT
public:
    /// ``autoFetch`` = 构造即取一次数据（测试传 false 跳过真实网络请求）。
    explicit NetworkInfoDialog(QWidget *parent = nullptr, bool autoFetch = true);
    ~NetworkInfoDialog() override;

public slots:
    void refresh();
    void onFetched(const networkinfo::NetworkSnapshot &snap);

private:
    void setField(QLabel *value, const QString &text, bool ok = true);

    QLabel *m_ip = nullptr;
    QLabel *m_place = nullptr;
    QLabel *m_china = nullptr;
    QLabel *m_isp = nullptr;
    QLabel *m_source = nullptr;
    QLabel *m_google = nullptr;
    QLabel *m_github = nullptr;
    QLabel *m_meta = nullptr;
    QLabel *m_errors = nullptr;
    QPushButton *m_refreshBtn = nullptr;
    QObject *m_currentTask = nullptr;
};

}  // namespace pet
