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
#include <QComboBox>
#include <QPushButton>
#include <QCheckBox>
#include <QSpinBox>
#include <QTableWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QMap>
#include <QSet>
#include <QPair>
#include <QList>

class ReportStyleSelectionDialog : public QDialog
{
    Q_OBJECT

public:
    // speeds:           (table row, speed label) pairs shown as matrix rows
    // params:           (paramDefs index, "short\nfull (unit)") pairs shown as matrix columns
    // availableParams:  table row -> set of parameter indices that have enough data for a chart
    explicit ReportStyleSelectionDialog(const QList<QPair<int, QString>> &speeds,
                                        const QList<QPair<int, QString>> &params,
                                        const QMap<int, QSet<int>> &availableParams,
                                        bool showCurtainOptions = false,
                                        QWidget *parent = nullptr);
    ~ReportStyleSelectionDialog();

    // Returns the selected profile name, or empty string if cancelled
    QString selectedProfileName() const;
    // Returns the selected profile JSON object, or empty object if not found
    QJsonObject selectedProfile() const;

    // Curtain table options (only relevant when showCurtainOptions is true)
    bool printCurtainTable() const;
    bool curtainTableOnSecondPage() const;

    // Speed row rendering options
    bool renderUntestedSpeedRows() const;

    // Charts selected for the report: table row -> set of paramDefs indices
    QMap<int, QSet<int>> chartSelection() const;

public slots:
    void accept() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void loadConfigs();
    void buildChartMatrix();
    void setAllChartsChecked(bool checked);
    void toggleChartsInColumn(int column);
    void toggleChartsInRow(int row);
    void loadSavedChartSelection();
    void saveChartSelection() const;

    QComboBox *m_profileCombo;
    QPushButton *m_okBtn;
    QPushButton *m_cancelBtn;
    QCheckBox *m_printCurtainTableCheckbox = nullptr;
    QCheckBox *m_curtainTableSecondPageCheckbox = nullptr;
    QCheckBox *m_renderUntestedSpeedRowsCheckbox = nullptr;

    // Chart selection matrix data
    QList<QPair<int, QString>> m_speeds;
    QList<QPair<int, QString>> m_params;
    QMap<int, QSet<int>> m_availableParams;
    QTableWidget *m_chartTable = nullptr;

    QJsonArray m_configs;
};
