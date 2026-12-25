/*
 * Copyright (C) 2026 Alexander Litvinov
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include "ReportStyleSelectionDialog.h"
#include "ReportStyleStore.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QGroupBox>
#include <QHeaderView>
#include <QMouseEvent>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSettings>
#include <QColor>
#include <QBrush>

ReportStyleSelectionDialog::ReportStyleSelectionDialog(const QList<QPair<int, QString>> &speeds,
                                                       const QList<QPair<int, QString>> &params,
                                                       const QMap<int, QSet<int>> &availableParams,
                                                       bool showCurtainOptions,
                                                       QWidget *parent)
    : QDialog(parent)
    , m_speeds(speeds)
    , m_params(params)
    , m_availableParams(availableParams)
{
    setWindowTitle(tr("Select Report Style"));
    setMinimumWidth(560);
    resize(660, 640);

    loadConfigs();

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    mainLayout->addWidget(new QLabel(tr("Select report style profile:"), this));

    m_profileCombo = new QComboBox(this);
    m_profileCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_profileCombo->setToolTip(tr("Choose the visual style (colors, fonts, logo) of the generated report"));
    for (int i = 0; i < m_configs.size(); ++i) {
        QJsonObject obj = m_configs[i].toObject();
        m_profileCombo->addItem(obj["reportStyleName"].toString());
    }
    // Preselect the profile the user last used (the key is shared with the Report
    // Settings dialog), falling back to the default profile when it is missing.
    int initialIndex = -1;
    const QString lastProfile = QSettings().value("lastReportStyleProfile").toString();
    if (!lastProfile.isEmpty())
        initialIndex = m_profileCombo->findText(lastProfile);
    if (initialIndex < 0) {
        for (int i = 0; i < m_profileCombo->count(); ++i) {
            if (m_profileCombo->itemText(i) == "Default Report Style") {
                initialIndex = i;
                break;
            }
        }
    }
    if (initialIndex >= 0)
        m_profileCombo->setCurrentIndex(initialIndex);
    mainLayout->addWidget(m_profileCombo);

    // Curtain table options (shown only for focal plane shutters)
    if (showCurtainOptions) {
        m_printCurtainTableCheckbox = new QCheckBox(tr("Print curtain table"), this);
        m_printCurtainTableCheckbox->setChecked(true);
        m_printCurtainTableCheckbox->setToolTip(tr("Include the curtain timing and slit width table in the report"));
        mainLayout->addWidget(m_printCurtainTableCheckbox);

        m_curtainTableSecondPageCheckbox = new QCheckBox(tr("Place curtain table on the second page"), this);
        m_curtainTableSecondPageCheckbox->setChecked(false);
        m_curtainTableSecondPageCheckbox->setEnabled(true);
        m_curtainTableSecondPageCheckbox->setToolTip(tr("Print the curtain table on a separate second page instead of below the speed table"));
        mainLayout->addWidget(m_curtainTableSecondPageCheckbox);

        // Disable second checkbox when first is unchecked
        connect(m_printCurtainTableCheckbox, &QCheckBox::toggled, m_curtainTableSecondPageCheckbox, &QCheckBox::setEnabled);
    }

    // Speed row rendering option (always shown)
    m_renderUntestedSpeedRowsCheckbox = new QCheckBox(tr("Render untested speed rows"), this);
    m_renderUntestedSpeedRowsCheckbox->setChecked(false);
    m_renderUntestedSpeedRowsCheckbox->setToolTip(tr("Include rows for speeds that were not measured (shown as empty)"));
    mainLayout->addWidget(m_renderUntestedSpeedRowsCheckbox);

    // Measurement charts selection matrix
    QGroupBox *chartsGroup = new QGroupBox(tr("Measurement charts"), this);
    QVBoxLayout *chartsLayout = new QVBoxLayout(chartsGroup);

    if (m_speeds.isEmpty() || m_params.isEmpty()) {
        QLabel *noneLabel = new QLabel(
            tr("No charts are available. A speed needs at least 3 measurements to produce a chart."),
            chartsGroup);
        noneLabel->setWordWrap(true);
        noneLabel->setStyleSheet("color: gray; font-style: italic;");
        chartsLayout->addWidget(noneLabel);
    } else {
        QHBoxLayout *controlsLayout = new QHBoxLayout();
        controlsLayout->addStretch();

        QPushButton *selectAllBtn = new QPushButton(tr("Select All"), chartsGroup);
        selectAllBtn->setToolTip(tr("Select every available chart"));
        QPushButton *clearAllBtn = new QPushButton(tr("Clear All"), chartsGroup);
        clearAllBtn->setToolTip(tr("Deselect all charts"));
        controlsLayout->addWidget(selectAllBtn);
        controlsLayout->addWidget(clearAllBtn);
        chartsLayout->addLayout(controlsLayout);

        m_chartTable = new QTableWidget(m_speeds.size(), m_params.size(), chartsGroup);
        m_chartTable->setToolTip(tr("Tick the charts to include in the report. "
                                    "Rows are speeds, columns are measurements."));

        QStringList headerLabels;
        for (const QPair<int, QString> &p : m_params)
            headerLabels << p.second.section('\n', 0, 0);
        QStringList rowLabels;
        for (const QPair<int, QString> &s : m_speeds)
            rowLabels << s.second;
        m_chartTable->setHorizontalHeaderLabels(headerLabels);
        m_chartTable->setVerticalHeaderLabels(rowLabels);

        for (int c = 0; c < m_params.size(); ++c) {
            if (QTableWidgetItem *headerItem = m_chartTable->horizontalHeaderItem(c)) {
                headerItem->setToolTip(m_params[c].second.section('\n', 1)
                                       + "\n" + tr("Click to check/uncheck all charts in this column"));
            }
        }
        for (int r = 0; r < m_speeds.size(); ++r) {
            if (QTableWidgetItem *headerItem = m_chartTable->verticalHeaderItem(r)) {
                headerItem->setToolTip(tr("Click to check/uncheck all charts for speed %1")
                                       .arg(m_speeds[r].second));
            }
        }

        m_chartTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_chartTable->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        // Clicking a header section toggles the whole column/row at once.
        m_chartTable->horizontalHeader()->setSectionsClickable(true);
        m_chartTable->verticalHeader()->setSectionsClickable(true);
        m_chartTable->horizontalHeader()->setCursor(Qt::PointingHandCursor);
        m_chartTable->verticalHeader()->setCursor(Qt::PointingHandCursor);
        m_chartTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_chartTable->setSelectionMode(QAbstractItemView::NoSelection);
        m_chartTable->setMinimumHeight(160);

        buildChartMatrix();
        chartsLayout->addWidget(m_chartTable, 1);

        // Make the header click behaviour discoverable - it is not obvious.
        QLabel *headerHint = new QLabel(
            tr("Tip: click a row or column header to check/uncheck the whole row or column."),
            chartsGroup);
        headerHint->setWordWrap(true);
        headerHint->setStyleSheet("color: black; font-style: italic;");
        chartsLayout->addWidget(headerHint);

        // Header clicks are handled by eventFilter(): QHeaderView has dead
        // zones a few pixels wide at section boundaries (treated as resize
        // handles), so its own sectionPressed/sectionClicked signals silently
        // drop clicks near an edge. The filter toggles on every press.
        m_chartTable->horizontalHeader()->viewport()->installEventFilter(this);
        m_chartTable->verticalHeader()->viewport()->installEventFilter(this);
        connect(selectAllBtn, &QPushButton::clicked, this, [this]() { setAllChartsChecked(true); });
        connect(clearAllBtn, &QPushButton::clicked, this, [this]() { setAllChartsChecked(false); });
    }

    mainLayout->addWidget(chartsGroup, 1);

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();

    m_okBtn = new QPushButton(tr("OK"), this);
    m_okBtn->setDefault(true);
    m_okBtn->setToolTip(tr("Generate the report with the selected style and charts"));
    m_cancelBtn = new QPushButton(tr("Cancel"), this);
    m_cancelBtn->setToolTip(tr("Cancel report generation"));

    buttonLayout->addWidget(m_okBtn);
    buttonLayout->addWidget(m_cancelBtn);
    mainLayout->addLayout(buttonLayout);

    connect(m_okBtn, &QPushButton::clicked, this, &ReportStyleSelectionDialog::accept);
    connect(m_cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    // Restore the previous chart selection
    loadSavedChartSelection();
}

ReportStyleSelectionDialog::~ReportStyleSelectionDialog()
{
}

bool ReportStyleSelectionDialog::eventFilter(QObject *watched, QEvent *event)
{
    // A press anywhere over a header section toggles the whole row/column,
    // including the few-pixel resize zones at section boundaries where
    // QHeaderView itself would swallow the click. The second click of a fast
    // double-click arrives as MouseButtonDblClick instead of MouseButtonPress,
    // so both events toggle — rapid clicking then works like two separate clicks.
    if (m_chartTable && (event->type() == QEvent::MouseButtonPress
                         || event->type() == QEvent::MouseButtonDblClick)) {
        auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::LeftButton) {
            const QPoint pos = mouseEvent->position().toPoint();
            QHeaderView *hHeader = m_chartTable->horizontalHeader();
            QHeaderView *vHeader = m_chartTable->verticalHeader();
            if (watched == hHeader->viewport()) {
                const int column = hHeader->logicalIndexAt(pos);
                if (column >= 0)
                    toggleChartsInColumn(column);
            } else if (watched == vHeader->viewport()) {
                const int row = vHeader->logicalIndexAt(pos);
                if (row >= 0)
                    toggleChartsInRow(row);
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ReportStyleSelectionDialog::buildChartMatrix()
{
    if (!m_chartTable)
        return;

    const QColor disabledColor(170, 170, 170);

    for (int r = 0; r < m_speeds.size(); ++r) {
        const int tableRow = m_speeds[r].first;
        const QSet<int> available = m_availableParams.value(tableRow);
        for (int c = 0; c < m_params.size(); ++c) {
            const int paramIndex = m_params[c].first;
            QTableWidgetItem *item = new QTableWidgetItem();
            item->setCheckState(Qt::Unchecked);
            if (available.contains(paramIndex)) {
                item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                item->setToolTip(tr("Include the \"%1\" chart for speed %2")
                                 .arg(m_params[c].second.section('\n', 1), m_speeds[r].second));
            } else {
                item->setFlags(Qt::NoItemFlags);
                item->setForeground(QBrush(disabledColor));
                item->setToolTip(tr("Not enough data for this chart (at least 3 measurements are required)"));
            }
            m_chartTable->setItem(r, c, item);
        }
    }
}

void ReportStyleSelectionDialog::setAllChartsChecked(bool checked)
{
    if (!m_chartTable)
        return;

    for (int r = 0; r < m_chartTable->rowCount(); ++r) {
        for (int c = 0; c < m_chartTable->columnCount(); ++c) {
            QTableWidgetItem *item = m_chartTable->item(r, c);
            if (item && (item->flags() & Qt::ItemIsEnabled))
                item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        }
    }
}

void ReportStyleSelectionDialog::toggleChartsInColumn(int column)
{
    if (!m_chartTable || column < 0 || column >= m_chartTable->columnCount())
        return;

    // If every selectable cell in the column is already checked, uncheck the whole
    // column; otherwise check it all. One header click switches between the states.
    bool anyEnabled = false;
    bool allChecked = true;
    for (int r = 0; r < m_chartTable->rowCount(); ++r) {
        QTableWidgetItem *item = m_chartTable->item(r, column);
        if (!item || !(item->flags() & Qt::ItemIsEnabled))
            continue;
        anyEnabled = true;
        if (item->checkState() != Qt::Checked) {
            allChecked = false;
            break;
        }
    }
    if (!anyEnabled)
        return;

    const Qt::CheckState target = allChecked ? Qt::Unchecked : Qt::Checked;
    for (int r = 0; r < m_chartTable->rowCount(); ++r) {
        QTableWidgetItem *item = m_chartTable->item(r, column);
        if (item && (item->flags() & Qt::ItemIsEnabled))
            item->setCheckState(target);
    }
}

void ReportStyleSelectionDialog::toggleChartsInRow(int row)
{
    if (!m_chartTable || row < 0 || row >= m_chartTable->rowCount())
        return;

    bool anyEnabled = false;
    bool allChecked = true;
    for (int c = 0; c < m_chartTable->columnCount(); ++c) {
        QTableWidgetItem *item = m_chartTable->item(row, c);
        if (!item || !(item->flags() & Qt::ItemIsEnabled))
            continue;
        anyEnabled = true;
        if (item->checkState() != Qt::Checked) {
            allChecked = false;
            break;
        }
    }
    if (!anyEnabled)
        return;

    const Qt::CheckState target = allChecked ? Qt::Unchecked : Qt::Checked;
    for (int c = 0; c < m_chartTable->columnCount(); ++c) {
        QTableWidgetItem *item = m_chartTable->item(row, c);
        if (item && (item->flags() & Qt::ItemIsEnabled))
            item->setCheckState(target);
    }
}

void ReportStyleSelectionDialog::loadSavedChartSelection()
{
    QSettings settings;

    if (!m_chartTable)
        return;

    const QString json = settings.value("reportChartSelection").toString();
    if (json.isEmpty())
        return;

    const QJsonArray arr = QJsonDocument::fromJson(json.toUtf8()).array();

    // Stored selection is keyed by speed label so it survives changes to the speed series.
    QMap<QString, QSet<int>> saved;
    for (const QJsonValue &value : arr) {
        const QJsonObject obj = value.toObject();
        saved[obj.value("speed").toString()].insert(obj.value("param").toInt());
    }

    for (int r = 0; r < m_speeds.size(); ++r) {
        const QSet<int> params = saved.value(m_speeds[r].second);
        if (params.isEmpty())
            continue;
        for (int c = 0; c < m_params.size(); ++c) {
            QTableWidgetItem *item = m_chartTable->item(r, c);
            if (item && (item->flags() & Qt::ItemIsEnabled) && params.contains(m_params[c].first))
                item->setCheckState(Qt::Checked);
        }
    }
}

void ReportStyleSelectionDialog::saveChartSelection() const
{
    QSettings settings;

    QJsonArray arr;
    if (m_chartTable) {
        for (int r = 0; r < m_speeds.size() && r < m_chartTable->rowCount(); ++r) {
            for (int c = 0; c < m_params.size() && c < m_chartTable->columnCount(); ++c) {
                QTableWidgetItem *item = m_chartTable->item(r, c);
                if (item && (item->flags() & Qt::ItemIsEnabled) && item->checkState() == Qt::Checked) {
                    QJsonObject obj;
                    obj["speed"] = m_speeds[r].second;
                    obj["param"] = m_params[c].first;
                    arr.append(obj);
                }
            }
        }
    }

    settings.setValue("reportChartSelection",
                      QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact)));
}

void ReportStyleSelectionDialog::accept()
{
    saveChartSelection();

    // Remember the chosen profile so it is preselected the next time this dialog
    // (and the Report Settings dialog) opens.
    const QString profileName = selectedProfileName();
    if (!profileName.isEmpty())
        QSettings().setValue("lastReportStyleProfile", profileName);

    QDialog::accept();
}

QMap<int, QSet<int>> ReportStyleSelectionDialog::chartSelection() const
{
    QMap<int, QSet<int>> result;
    if (!m_chartTable)
        return result;

    for (int r = 0; r < m_speeds.size() && r < m_chartTable->rowCount(); ++r) {
        QSet<int> params;
        for (int c = 0; c < m_params.size() && c < m_chartTable->columnCount(); ++c) {
            QTableWidgetItem *item = m_chartTable->item(r, c);
            if (item && (item->flags() & Qt::ItemIsEnabled) && item->checkState() == Qt::Checked)
                params.insert(m_params[c].first);
        }
        if (!params.isEmpty())
            result.insert(m_speeds[r].first, params);
    }
    return result;
}

void ReportStyleSelectionDialog::loadConfigs()
{
    // Shipped default profile(s) merged with the user's own profiles, so that
    // application updates never hide or overwrite user-created styles.
    m_configs = ReportStyleStore::loadMergedProfiles();
}

QString ReportStyleSelectionDialog::selectedProfileName() const
{
    if (m_profileCombo && m_profileCombo->currentIndex() >= 0) {
        return m_profileCombo->currentText();
    }
    return QString();
}

QJsonObject ReportStyleSelectionDialog::selectedProfile() const
{
    if (!m_profileCombo || m_profileCombo->currentIndex() < 0) {
        return QJsonObject();
    }

    int index = m_profileCombo->currentIndex();
    if (index >= 0 && index < m_configs.size()) {
        return m_configs[index].toObject();
    }
    return QJsonObject();
}

bool ReportStyleSelectionDialog::printCurtainTable() const
{
    return m_printCurtainTableCheckbox ? m_printCurtainTableCheckbox->isChecked() : false;
}

bool ReportStyleSelectionDialog::curtainTableOnSecondPage() const
{
    return m_curtainTableSecondPageCheckbox ? m_curtainTableSecondPageCheckbox->isChecked() : false;
}

bool ReportStyleSelectionDialog::renderUntestedSpeedRows() const
{
    return m_renderUntestedSpeedRowsCheckbox ? m_renderUntestedSpeedRowsCheckbox->isChecked() : false;
}
