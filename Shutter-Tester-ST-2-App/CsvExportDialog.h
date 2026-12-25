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
#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>

class QCheckBox;
class QListWidget;
class QPushButton;

// Lets the user pick the speeds and the columns to export. The CSV has two
// sections: aggregate results (one row per speed) and raw measurement runs
// (one row per run); columns and section visibility are configured separately.
class CsvExportDialog : public QDialog
{
    Q_OBJECT

public:
    enum AggregateColumn {
        AggSpeed = 0,
        AggSensor1Avg,
        AggSensor2Avg,
        AggAverage,
        AggDeviationEv,
        AggCv,
        AggMinMax,
        AggStatus,
        AggRuns,
        AggCurtain1Speed,
        AggCurtain2Speed,
        AggCurtain1Time,
        AggCurtain2Time,
        AggSlitWidthSensor1,
        AggSlitWidthSensor2,
        AggSlitWidthAverage,
        // Appended after the existing ids so saved selections keep their meaning.
        AggSensor1Speed,
        AggSensor2Speed,
        AggAverageSpeed,
        AggregateColumnCount
    };

    enum RunColumn {
        RunSpeed = 0,
        RunIndex,
        RunSensor1Time,
        RunSensor2Time,
        RunCurtain1Time,
        RunCurtain1Speed,
        RunCurtain2Time,
        RunCurtain2Speed,
        RunSlitWidthSensor1,
        RunSlitWidthSensor2,
        RunSlitWidthAverage,
        RunColumnCount
    };

    // speeds: (table row, speed label) pairs for the speeds that have data
    explicit CsvExportDialog(const QList<QPair<int, QString>> &speeds,
                             bool isFocalPlane,
                             QWidget *parent = nullptr);

    QList<int> selectedRows() const;
    QSet<int> selectedAggregateColumns() const;
    QSet<int> selectedRunColumns() const;
    bool exportAggregates() const;
    bool exportRuns() const;
    bool exportMetadata() const;

    // Column headers are shared with the exporter so the dialog labels and
    // the CSV header always match.
    static QString aggregateHeader(int column);
    static QString runHeader(int column);

    // Aggregate column ids in display order (the order of the column list);
    // the exporter emits the selected columns in this order as well.
    static QList<int> aggregateColumnOrder();

public slots:
    void accept() override;

private:
    void buildSpeedList();
    void buildColumnList(QListWidget *list, bool aggregateSection);
    void setAllSpeedsChecked(bool checked);
    void setAllColumnsChecked(QListWidget *list, bool checked);
    void loadSavedSelection();
    void saveSelection() const;

    QList<QPair<int, QString>> m_speeds;
    bool m_isFocalPlane = true;

    QListWidget *m_speedsList = nullptr;
    QCheckBox *m_metadataCheckbox = nullptr;
    QCheckBox *m_aggregatesCheckbox = nullptr;
    QListWidget *m_aggregateList = nullptr;
    QPushButton *m_aggregateSelectAllBtn = nullptr;
    QPushButton *m_aggregateClearAllBtn = nullptr;
    QCheckBox *m_runsCheckbox = nullptr;
    QListWidget *m_runList = nullptr;
    QPushButton *m_runSelectAllBtn = nullptr;
    QPushButton *m_runClearAllBtn = nullptr;
};
