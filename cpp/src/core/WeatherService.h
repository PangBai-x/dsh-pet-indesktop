#pragma once

#include <QObject>
#include <QThreadPool>

#include "core/Weather.h"

namespace pet {

/// 天气服务（M4-T12b）：线程边界 + 忙门 + 结果冒泡（对齐旧版 `pet/weather/service.py`）。
///
/// 取数在单线程 QThreadPool 里做（同步客户端 + 局部事件循环），结果经队列信号
/// 回对象线程；同一时刻只允许一次取数/检索（忙门，正忙返回 false 不产生信号）。
/// 气泡呈现由控制器接 `weatherReady` 完成（成功 8000ms / 失败 12000ms）。
class WeatherService : public QObject {
    Q_OBJECT

public:
    /// `http` 可注入（测试假出口）；空 = 默认 QNetworkAccessManager 出口。
    explicit WeatherService(weather::HttpGetter http, QObject *parent = nullptr);
    ~WeatherService() override;

    bool isBusy() const { return m_busy.load(); }

    /// 「查看天气」入口：后台取当前城市天气 → `weatherReady`。
    /// 功能被关 / 没配城市不占忙门，直接发 `weatherReady(false, 文案)`。
    void showWeather(bool enabled, const QString &city, const QString &code);
    /// 添加城市用的城市检索（源 A）→ `citySearchReady`。
    void searchCity(const QString &query);

signals:
    void weatherReady(bool ok, const QString &text);
    void citySearchReady(bool ok, const QList<pet::weather::CityCandidate> &candidates,
                         const QString &error);

private:
    weather::WeatherClient m_client;
    QThreadPool m_pool;
    std::atomic<bool> m_busy{false};
    QString m_pendingQuery;  ///< 检索中的查询词（回调对账用）
};

}  // namespace pet
