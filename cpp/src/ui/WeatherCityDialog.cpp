#include "ui/WeatherCityDialog.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QVBoxLayout>

namespace pet {

namespace {
const QString kIdleText =
    QStringLiteral("输入城市名后点「搜索」，或直接添加手填的名字（如 鹿城区）");
const QString kSearchingText = QStringLiteral("搜索中…");
}  // namespace

WeatherCityDialog::WeatherCityDialog(QWidget *parent) : QDialog(parent) {
    setObjectName(QStringLiteral("weatherCityDialog"));
    setWindowTitle(QStringLiteral("添加天气城市"));
    setModal(true);
    setMinimumWidth(360);

    auto *root = new QVBoxLayout(this);
    root->addWidget(new QLabel(QStringLiteral("城市名"), this));

    auto *queryRow = new QHBoxLayout;
    m_nameEdit = new QLineEdit(this);
    m_nameEdit->setObjectName(QStringLiteral("weatherCityName"));
    m_nameEdit->setPlaceholderText(QStringLiteral("城市名，如 鹿城区 / 北京 / Tokyo"));
    m_searchButton = new QPushButton(QStringLiteral("搜索"), this);
    m_searchButton->setObjectName(QStringLiteral("weatherCitySearch"));
    queryRow->addWidget(m_nameEdit, 1);
    queryRow->addWidget(m_searchButton);
    root->addLayout(queryRow);

    m_results = new QListWidget(this);
    m_results->setObjectName(QStringLiteral("weatherCityResults"));
    m_results->setMinimumHeight(120);
    m_results->setSelectionMode(QAbstractItemView::SingleSelection);
    root->addWidget(m_results, 1);

    m_statusLabel = new QLabel(kIdleText, this);
    m_statusLabel->setObjectName(QStringLiteral("weatherCityStatus"));
    m_statusLabel->setWordWrap(true);
    root->addWidget(m_statusLabel);

    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    m_cancelButton = new QPushButton(QStringLiteral("取消"), this);
    m_cancelButton->setObjectName(QStringLiteral("weatherCityCancel"));
    m_addButton = new QPushButton(QStringLiteral("添加"), this);
    m_addButton->setObjectName(QStringLiteral("weatherCityAdd"));
    m_addButton->setDefault(true);
    buttons->addWidget(m_cancelButton);
    buttons->addWidget(m_addButton);
    root->addLayout(buttons);

    connect(m_searchButton, &QPushButton::clicked, this, &WeatherCityDialog::requestSearch);
    connect(m_nameEdit, &QLineEdit::returnPressed, this, &WeatherCityDialog::requestSearch);
    // 只认真键盘编辑（textEdited）：程序化回填不会把旧候选/旧选择作废。
    connect(m_nameEdit, &QLineEdit::textEdited, this, &WeatherCityDialog::onTextEdited);
    connect(m_results, &QListWidget::itemSelectionChanged, this,
            &WeatherCityDialog::refreshAddEnabled);
    connect(m_addButton, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_cancelButton, &QPushButton::clicked, this, &QDialog::reject);
    refreshAddEnabled();
}

QString WeatherCityDialog::typedName() const {
    return m_nameEdit->text().trimmed();
}

weather::CityCandidate WeatherCityDialog::chosenEntry() const {
    QListWidgetItem *item = m_results->currentItem();
    if (item != nullptr) {
        const QString name = item->data(Qt::UserRole).toString();
        if (!name.isEmpty()) {
            weather::CityCandidate candidate;
            candidate.name = name;
            candidate.code = item->data(Qt::UserRole + 1).toString();
            candidate.region = item->data(Qt::UserRole + 2).toString();
            return candidate;
        }
    }
    const QString typed = weather::normalizeCityName(typedName());
    if (typed.isEmpty())
        return {};
    weather::CityCandidate candidate;
    candidate.name = typed;
    return candidate;
}

QString WeatherCityDialog::chosenName() const { return chosenEntry().name; }

void WeatherCityDialog::onTextEdited() {
    // 输入变了 = 新的查询版本：在飞结果一律作废，搜索按钮放回可点。
    ++m_queryEpoch;
    m_searchButton->setEnabled(true);
    if (m_results->count() > 0)
        m_results->clear();
    m_statusLabel->setText(kIdleText);
    refreshAddEnabled();
}

void WeatherCityDialog::beginSearch() {
    ++m_queryEpoch;
    m_searchButton->setEnabled(false);
    m_statusLabel->setText(kSearchingText);
}

void WeatherCityDialog::setSearchResults(const QList<weather::CityCandidate> &results,
                                         const QString &error, int epoch) {
    if (epoch >= 0 && epoch != m_queryEpoch)
        return;  // 已被用户改掉的那次查询的迟到结果
    m_searchButton->setEnabled(true);
    m_results->clear();
    // 同名候选（朝阳 北京 / 辽宁）才附地区，非重名保持名字本身。
    QStringList names;
    for (const weather::CityCandidate &candidate : results)
        names.append(weather::normalizeCityName(candidate.name));
    for (const weather::CityCandidate &candidate : results) {
        const QString base = weather::normalizeCityName(candidate.name);
        const bool ambiguous = names.count(base) > 1;
        const QString label = weather::cityLabel(candidate.name, candidate.region, ambiguous);
        auto *item = new QListWidgetItem(label, m_results);
        item->setData(Qt::UserRole, label);
        item->setData(Qt::UserRole + 1, candidate.code);
        item->setData(Qt::UserRole + 2, candidate.region);
    }
    if (m_results->count() > 0) {
        m_results->setCurrentRow(0);
        m_statusLabel->setText(QStringLiteral("找到 %1 个候选，选中一个后点「添加」；也可以直接添加手填的名字。")
                                   .arg(m_results->count()));
    } else if (!error.isEmpty()) {
        m_statusLabel->setText(QStringLiteral("搜索失败：%1（可以直接添加你输入的城市名）")
                                   .arg(error));
    } else {
        m_statusLabel->setText(
            QStringLiteral("没有找到这个城市（可以直接添加你输入的城市名）"));
    }
    refreshAddEnabled();
}

void WeatherCityDialog::requestSearch() {
    const QString query = typedName();
    if (query.isEmpty() || !m_searchButton->isEnabled())
        return;
    beginSearch();
    emit searchRequested(query);
}

void WeatherCityDialog::refreshAddEnabled() {
    m_addButton->setEnabled(!chosenName().isEmpty());
}

}  // namespace pet
