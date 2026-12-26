#pragma once

#include <QDialog>
#include <QList>

#include "core/Weather.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;

namespace pet {

/// 添加天气城市对话框（4.4.197，旧版 `pet/weather/menu.py::WeatherCityDialog`）：
/// 联网搜索候选 + **手填兜底**（搜索失败/无结果时仍可直接按输入名添加，如「鹿城区」）；
/// 同名候选才附地区标签（「朝阳 · 辽宁」），非重名保持「杭州」不啰嗦。
/// 查询版本号 `searchEpoch()` 用于丢弃用户改字后迟到的旧搜索结果。
class WeatherCityDialog : public QDialog {
    Q_OBJECT

public:
    explicit WeatherCityDialog(QWidget *parent = nullptr);

    QString typedName() const;
    int searchEpoch() const { return m_queryEpoch; }
    /// 最终要添加的条目：选中候选优先（name=显示标签），否则手填名（code/region 空）。
    weather::CityCandidate chosenEntry() const;
    QString chosenName() const;

    void beginSearch();
    /// 回填搜索结果（GUI 线程调用）；epoch >= 0 且与当前版本不符时原地丢弃。
    void setSearchResults(const QList<weather::CityCandidate> &results, const QString &error,
                          int epoch = -1);

signals:
    void searchRequested(const QString &query);

private slots:
    void requestSearch();
    void onTextEdited();
    void refreshAddEnabled();

private:
    QLineEdit *m_nameEdit = nullptr;
    QPushButton *m_searchButton = nullptr;
    QListWidget *m_results = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPushButton *m_addButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    int m_queryEpoch = 0;
};

}  // namespace pet
