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

#include <QMainWindow>
#include <QSettings>
#include <QJsonArray>
#include <QJsonObject>
#include <QDateTime>
#include <QTimer>
#include <QVector>
#include <QMap>
#include <QSet>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QCheckBox>
#include "SerialController.h"
#include "FirmwareUpdateDialog.h"
#include "ReportSettingsDialog.h"
#include "ReportStyleSelectionDialog.h"
#include "StatusRules.h"

class BlinkingRowDelegate;
class SpeedsTableHeader;
class QComboBox;
class QLabel;
class QStatusBar;

struct MeasurementRun {
    double sensor0Time = -999;
    double sensor1Time = -999;
    double curtain1spanAtime = -999;
    double curtain1spanAspeed = -999;
    double curtain2spanAtime = -999;
    double curtain2spanAspeed = -999;
    double slitWidthSensor0 = -999;
    double slitWidthSensor1 = -999;
    double slitWidthAverage = -999;
};

struct RowData {
    QVector<MeasurementRun> runs;
    double avg0 = 0.0;
    double avg1 = 0.0;
    double avg = 0.0;
    double devEV = 0.0;
    QString status;
};


// User selection of which measurement charts to embed into exported/printed reports.
// selection maps a table row (speed) to the set of paramDefs indices to render.
struct ReportChartOptions {
    QMap<int, QSet<int>> selection;
    int chartsPerRow = 2;

    bool isSelected(int row, int paramIndex) const {
        return selection.value(row).contains(paramIndex);
    }

    bool anySelected() const {
        for (auto it = selection.constBegin(); it != selection.constEnd(); ++it) {
            if (!it.value().isEmpty())
                return true;
        }
        return false;
    }
};

namespace Ui {
class MainWindow;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onSpeedSeriesComboBoxActivated(int index);
    void onDeleteSeriesButtonClicked();
    void onBlinkTimerTimeout();
    
    // SerialController slots
    void onAvailablePortsChanged();
    void onIsConnectedChanged();
    void onErrorOccurred(const QString &errorString);
    void onMeasurementReceived(const QJsonObject &result);
    void onSavePDFReportClicked();
    void onSaveHTMLReportClicked();
    void onExportCsvTriggered();
    void onPrintReportTriggered();
    void onSpeedsTableSelectionChanged();
    void onFirmwareUpdateTriggered();
    void onLightSetupToggleClicked();
    void onLightSetupDataReceived(const QJsonObject &data);
    void onConnectToDeviceTriggered();
    void onSaveSessionTriggered();
    void onSaveSessionAsTriggered();
    void onSaveSessionCopyTriggered();
    void onOpenSessionTriggered();
    void onAboutTriggered();
    void onExitTriggered();
    void onStartMeasurementsClicked();
    void onStopCurrentSpeedMeasurementClicked();
    void onClearAllResultsClicked();
    void onMoveToPrevSpeedClicked();
    void onMoveToNextSpeedClicked();
    void onReportSettingsTriggered();
    void onDateFormatTriggered();
    void onNewSessionClicked();
protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void updateSpeedSeriesModel();
    void updateTableForCurrentSeries();
    QJsonArray loadCustomSeries();
    void saveCustomSeries(const QString &name, const QString &speedsStr, bool temporary = false);
    void deleteCustomSeries(int index);
    bool validateSpeeds(const QString &speedsStr);
    void cleanupTemporaryCustomSeries();
    
    static const QString APP_VERSION;
    
    void startMeasurement(int row);
    void sendMeasurementRequest();
    void finalizeMeasurement(bool aborted = false);
    void handleMeasurementError(const QString &message);
    void showSessionComplete();
    QString formatSpeed(double ms);
    void applyStatusToRow(int row, const QString &status);
    void updateDetailPanel(int row);
    void updateDeviceStatusBar();

    void setupLightSetupPanel();
    void showLightSetupContent();
    void hideLightSetupContent();

    Ui::MainWindow *ui;
    QSettings m_settings;
    QVector<StatusRule> m_statusRules;
    QLabel *m_statusRulesSummaryLabel = nullptr;
    QPushButton *m_statusRulesButton = nullptr;
    SerialController m_serialController;
    int m_previousSpeedSeriesIndex = 0;
    
    // Light Setup panel members
    bool m_lightSetupActive = false;
    QPushButton *m_lightSetupToggleButton = nullptr;
    QLabel *m_lightSetupQualityLabel = nullptr;
    QProgressBar *m_lightSetupSensor1Bar = nullptr;
    QProgressBar *m_lightSetupSensor2Bar = nullptr;
    
    int m_currentMeasurementRow = -1;
    int m_measurementsTotal = 0;
    int m_measurementsDone = 0;
    QVector<MeasurementRun> m_currentRuns;
    QVector<RowData> m_rowsData;

    QString generateReportHtml(const QJsonObject &reportStyle = QJsonObject(), bool printCurtainTable = true, bool curtainTableOnSecondPage = false, bool renderUntestedSpeedRows = false, const ReportChartOptions &chartOptions = ReportChartOptions());
    QString generateFooterHtml(const QJsonObject &reportStyle = QJsonObject());
    QDateTime m_reportGeneratedAt;
    void applyReportStyleToHtml(QString &html, const QJsonObject &style);
    QJsonObject selectReportStyle(bool &printCurtainTable, bool &curtainTableOnSecondPage, bool &renderUntestedSpeedRows, ReportChartOptions &chartOptions);
    QString buildChartsSectionHtml(const QJsonObject &reportStyle, const ReportChartOptions &chartOptions);
    void renderReportWithFooter(QPagedPaintDevice *device, const QString &mainHtml, const QString &footerHtml);

    bool m_sessionMeasurementsActive = false;

    QTimer m_blinkTimer;
    BlinkingRowDelegate *m_delegate = nullptr;
    SpeedsTableHeader *m_speedsHeader = nullptr;
    QVector<int> m_speedsColumnWidths; // user-resized column widths (-1 = auto-fit)

    QMap<int, QVector<MeasurementRun>> m_rowMeasurements;
    QScrollArea *m_detailScrollArea = nullptr;
    QWidget *m_detailContentWidget = nullptr;
    QVBoxLayout *m_detailContentLayout = nullptr;
    QLabel *m_detailTitleLabel = nullptr;
    QLabel *m_deviceStatusLabel = nullptr;

    bool m_sessionDirty = false;

    // Session file management
    QString m_currentSessionFilePath;
    QDateTime m_sessionMeasuredAt;
    QString m_sessionDeviceName;
    QString m_sessionDeviceSerial;
    QString m_sessionFirmware;
    QString m_sessionHardware;
    static const int MAX_RECENT_SESSIONS = 8;

    bool saveSessionInteractive();
    bool saveSessionAsInteractive();
    QJsonObject buildSessionJson();
    bool saveSessionToFile(const QString &filePath);
    bool restoreSessionFromFile(const QString &fileName);
    bool maybeSaveSession();
    void openRecentSession(const QString &filePath);
    void addToRecentSessionFiles(const QString &filePath);
    void updateRecentSessionsMenu();
    QString suggestedSessionFileName() const;
    QString sessionDialogDirectory() const;
    QString buildReportFileName(const QString &extension) const;
    QString buildExportFileName(const QString &prefix, const QString &extension) const;
    void captureSessionDeviceInfo();
    QString reportDeviceName() const;
    QString reportDeviceSerial() const;
    QString reportFirmwareVersion() const;
    QString reportHardwareVersion() const;
    QString reportMeasurementDate() const;
    QString buildCsvContent(const QList<int> &rows,
                            const QSet<int> &aggregateColumns,
                            const QSet<int> &runColumns,
                            bool exportAggregates,
                            bool exportRuns,
                            bool exportMetadata) const;
    void setSessionDirty(bool dirty);
    void updateWindowTitle();

    // Measurement session state management
    bool hasSessionData() const;
    bool hasMeasurementResults() const;
    int findNextUnmeasuredRow(int fromRow) const;
    QCheckBox *rowMeasureCheckBox(int row) const;
    bool isRowSelectedForMeasure(int row) const;
    void updateRowMeasureAppearance(int row);
    void clearRowResults(int row);
    void resetRowResults(int row);
    void updateRowConsistency(int row);
    void updateParameterLocks();
    void recalculateAllStatuses();
    void setupStatusRulesPanel();
    void onWarnFailSettingsTriggered();
    void updateStatusRulesSummary();
    void loadStatusRulesFromSettings();
    void saveStatusRulesToSettings();
    QJsonArray statusRulesToJson() const;
    void applyStatusRulesFromJson(const QJsonArray &rules);
    void applyLegacyThresholds(int warnIndex, int failIndex);
    QString statusForRow(int row) const;
    void clearAllResultsData();
    QWidget *m_sessionBanner = nullptr;
};
