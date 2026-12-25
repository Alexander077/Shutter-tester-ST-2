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
#include "CsvExportDialog.h"

#include <QCheckBox>
#include <QBrush>
#include <QColor>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

namespace {

struct ColumnDef {
    int id;
    const char *label;
    bool focalPlaneOnly;
};

const ColumnDef kAggregateColumns[] = {
    { CsvExportDialog::AggSpeed,            "Speed",                     false },
    { CsvExportDialog::AggSensor1Avg,       "Sen. 1 Avg (ms)",           false },
    { CsvExportDialog::AggSensor2Avg,       "Sen. 2 Avg (ms)",           false },
    { CsvExportDialog::AggAverage,          "Average (ms)",              false },
    { CsvExportDialog::AggSensor1Speed,     "Sen. 1 Avg Speed",          false },
    { CsvExportDialog::AggSensor2Speed,     "Sen. 2 Avg Speed",          false },
    { CsvExportDialog::AggAverageSpeed,     "Avg Speed",                 false },
    { CsvExportDialog::AggDeviationEv,      "Deviation (EV)",            false },
    { CsvExportDialog::AggCv,               "CV (EV/%)",                 false },
    { CsvExportDialog::AggMinMax,           "Min-Max/Spread (EV)",        false },
    { CsvExportDialog::AggStatus,           "Status",                    false },
    { CsvExportDialog::AggRuns,             "Runs",                      false },
    { CsvExportDialog::AggCurtain1Speed,    "Curtain 1 Speed (m/s)",   true  },
    { CsvExportDialog::AggCurtain2Speed,    "Curtain 2 Speed (m/s)",   true  },
    { CsvExportDialog::AggCurtain1Time,     "Curtain 1 Travel Time (ms)", true },
    { CsvExportDialog::AggCurtain2Time,     "Curtain 2 Travel Time (ms)", true },
    { CsvExportDialog::AggSlitWidthSensor1, "Slit Width Sensor 1 (mm)",  true  },
    { CsvExportDialog::AggSlitWidthSensor2, "Slit Width Sensor 2 (mm)",  true  },
    { CsvExportDialog::AggSlitWidthAverage, "Slit Width Average (mm)",   true  },
};

const ColumnDef kRunColumns[] = {
    { CsvExportDialog::RunSpeed,            "Speed",                     false },
    { CsvExportDialog::RunIndex,            "Run",                       false },
    { CsvExportDialog::RunSensor1Time,      "Sensor 1 Time (ms)",        false },
    { CsvExportDialog::RunSensor2Time,      "Sensor 2 Time (ms)",        false },
    { CsvExportDialog::RunCurtain1Time,     "Curtain 1 Travel Time (ms)", true },
    { CsvExportDialog::RunCurtain1Speed,    "Curtain 1 Speed (m/s)",   true  },
    { CsvExportDialog::RunCurtain2Time,     "Curtain 2 Travel Time (ms)", true },
    { CsvExportDialog::RunCurtain2Speed,    "Curtain 2 Speed (m/s)",   true  },
    { CsvExportDialog::RunSlitWidthSensor1, "Slit Width Sensor 1 (mm)",  true  },
    { CsvExportDialog::RunSlitWidthSensor2, "Slit Width Sensor 2 (mm)",  true  },
    { CsvExportDialog::RunSlitWidthAverage, "Slit Width Average (mm)",   true  },
};

const int kAggregateColumnCount = int(sizeof(kAggregateColumns) / sizeof(kAggregateColumns[0]));
const int kRunColumnCount = int(sizeof(kRunColumns) / sizeof(kRunColumns[0]));

} // namespace

CsvExportDialog::CsvExportDialog(const QList<QPair<int, QString>> &speeds,
                                 bool isFocalPlane,
                                 QWidget *parent)
    : QDialog(parent)
    , m_speeds(speeds)
    , m_isFocalPlane(isFocalPlane)
{
    setWindowTitle("Export CSV");
    setMinimumWidth(700);
    resize(800, 720);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QLabel *hint = new QLabel(
        "Select the speeds and the columns to export.", this);
    hint->setWordWrap(true);
    hint->setMaximumWidth(720);
    mainLayout->addWidget(hint);

    m_metadataCheckbox = new QCheckBox("Include session metadata", this);
    m_metadataCheckbox->setToolTip(
        "Write session metadata (camera, parameters, device info, notes) "
        "as # comments at the top of the file");
    m_metadataCheckbox->setChecked(true);
    mainLayout->addWidget(m_metadataCheckbox);

    // Speeds
    QGroupBox *speedsGroup = new QGroupBox("Speeds", this);
    QVBoxLayout *speedsLayout = new QVBoxLayout(speedsGroup);
    m_speedsList = new QListWidget(speedsGroup);
    m_speedsList->setToolTip("Tick the speeds to include in the export");
    m_speedsList->setMinimumHeight(150);
    speedsLayout->addWidget(m_speedsList, 1);

    QHBoxLayout *speedButtonsLayout = new QHBoxLayout();
    speedButtonsLayout->addStretch();
    QPushButton *speedSelectAllBtn = new QPushButton("Select All", speedsGroup);
    speedSelectAllBtn->setToolTip("Select every speed");
    QPushButton *speedClearAllBtn = new QPushButton("Clear All", speedsGroup);
    speedClearAllBtn->setToolTip("Deselect all speeds");
    speedButtonsLayout->addWidget(speedSelectAllBtn);
    speedButtonsLayout->addWidget(speedClearAllBtn);
    speedsLayout->addLayout(speedButtonsLayout);
    // The column lists need the vertical space more than the (usually short) speed list.
    mainLayout->addWidget(speedsGroup, 0);

    // Column lists: aggregates and raw runs side by side
    QHBoxLayout *columnsLayout = new QHBoxLayout();

    QGroupBox *aggregateGroup = new QGroupBox("Aggregate results", this);
    QVBoxLayout *aggregateLayout = new QVBoxLayout(aggregateGroup);
    m_aggregatesCheckbox = new QCheckBox("Include section (one row per speed)", aggregateGroup);
    m_aggregatesCheckbox->setToolTip("Write the aggregate results table to the CSV");
    m_aggregatesCheckbox->setChecked(true);
    aggregateLayout->addWidget(m_aggregatesCheckbox);

    m_aggregateList = new QListWidget(aggregateGroup);
    m_aggregateList->setToolTip("Tick the columns to include in the aggregate table");
    buildColumnList(m_aggregateList, true);
    aggregateLayout->addWidget(m_aggregateList, 1);

    QHBoxLayout *aggregateButtonsLayout = new QHBoxLayout();
    aggregateButtonsLayout->addStretch();
    m_aggregateSelectAllBtn = new QPushButton("Select All", aggregateGroup);
    m_aggregateSelectAllBtn->setToolTip("Select every aggregate column");
    m_aggregateClearAllBtn = new QPushButton("Clear All", aggregateGroup);
    m_aggregateClearAllBtn->setToolTip("Deselect all aggregate columns");
    aggregateButtonsLayout->addWidget(m_aggregateSelectAllBtn);
    aggregateButtonsLayout->addWidget(m_aggregateClearAllBtn);
    aggregateLayout->addLayout(aggregateButtonsLayout);
    columnsLayout->addWidget(aggregateGroup, 1);

    QGroupBox *runGroup = new QGroupBox("Raw measurement runs", this);
    QVBoxLayout *runLayout = new QVBoxLayout(runGroup);
    m_runsCheckbox = new QCheckBox("Include section (one row per run)", runGroup);
    m_runsCheckbox->setToolTip("Write the raw measurement runs table to the CSV");
    m_runsCheckbox->setChecked(true);
    runLayout->addWidget(m_runsCheckbox);

    m_runList = new QListWidget(runGroup);
    m_runList->setToolTip("Tick the columns to include in the raw runs table");
    buildColumnList(m_runList, false);
    runLayout->addWidget(m_runList, 1);

    QHBoxLayout *runButtonsLayout = new QHBoxLayout();
    runButtonsLayout->addStretch();
    m_runSelectAllBtn = new QPushButton("Select All", runGroup);
    m_runSelectAllBtn->setToolTip("Select every raw run column");
    m_runClearAllBtn = new QPushButton("Clear All", runGroup);
    m_runClearAllBtn->setToolTip("Deselect all raw run columns");
    runButtonsLayout->addWidget(m_runSelectAllBtn);
    runButtonsLayout->addWidget(m_runClearAllBtn);
    runLayout->addLayout(runButtonsLayout);
    columnsLayout->addWidget(runGroup, 1);

    mainLayout->addLayout(columnsLayout, 1);

    // Section switches disable the corresponding list and buttons
    connect(m_aggregatesCheckbox, &QCheckBox::toggled, this, [this](bool checked) {
        m_aggregateList->setEnabled(checked);
        m_aggregateSelectAllBtn->setEnabled(checked);
        m_aggregateClearAllBtn->setEnabled(checked);
    });
    connect(m_runsCheckbox, &QCheckBox::toggled, this, [this](bool checked) {
        m_runList->setEnabled(checked);
        m_runSelectAllBtn->setEnabled(checked);
        m_runClearAllBtn->setEnabled(checked);
    });

    connect(speedSelectAllBtn, &QPushButton::clicked, this, [this]() { setAllSpeedsChecked(true); });
    connect(speedClearAllBtn, &QPushButton::clicked, this, [this]() { setAllSpeedsChecked(false); });
    connect(m_aggregateSelectAllBtn, &QPushButton::clicked, this, [this]() { setAllColumnsChecked(m_aggregateList, true); });
    connect(m_aggregateClearAllBtn, &QPushButton::clicked, this, [this]() { setAllColumnsChecked(m_aggregateList, false); });
    connect(m_runSelectAllBtn, &QPushButton::clicked, this, [this]() { setAllColumnsChecked(m_runList, true); });
    connect(m_runClearAllBtn, &QPushButton::clicked, this, [this]() { setAllColumnsChecked(m_runList, false); });

    QHBoxLayout *buttonLayout = new QHBoxLayout();
    buttonLayout->addStretch();
    QPushButton *okBtn = new QPushButton("OK", this);
    okBtn->setDefault(true);
    okBtn->setToolTip("Export the selected speeds and columns to a CSV file");
    QPushButton *cancelBtn = new QPushButton("Cancel", this);
    cancelBtn->setToolTip("Cancel the export");
    buttonLayout->addWidget(okBtn);
    buttonLayout->addWidget(cancelBtn);
    mainLayout->addLayout(buttonLayout);

    connect(okBtn, &QPushButton::clicked, this, &CsvExportDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    buildSpeedList();
    loadSavedSelection();
}

void CsvExportDialog::buildSpeedList()
{
    for (const QPair<int, QString> &speed : m_speeds) {
        QListWidgetItem *item = new QListWidgetItem(speed.second, m_speedsList);
        item->setData(Qt::UserRole, speed.first);
        item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        item->setCheckState(Qt::Checked);
        item->setToolTip(QString("Include speed %1 in the export").arg(speed.second));
    }
}

void CsvExportDialog::buildColumnList(QListWidget *list, bool aggregateSection)
{
    const ColumnDef *defs = aggregateSection ? kAggregateColumns : kRunColumns;
    const int count = aggregateSection ? kAggregateColumnCount : kRunColumnCount;

    for (int i = 0; i < count; ++i) {
        if (defs[i].focalPlaneOnly && !m_isFocalPlane)
            continue;

        QListWidgetItem *item = new QListWidgetItem(QString::fromLatin1(defs[i].label), list);
        item->setData(Qt::UserRole, defs[i].id);

        const bool mandatory = aggregateSection
            ? defs[i].id == AggSpeed
            : (defs[i].id == RunSpeed || defs[i].id == RunIndex);

        if (mandatory) {
            // Speed (and Run number) are always exported. Without the
            // ItemIsUserCheckable flag the checkbox stays checked but the
            // user cannot switch it off; the gray text makes that visible.
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setCheckState(Qt::Checked);
            item->setForeground(QBrush(QColor(110, 110, 110)));
            item->setToolTip("Always included");
        } else {
            item->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
            item->setCheckState(Qt::Checked);
            item->setToolTip(QString("Include the \"%1\" column").arg(QString::fromLatin1(defs[i].label)));
        }
    }
}

void CsvExportDialog::setAllSpeedsChecked(bool checked)
{
    for (int i = 0; i < m_speedsList->count(); ++i) {
        QListWidgetItem *item = m_speedsList->item(i);
        item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
}

void CsvExportDialog::setAllColumnsChecked(QListWidget *list, bool checked)
{
    for (int i = 0; i < list->count(); ++i) {
        QListWidgetItem *item = list->item(i);
        if (item->flags() & Qt::ItemIsUserCheckable)
            item->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
    }
}

void CsvExportDialog::loadSavedSelection()
{
    QSettings settings;
    // Focal plane and leaf shutter sessions expose different columns, so each
    // keeps its own selection; switching shutter type must not reset the other.
    const QString settingsKey = m_isFocalPlane
        ? QStringLiteral("csvExportSelectionFocal")
        : QStringLiteral("csvExportSelectionLeaf");
    const QString json = settings.value(settingsKey).toString();
    if (json.isEmpty())
        return;

    const QJsonObject obj = QJsonDocument::fromJson(json.toUtf8()).object();

    // Speeds are stored by label so the selection survives speed series changes.
    if (obj.contains("speeds")) {
        QSet<QString> labels;
        for (const QJsonValue &value : obj.value("speeds").toArray())
            labels.insert(value.toString());
        for (int i = 0; i < m_speedsList->count(); ++i) {
            QListWidgetItem *item = m_speedsList->item(i);
            item->setCheckState(labels.contains(item->text()) ? Qt::Checked : Qt::Unchecked);
        }
    }

    if (obj.contains("aggregateColumns")) {
        QSet<int> columns;
        for (const QJsonValue &value : obj.value("aggregateColumns").toArray())
            columns.insert(value.toInt());
        for (int i = 0; i < m_aggregateList->count(); ++i) {
            QListWidgetItem *item = m_aggregateList->item(i);
            if (item->flags() & Qt::ItemIsUserCheckable)
                item->setCheckState(columns.contains(item->data(Qt::UserRole).toInt()) ? Qt::Checked : Qt::Unchecked);
        }
    }

    if (obj.contains("runColumns")) {
        QSet<int> columns;
        for (const QJsonValue &value : obj.value("runColumns").toArray())
            columns.insert(value.toInt());
        for (int i = 0; i < m_runList->count(); ++i) {
            QListWidgetItem *item = m_runList->item(i);
            if (item->flags() & Qt::ItemIsUserCheckable)
                item->setCheckState(columns.contains(item->data(Qt::UserRole).toInt()) ? Qt::Checked : Qt::Unchecked);
        }
    }

    if (obj.contains("exportAggregates"))
        m_aggregatesCheckbox->setChecked(obj.value("exportAggregates").toBool());
    if (obj.contains("exportRuns"))
        m_runsCheckbox->setChecked(obj.value("exportRuns").toBool());
    if (obj.contains("exportMetadata"))
        m_metadataCheckbox->setChecked(obj.value("exportMetadata").toBool());
}

void CsvExportDialog::saveSelection() const
{
    QJsonArray speeds;
    for (int i = 0; i < m_speedsList->count(); ++i) {
        QListWidgetItem *item = m_speedsList->item(i);
        if (item->checkState() == Qt::Checked)
            speeds.append(item->text());
    }

    QJsonArray aggregateColumns;
    for (int i = 0; i < m_aggregateList->count(); ++i) {
        QListWidgetItem *item = m_aggregateList->item(i);
        if (item->checkState() == Qt::Checked)
            aggregateColumns.append(item->data(Qt::UserRole).toInt());
    }

    QJsonArray runColumns;
    for (int i = 0; i < m_runList->count(); ++i) {
        QListWidgetItem *item = m_runList->item(i);
        if (item->checkState() == Qt::Checked)
            runColumns.append(item->data(Qt::UserRole).toInt());
    }

    QJsonObject obj;
    obj["speeds"] = speeds;
    obj["aggregateColumns"] = aggregateColumns;
    obj["runColumns"] = runColumns;
    obj["exportAggregates"] = m_aggregatesCheckbox->isChecked();
    obj["exportRuns"] = m_runsCheckbox->isChecked();
    obj["exportMetadata"] = m_metadataCheckbox->isChecked();

    const QString settingsKey = m_isFocalPlane
        ? QStringLiteral("csvExportSelectionFocal")
        : QStringLiteral("csvExportSelectionLeaf");
    QSettings().setValue(settingsKey,
                         QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)));
}

void CsvExportDialog::accept()
{
    if (selectedRows().isEmpty()) {
        QMessageBox::warning(this, "Export CSV", "Select at least one speed to export.");
        return;
    }
    if (!m_aggregatesCheckbox->isChecked() && !m_runsCheckbox->isChecked()) {
        QMessageBox::warning(this, "Export CSV",
                             "Enable at least one section (aggregate results or raw measurement runs).");
        return;
    }

    saveSelection();
    QDialog::accept();
}

QList<int> CsvExportDialog::selectedRows() const
{
    QList<int> rows;
    for (int i = 0; i < m_speedsList->count(); ++i) {
        QListWidgetItem *item = m_speedsList->item(i);
        if (item->checkState() == Qt::Checked)
            rows.append(item->data(Qt::UserRole).toInt());
    }
    return rows;
}

QSet<int> CsvExportDialog::selectedAggregateColumns() const
{
    QSet<int> columns;
    for (int i = 0; i < m_aggregateList->count(); ++i) {
        QListWidgetItem *item = m_aggregateList->item(i);
        if (item->checkState() == Qt::Checked)
            columns.insert(item->data(Qt::UserRole).toInt());
    }
    columns.insert(AggSpeed); // Always exported
    return columns;
}

QSet<int> CsvExportDialog::selectedRunColumns() const
{
    QSet<int> columns;
    for (int i = 0; i < m_runList->count(); ++i) {
        QListWidgetItem *item = m_runList->item(i);
        if (item->checkState() == Qt::Checked)
            columns.insert(item->data(Qt::UserRole).toInt());
    }
    columns.insert(RunSpeed); // Always exported
    columns.insert(RunIndex); // Always exported
    return columns;
}

bool CsvExportDialog::exportAggregates() const
{
    return m_aggregatesCheckbox->isChecked();
}

bool CsvExportDialog::exportRuns() const
{
    return m_runsCheckbox->isChecked();
}

bool CsvExportDialog::exportMetadata() const
{
    return m_metadataCheckbox->isChecked();
}

QString CsvExportDialog::aggregateHeader(int column)
{
    for (const ColumnDef &def : kAggregateColumns) {
        if (def.id == column)
            return QString::fromLatin1(def.label);
    }
    return QString();
}

QString CsvExportDialog::runHeader(int column)
{
    for (const ColumnDef &def : kRunColumns) {
        if (def.id == column)
            return QString::fromLatin1(def.label);
    }
    return QString();
}

QList<int> CsvExportDialog::aggregateColumnOrder()
{
    QList<int> order;
    for (const ColumnDef &def : kAggregateColumns)
        order.append(def.id);
    return order;
}
