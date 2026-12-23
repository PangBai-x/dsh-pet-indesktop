#include "core/WeatherService.h"

#include <QMetaObject>

Q_DECLARE_METATYPE(pet::weather::CityCandidate)

namespace pet {

WeatherService::WeatherService(weather::HttpGetter http, QObject *parent)
    : QObject(parent), m_client(std::move(http)) {
    qRegisterMetaType<QList<pet::weather::CityCandidate>>(
        "QList<pet::weather::CityCandidate>");
    m_pool.setMaxThreadCount(1);
}

WeatherService::~WeatherService() {
    m_pool.clear();
    m_pool.waitForDone(15000);
}

void WeatherService::showWeather(bool enabled, const QString &city, const QString &code) {
    // 功能被关 / 没配城市：不占忙门，直接如实证告知（旧版 _safe_bubble 口径）。
    if (!enabled) {
        emit weatherReady(false, weather::kDisabledText);
        return;
    }
    if (city.isEmpty()) {
        emit weatherReady(false, weather::kNoCityText);
        return;
    }
    bool expected = false;
    if (!m_busy.compare_exchange_strong(expected, true))
        return;  // 忙门：正忙吞掉这次点击（旧版 show_weather 口径）
    const QString cityCopy = city;
    const QString codeCopy = code;
    m_pool.start([this, cityCopy, codeCopy]() {
        auto [reading, error] =
            m_client.fetch(cityCopy, codeCopy, weather::kTotalBudgetSeconds);
        const bool ok = error.isEmpty();
        const QString text = ok ? reading.bubbleText() : error;
        QMetaObject::invokeMethod(this,
                                  [this, ok, text]() {
                                      m_busy.store(false);
                                      emit weatherReady(ok, text);
                                  },
                                  Qt::QueuedConnection);
    });
}

void WeatherService::searchCity(const QString &query) {
    bool expected = false;
    if (!m_busy.compare_exchange_strong(expected, true))
        return;
    const QString queryCopy = query;
    m_pool.start([this, queryCopy]() {
        auto [candidates, error] = m_client.searchCities(queryCopy);
        QMetaObject::invokeMethod(
            this,
            [this, candidates, error]() {
                m_busy.store(false);
                emit citySearchReady(error.isEmpty(), candidates, error);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace pet
