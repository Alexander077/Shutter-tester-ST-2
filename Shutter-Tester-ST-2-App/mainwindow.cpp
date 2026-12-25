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
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include "FirmwareUpdateDialog.h"
#include "ConnectionDialog.h"
#include "CsvExportDialog.h"
#include "WarnFailSettingsDialog.h"
#include "ReportChartStyle.h"
#include "AppDateTime.h"
#include "DateFormatDialog.h"
#include "MeasurementErrorDialog.h"
#include "LightSetupLevels.h"
#include <QJsonDocument>
#include <QMessageBox>
#include <QCloseEvent>
#include <QInputDialog>
#include <QDialog>
#include <QVBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QTextEdit>
#include <QDialogButtonBox>
#include <QRegularExpression>
#include <QStyle>
#include <cmath>
#include <QPushButton>
#include <QTableWidgetItem>
#include <QTableWidget>
#include <QHeaderView>
#include <QComboBox>
#include <QCheckBox>
#include <QSignalBlocker>
#include <QColor>
#include <QFont>
#include <QBrush>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QFile>
#include <QTextDocument>
#include <QPdfWriter>
#include <QPrinter>
#include <QPrintDialog>
#include <QFileDialog>
#include <QStandardPaths>
#include <QDir>
#include <QPageSize>
#include <QPageLayout>
#include <QMarginsF>
#include <QDateTime>
#include <limits>
#include <QFileInfo>
#include <QSaveFile>
#include <QMenu>
#include <QScrollArea>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QtCharts/QChartView>
#include <QtCharts/QChart>
#include <QtCharts/QLineSeries>
#include <QtCharts/QValueAxis>
#include <QtCharts/QAbstractSeries>
#include <QtCharts/QXYSeries>
#include <QtCharts/QLegend>
#include <QtCharts/QLegendMarker>
#include <algorithm>
#include <QApplication>
#include <QImage>
#include <QPixmap>
#include <QBuffer>
#include <QGraphicsScene>
#include <QMouseEvent>

namespace {
// Computed parameters that are derived from several raw fields.
enum SyntheticParam {
    NoSyntheticParam = 0,
    Sensor1SpeedParam,
    Sensor2SpeedParam,
    AverageSpeedParam,
    AverageTimeParam
};

struct ParamDef {
    const char* name;
    const char* unit;
    double MeasurementRun::*field; // nullptr for synthetic parameters
    SyntheticParam synthetic = NoSyntheticParam;
};

const ParamDef paramDefs[] = {
    {"Sensor 1 Time", "ms", &MeasurementRun::sensor0Time},
    {"Sensor 2 Time", "ms", &MeasurementRun::sensor1Time},
    {"Curtain 1 Travel Time", "ms", &MeasurementRun::curtain1spanAtime},
    {"Curtain 1 Speed", "m/s", &MeasurementRun::curtain1spanAspeed},
    {"Curtain 2 Travel Time", "ms", &MeasurementRun::curtain2spanAtime},
    {"Curtain 2 Speed", "m/s", &MeasurementRun::curtain2spanAspeed},
    {"Slit Width Sensor 1", "mm", &MeasurementRun::slitWidthSensor0},
    {"Slit Width Sensor 2", "mm", &MeasurementRun::slitWidthSensor1},
    {"Slit Width Average", "mm", &MeasurementRun::slitWidthAverage},
    // Appended so saved report chart selections keep their parameter indices.
    {"Sensor 1 Speed", "1/s", nullptr, Sensor1SpeedParam},
    {"Sensor 2 Speed", "1/s", nullptr, Sensor2SpeedParam},
    {"Average Speed", "1/s", nullptr, AverageSpeedParam},
    {"Average Time", "ms", nullptr, AverageTimeParam},
};
const int paramCount = sizeof(paramDefs) / sizeof(paramDefs[0]);

// Per-run value of a parameter (-999 when not available). Synthetic parameters
// (average time and speeds) are computed from the sensor exposure times.
// Leaf shutter runs may have only one valid sensor; the averages then use
// whatever sensors are available.
double paramValue(const MeasurementRun &run, const ParamDef &def)
{
    switch (def.synthetic) {
    case Sensor1SpeedParam:
        return run.sensor0Time > 0.0 ? 1000.0 / run.sensor0Time : -999.0;
    case Sensor2SpeedParam:
        return run.sensor1Time > 0.0 ? 1000.0 / run.sensor1Time : -999.0;
    case AverageSpeedParam:
        if (run.sensor0Time > 0.0 && run.sensor1Time > 0.0)
            return 2000.0 / (run.sensor0Time + run.sensor1Time);
        if (run.sensor0Time > 0.0)
            return 1000.0 / run.sensor0Time;
        if (run.sensor1Time > 0.0)
            return 1000.0 / run.sensor1Time;
        return -999.0;
    case AverageTimeParam:
        if (run.sensor0Time > 0.0 && run.sensor1Time > 0.0)
            return (run.sensor0Time + run.sensor1Time) / 2.0;
        if (run.sensor0Time > 0.0)
            return run.sensor0Time;
        if (run.sensor1Time > 0.0)
            return run.sensor1Time;
        return -999.0;
    case NoSyntheticParam:
        break;
    }
    return def.field ? run.*(def.field) : -999.0;
}

// Row-level sensor averages over the valid (> 0) sensor values only. For leaf
// shutters a row may have runs with a single valid sensor, so the average is
// weighted by the number of valid samples (-1 = no data for that sensor).
struct SensorTimeAverages {
    double avg0 = -1.0;
    double avg1 = -1.0;
    double avg = -1.0;
};

SensorTimeAverages averageSensorTimes(const QVector<MeasurementRun> &runs)
{
    double sum0 = 0.0;
    double sum1 = 0.0;
    int count0 = 0;
    int count1 = 0;
    for (const MeasurementRun &run : runs) {
        if (run.sensor0Time > 0.0) {
            sum0 += run.sensor0Time;
            ++count0;
        }
        if (run.sensor1Time > 0.0) {
            sum1 += run.sensor1Time;
            ++count1;
        }
    }

    SensorTimeAverages result;
    result.avg0 = count0 > 0 ? sum0 / count0 : -1.0;
    result.avg1 = count1 > 0 ? sum1 / count1 : -1.0;
    const int total = count0 + count1;
    result.avg = total > 0 ? (sum0 + sum1) / total : -1.0;
    return result;
}

// Curtain travel/speed and slit width parameters only exist for focal-plane shutters.
bool paramIsFocalPlaneOnly(const ParamDef &def)
{
    return def.field == &MeasurementRun::curtain1spanAtime
        || def.field == &MeasurementRun::curtain1spanAspeed
        || def.field == &MeasurementRun::curtain2spanAtime
        || def.field == &MeasurementRun::curtain2spanAspeed
        || def.field == &MeasurementRun::slitWidthSensor0
        || def.field == &MeasurementRun::slitWidthSensor1
        || def.field == &MeasurementRun::slitWidthAverage;
}

// Curtain/slit CSV columns must never be exported for leaf shutters, even if
// an old saved selection still lists them.
bool csvAggregateColumnIsFocalPlaneOnly(int column)
{
    switch (column) {
    case CsvExportDialog::AggCurtain1Speed:
    case CsvExportDialog::AggCurtain2Speed:
    case CsvExportDialog::AggCurtain1Time:
    case CsvExportDialog::AggCurtain2Time:
    case CsvExportDialog::AggSlitWidthSensor1:
    case CsvExportDialog::AggSlitWidthSensor2:
    case CsvExportDialog::AggSlitWidthAverage:
        return true;
    default:
        return false;
    }
}

bool csvRunColumnIsFocalPlaneOnly(int column)
{
    switch (column) {
    case CsvExportDialog::RunCurtain1Time:
    case CsvExportDialog::RunCurtain1Speed:
    case CsvExportDialog::RunCurtain2Time:
    case CsvExportDialog::RunCurtain2Speed:
    case CsvExportDialog::RunSlitWidthSensor1:
    case CsvExportDialog::RunSlitWidthSensor2:
    case CsvExportDialog::RunSlitWidthAverage:
        return true;
    default:
        return false;
    }
}

// Chart parameter display order: sensor times, average time, derived speeds,
// then the focal-plane parameters. Shared by the report chart matrix columns
// and the per-row chart order in the report.
const QVector<int> &chartParamOrder()
{
    static const QVector<int> order = {0, 1, 12, 9, 10, 11, 2, 3, 4, 5, 6, 7, 8};
    return order;
}

int chartParamOrderIndex(int paramIndex)
{
    const int pos = chartParamOrder().indexOf(paramIndex);
    return pos >= 0 ? pos : chartParamOrder().size() + paramIndex;
}

// The other parameter of a paired chart (indices into paramDefs), or -1 when
// the parameter has no pair. Report charts of a pair share one Y scale so the
// two curves can be compared visually.
int pairedParamIndex(int paramIndex)
{
    switch (paramIndex) {
    case 0: return 1;   // Sensor 1 Time <-> Sensor 2 Time
    case 1: return 0;
    case 9: return 10;  // Sensor 1 Speed <-> Sensor 2 Speed
    case 10: return 9;
    case 2: return 4;   // Curtain 1 Travel Time <-> Curtain 2 Travel Time
    case 4: return 2;
    case 3: return 5;   // Curtain 1 Speed <-> Curtain 2 Speed
    case 5: return 3;
    case 6: return 7;   // Slit Width Sensor 1 <-> Sensor 2
    case 7: return 6;
    default: return -1;
    }
}

// Sensor exposure times are displayed with 3 decimals; other parameters with 2.
int paramDecimals(const ParamDef &def)
{
    return (def.field == &MeasurementRun::sensor0Time
            || def.field == &MeasurementRun::sensor1Time
            || def.synthetic == AverageTimeParam) ? 3 : 2;
}

// Measured speed as the 1/N fraction (denominator with 2 decimals) or seconds
// for long exposures — the first line of the speed table result cells.
QString speedFractionText(double ms)
{
    if (ms <= 0.0)
        return QStringLiteral("-");
    const double den = 1000.0 / ms;
    // Keep the 1/N form while N rounds to at least 1.5 (same switch as before),
    // with N itself rounded to 2 decimals; slower speeds are shown in seconds.
    if (den >= 1.5) {
        QString denText = QString::number(den, 'f', 2);
        denText.remove(QRegularExpression("\\.?0+$"));
        return QStringLiteral("1/%1").arg(denText);
    }
    QString seconds = QString::number(ms / 1000.0, 'f', 2);
    seconds.remove(QRegularExpression("\\.?0+$"));
    return seconds.isEmpty() ? QStringLiteral("1") : seconds;
}

// Column indices of the speed results table.
namespace TableColumn {
enum {
    Speed = 0,
    Sensor1Avg = 1,
    Sensor2Avg = 2,
    Average = 3,
    Cv = 4,
    MinMax = 5,
    Deviation = 6,
    Progress = 7,
    Status = 8,
    MeasureCheck = 9,
    MeasureButton = 10,
    ClearButton = 11,
    Count = 12
};
}

struct RunConsistency {
    int count = 0;
    double cvEv = 0.0;
    double cvPercent = 0.0;
    double minEv = 0.0;
    double maxEv = 0.0;
    double spreadEv = 0.0;
};

RunConsistency computeRunConsistency(const QVector<MeasurementRun> &runs)
{
    QVector<double> averages;
    averages.reserve(runs.size());

    for (const MeasurementRun &run : runs) {
        // Leaf shutter runs may carry only one valid sensor - use it alone
        if (run.sensor0Time > 0.0 && run.sensor1Time > 0.0)
            averages.append((run.sensor0Time + run.sensor1Time) / 2.0);
        else if (run.sensor0Time > 0.0)
            averages.append(run.sensor0Time);
        else if (run.sensor1Time > 0.0)
            averages.append(run.sensor1Time);
    }

    RunConsistency result;
    result.count = averages.size();
    if (result.count < 1)
        return result;

    double sum = 0.0;
    double minValue = averages.first();
    double maxValue = averages.first();
    for (double value : averages) {
        sum += value;
        minValue = qMin(minValue, value);
        maxValue = qMax(maxValue, value);
    }

    const double mean = sum / result.count;

    // Min-Max: min and max run average as deviations from the mean in EV;
    // Spread: the full max/min range in EV.
    result.minEv = std::log2(minValue / mean);
    result.maxEv = std::log2(maxValue / mean);
    result.spreadEv = std::log2(maxValue / minValue);

    if (result.count < 2)
        return result;

    // CV in percent: classic relative standard deviation (SD / mean).
    // CV in EV: spread of log2(run average / mean) across the runs.
    double squared = 0.0;
    QVector<double> evDiffs;
    evDiffs.reserve(result.count);
    for (double value : averages) {
        squared += (value - mean) * (value - mean);
        evDiffs.append(std::log2(value / mean));
    }
    result.cvPercent = std::sqrt(squared / (result.count - 1)) / mean * 100.0;

    double evSum = 0.0;
    for (double diff : evDiffs)
        evSum += diff;
    const double evMean = evSum / evDiffs.size();

    double evSquared = 0.0;
    for (double diff : evDiffs)
        evSquared += (diff - evMean) * (diff - evMean);
    result.cvEv = std::sqrt(evSquared / (evDiffs.size() - 1));

    return result;
}

// Short column labels for the report chart selection matrix, indexed like paramDefs.
const char* const paramShortNames[] = {
    "S1 Time", "S2 Time",
    "C1 Travel", "C1 Speed", "C2 Travel", "C2 Speed",
    "Slit S1", "Slit S2", "Slit Avg",
    "S1 Speed", "S2 Speed", "Avg Speed",
    "Avg Time"
};

// Extracts the number of valid (>= 0) measurements for one parameter of one row.
int validValueCount(const QVector<MeasurementRun> &runs, const ParamDef &def)
{
    int count = 0;
    for (const MeasurementRun &run : runs) {
        if (paramValue(run, def) >= 0.0)
            ++count;
    }
    return count;
}

// Builds a line chart (run index vs. value) for one parameter, styled with the
// chart settings of the selected report style profile so printed charts match
// the report. Thin wrapper around the shared ReportChartStyle helper.
// forcedYMin/forcedYMax let paired charts share one Y scale.
QChart* createParamChart(const QVector<double> &values, const ParamDef &def,
                         const ChartStyle &style, const QString &title,
                         double forcedYMin = qQNaN(), double forcedYMax = qQNaN())
{
    // The report rasterizes the chart at a higher resolution and scales it down
    // to the page, so all sizes are multiplied to keep them matching the editor
    // preview (see ReportChartStyle::kChartSizeMultiplier).
    return buildParamChart(values, QString::fromUtf8(def.unit), style,
                           ReportChartStyle::kChartSizeMultiplier, title,
                           paramDecimals(def), forcedYMin, forcedYMax);
}

// Renders a chart offscreen and returns it as a base64-encoded PNG image so it
// can be embedded directly into the report HTML (works for PDF, print and HTML).
// Takes ownership of the chart and deletes it after rendering.
QString chartToBase64Png(QChart *chart, const QSize &pixelSize)
{
    if (!chart)
        return QString();

    chart->resize(pixelSize);

    // A standalone QChart has no scene, so wrap it into a temporary one and render
    // the scene directly. Rendering a QChartView offscreen leaves the chart offset.
    QGraphicsScene scene;
    scene.addItem(chart);
    scene.setSceneRect(0, 0, pixelSize.width(), pixelSize.height());

    QImage image(pixelSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    scene.render(&painter, QRectF(0, 0, pixelSize.width(), pixelSize.height()),
                              QRectF(0, 0, pixelSize.width(), pixelSize.height()));
    painter.end();

    // The scene does not take ownership of its items, so dispose of the chart here.
    scene.removeItem(chart);
    delete chart;

    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    buffer.close();

    return QString::fromLatin1(bytes.toBase64());
}

const char* const kStatusRulesSettingsKey = "statusRules";

QString statusForMetric(double metric, double warn, double fail)
{
    if (metric <= warn)
        return QStringLiteral("PASS");
    if (metric <= fail)
        return QStringLiteral("WARN");
    return QStringLiteral("FAIL");
}

QColor statusColorFor(const QString &status)
{
    if (status == "PASS") return QColor("green");
    if (status == "WARN") return QColor("#ef6c00");
    return QColor("red");
}

QString measurementFailureText(double s0, double s1)
{
    auto describe = [](double value) -> QString {
        switch (static_cast<int>(value)) {
        case -1: return QStringLiteral("Light is too dim.");
        case -2: return QStringLiteral("Light is too bright.");
        case -3: return QStringLiteral("Invalid measurement data.");
        case -4: return QStringLiteral("Both sensors must see the shutter.");
        case -5: return QStringLiteral("This measurement is not available for leaf shutters.");
        case -6: return QStringLiteral("Sensor time is too short.");
        case -999: return QStringLiteral("The device returned invalid measurement data.");
        default: return QStringLiteral("Invalid sensor reading (code %1).").arg(value);
        }
    };

    if (s0 < 0 && s1 < 0) {
        if (static_cast<int>(s0) == static_cast<int>(s1))
            return QStringLiteral("Both sensors: ") + describe(s0);
        return QStringLiteral("Sensor 1: %1\nSensor 2: %2").arg(describe(s0), describe(s1));
    }
    if (s0 < 0)
        return QStringLiteral("Sensor 1: ") + describe(s0);
    return QStringLiteral("Sensor 2: ") + describe(s1);
}

// Detail-panel chart view that shows a pointing-hand cursor over the legend,
// hinting that the legend entries toggle series visibility.
class LegendHoverChartView : public QChartView
{
public:
    explicit LegendHoverChartView(QChart *chart, QWidget *parent = nullptr)
        : QChartView(chart, parent)
    {
        viewport()->setMouseTracking(true);
    }

protected:
    void mouseMoveEvent(QMouseEvent *event) override
    {
        QChartView::mouseMoveEvent(event);
        QChart *c = chart();
        const bool overLegend = c && c->legend() && c->legend()->isVisible()
            && mapFromScene(c->legend()->sceneBoundingRect()).boundingRect().contains(event->pos());
        if (overLegend)
            viewport()->setCursor(Qt::PointingHandCursor);
        else
            viewport()->unsetCursor();
    }

    void leaveEvent(QEvent *event) override
    {
        viewport()->unsetCursor();
        QChartView::leaveEvent(event);
    }
};
}

const QString MainWindow::APP_VERSION = "0.9.0";

// Horizontal header of the speed results table. Data columns can be resized with
// the mouse; until the user drags a section boundary they keep filling the
// viewport proportionally (the previous Stretch behavior). Action columns
// (checkbox/buttons) always follow their contents.
class SpeedsTableHeader : public QHeaderView {
public:
    explicit SpeedsTableHeader(QWidget *parent = nullptr)
        : QHeaderView(Qt::Horizontal, parent)
    {
        connect(this, &QHeaderView::sectionResized, this, [this](int logicalIndex, int, int) {
            if (m_distributing || m_rebuilding || m_autoFitColumns.contains(logicalIndex))
                return;
            m_userAdjusted = true;
        });
    }

    void setAutoFitColumns(const QVector<int> &columns) { m_autoFitColumns = columns; }

    bool isUserAdjusted() const { return m_userAdjusted; }
    void setUserAdjusted(bool adjusted) { m_userAdjusted = adjusted; }

    // Current widths of the resizable columns; -1 marks auto-fit columns.
    QVector<int> dataColumnWidths() const
    {
        QVector<int> widths;
        widths.reserve(count());
        for (int i = 0; i < count(); ++i)
            widths.append(m_autoFitColumns.contains(i) ? -1 : sectionSize(i));
        return widths;
    }

    void applyDataColumnWidths(const QVector<int> &widths)
    {
        m_distributing = true;
        for (int i = 0; i < count() && i < widths.size(); ++i) {
            if (widths[i] > 0 && !m_autoFitColumns.contains(i))
                resizeSection(i, widths[i]);
        }
        m_distributing = false;
    }

    // Splits the space left by the auto-fit columns between the data columns
    // proportionally to their current sizes.
    void distributeDataColumns()
    {
        if (count() == 0)
            return;

        QVector<int> dataColumns;
        int fixedWidth = 0;
        for (int i = 0; i < count(); ++i) {
            if (m_autoFitColumns.contains(i))
                fixedWidth += sectionSize(i);
            else
                dataColumns.append(i);
        }
        if (dataColumns.isEmpty())
            return;

        const int available = width() - fixedWidth;
        if (available <= 0)
            return;

        int currentTotal = 0;
        for (int column : dataColumns)
            currentTotal += sectionSize(column);

        m_distributing = true;
        if (currentTotal <= 0) {
            const int each = qMax(minimumSectionSize(), available / dataColumns.size());
            for (int column : dataColumns)
                resizeSection(column, each);
        } else {
            int used = 0;
            for (int i = 0; i < dataColumns.size(); ++i) {
                const int column = dataColumns[i];
                int sectionWidth = (i == dataColumns.size() - 1)
                        ? available - used
                        : qRound(double(sectionSize(column)) * available / currentTotal);
                sectionWidth = qMax(minimumSectionSize(), sectionWidth);
                resizeSection(column, sectionWidth);
                used += sectionWidth;
            }
        }
        m_distributing = false;
    }

    void beginRebuild() { m_rebuilding = true; }
    void endRebuild() { m_rebuilding = false; }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QHeaderView::resizeEvent(event);
        if (!m_userAdjusted && !m_rebuilding)
            distributeDataColumns();
    }

private:
    QVector<int> m_autoFitColumns;
    bool m_userAdjusted = false;
    bool m_distributing = false;
    bool m_rebuilding = false;
};

class BlinkingRowDelegate : public QStyledItemDelegate {
public:
    int blinkingRow = -1;
    int alpha = 0;
    bool fadingIn = true;
    QVector<bool> measureDisabledRows; // Rows excluded from the automatic run are faded out

    BlinkingRowDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyleOptionViewItem opt = option;
        if (opt.state & QStyle::State_Selected) {
            // === НАСТРОЙКА ЦВЕТА ВЫДЕЛЕНИЯ РЯДА ===
            // Здесь можно менять цвет выделения выбранного ряда
            opt.palette.setColor(QPalette::Highlight, QColor("#eeeeee"));      // серый фон
            opt.palette.setColor(QPalette::HighlightedText, QColor("black"));   // чёрный текст
        }
        QStyledItemDelegate::paint(painter, opt, index);

        // Gray out rows excluded from the automatic measurement run
        if (index.row() < measureDisabledRows.size() && measureDisabledRows[index.row()]) {
            painter->save();
            painter->fillRect(option.rect, QColor(200, 200, 200, 100)); // semi-transparent gray overlay
            painter->restore();
        }

        if (index.row() == blinkingRow && alpha > 0) {
            painter->save();
            QColor color("green");
            color.setAlpha(alpha);
            QPen pen(color, 3); // Thicker pen for visibility
            painter->setPen(pen);
            QRect rect = option.rect;
            // Draw lines to simulate row border
            if (index.column() == 0) {
                painter->drawLine(rect.topLeft(), rect.bottomLeft());
            }
            if (index.column() == index.model()->columnCount() - 1) {
                painter->drawLine(rect.topRight(), rect.bottomRight());
            }
            // Draw top and bottom lines for all cells in the row
            painter->drawLine(rect.topLeft(), rect.topRight());
            painter->drawLine(rect.bottomLeft(), rect.bottomRight());
            painter->restore();
        }
    }
};

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
{
    ui->setupUi(this);

    updateWindowTitle();

    m_speedsHeader = new SpeedsTableHeader(ui->speedsTableWidget);
    m_speedsHeader->setAutoFitColumns({TableColumn::MeasureCheck, TableColumn::MeasureButton, TableColumn::ClearButton});
    ui->speedsTableWidget->setHorizontalHeader(m_speedsHeader);

    const QVariantList savedColumnWidths = m_settings.value("speedsTableColumnWidths").toList();
    if (savedColumnWidths.size() == TableColumn::Count) {
        bool hasWidths = false;
        for (const QVariant &width : savedColumnWidths) {
            m_speedsColumnWidths.append(width.toInt());
            hasWidths = hasWidths || width.toInt() > 0;
        }
        if (!hasWidths)
            m_speedsColumnWidths.clear();
    }

    m_delegate = new BlinkingRowDelegate(this);
    ui->speedsTableWidget->setItemDelegate(m_delegate);

    ui->speedsTableWidget->setSelectionBehavior(QAbstractItemView::SelectRows);
    ui->speedsTableWidget->setSelectionMode(QAbstractItemView::SingleSelection);

    m_blinkTimer.setInterval(30); // ~30fps for smooth fade
    connect(&m_blinkTimer, &QTimer::timeout, this, &MainWindow::onBlinkTimerTimeout);

    ui->frameSizeComboBox->addItems({"35 mm", "6x45", "6x6", "6x7"/* , "6x9" */});
    ui->shutterTypeComboBox->addItems({"Focal Plane - Horizontal", "Focal Plane - Vertical", "Leaf Shutter"});
    ui->runsPerSpeedComboBox->addItems({"1", "2", "3", "4", "5"});
    ui->runsPerSpeedComboBox->setCurrentIndex(2); // Default: 3 runs per speed

    ui->deleteSeriesButton->setIcon(QIcon(":/assets/cross.png"));
    ui->deleteSeriesButton->setAutoRaise(true);
    ui->deleteSeriesButton->setEnabled(false);

    // Session banner - shown while a measurement session is active
    m_sessionBanner = new QWidget(this);
    m_sessionBanner->setObjectName("sessionBanner");
    m_sessionBanner->setStyleSheet(
        "#sessionBanner { background-color: #fff3cd; border: 1px solid #e0c06c; border-radius: 4px; }");
    {
        QHBoxLayout *bannerLayout = new QHBoxLayout(m_sessionBanner);
        bannerLayout->setContentsMargins(8, 6, 8, 6);
        bannerLayout->setSpacing(6);
        QLabel *bannerLabel = new QLabel("Measurement session active", m_sessionBanner);
        bannerLabel->setWordWrap(true);
        bannerLabel->setToolTip("Session parameters are locked. Click \"New Session\" to end the current session and change them.");
        QPushButton *newSessionButton = new QPushButton("New Session", m_sessionBanner);
        newSessionButton->setToolTip("End the current session and unlock parameters");
        connect(newSessionButton, &QPushButton::clicked, this, &MainWindow::onNewSessionClicked);
        bannerLayout->addWidget(bannerLabel, 1);
        bannerLayout->addWidget(newSessionButton);
    }
    m_sessionBanner->setVisible(false);
    ui->verticalLayoutLeft->insertWidget(0, m_sessionBanner);

    // Initial Splitter sizes, overridden by the last saved layout
    ui->splitter->setSizes({320, 620, 260});
    if (m_settings.contains("mainWindowGeometry"))
        restoreGeometry(m_settings.value("mainWindowGeometry").toByteArray());
    if (m_settings.contains("mainSplitterState"))
        ui->splitter->restoreState(m_settings.value("mainSplitterState").toByteArray());

    cleanupTemporaryCustomSeries();
    updateSpeedSeriesModel();

    connect(ui->speedSeriesComboBox, QOverload<int>::of(&QComboBox::activated), this, &MainWindow::onSpeedSeriesComboBoxActivated);
    connect(ui->deleteSeriesButton, &QToolButton::clicked, this, &MainWindow::onDeleteSeriesButtonClicked);

    connect(&m_serialController, &SerialController::availablePortsChanged, this, &MainWindow::onAvailablePortsChanged);
    connect(&m_serialController, &SerialController::isConnectedChanged, this, &MainWindow::onIsConnectedChanged);
    connect(&m_serialController, &SerialController::errorOccurred, this, &MainWindow::onErrorOccurred);
    connect(&m_serialController, &SerialController::measurementReceived, this, &MainWindow::onMeasurementReceived);
    connect(&m_serialController, &SerialController::deviceInfoChanged, this, &MainWindow::updateDeviceStatusBar);
    connect(ui->actionSave_PDF_Report, &QAction::triggered, this, &MainWindow::onSavePDFReportClicked);
    connect(ui->actionSave_HTML_Report, &QAction::triggered, this, &MainWindow::onSaveHTMLReportClicked);
    connect(ui->actionExport_CSV, &QAction::triggered, this, &MainWindow::onExportCsvTriggered);
    connect(ui->actionPrint_Report, &QAction::triggered, this, &MainWindow::onPrintReportTriggered);
    connect(ui->actionReport_Style, &QAction::triggered, this, &MainWindow::onReportSettingsTriggered);
    connect(ui->actionDate_Format, &QAction::triggered, this, &MainWindow::onDateFormatTriggered);
    connect(ui->actionWarn_Fail_Conditions, &QAction::triggered, this, &MainWindow::onWarnFailSettingsTriggered);
    connect(ui->actionFirmware_Update, &QAction::triggered, this, &MainWindow::onFirmwareUpdateTriggered);
    connect(ui->actionConnect_To_Device, &QAction::triggered, this, &MainWindow::onConnectToDeviceTriggered);
    connect(ui->actionNew_Session, &QAction::triggered, this, &MainWindow::onNewSessionClicked);
    connect(ui->actionOpen_Session, &QAction::triggered, this, &MainWindow::onOpenSessionTriggered);
    connect(ui->actionSave_Session, &QAction::triggered, this, &MainWindow::onSaveSessionTriggered);
    connect(ui->actionSave_Session_As, &QAction::triggered, this, &MainWindow::onSaveSessionAsTriggered);
    connect(ui->actionSave_Session_Copy, &QAction::triggered, this, &MainWindow::onSaveSessionCopyTriggered);
    connect(ui->actionExit, &QAction::triggered, this, &MainWindow::onExitTriggered);
    connect(ui->actionAbout, &QAction::triggered, this, &MainWindow::onAboutTriggered);

    // Editing report metadata marks the session as modified (title bar indicator)
    connect(ui->cameraModelField, &QLineEdit::textChanged, this, [this]() { setSessionDirty(true); });
    connect(ui->serialNumberField, &QLineEdit::textChanged, this, [this]() { setSessionDirty(true); });
    connect(ui->notesTextEdit, &QTextEdit::textChanged, this, [this]() { setSessionDirty(true); });

    // Populate the Recent Sessions submenu
    updateRecentSessionsMenu();

    // Connect measurement toolbar buttons
    connect(ui->startMeasurementsButton, &QToolButton::clicked, this, &MainWindow::onStartMeasurementsClicked);
    connect(ui->stopCurrentSpeedMeasurementButton, &QToolButton::clicked, this, &MainWindow::onStopCurrentSpeedMeasurementClicked);
    connect(ui->clearAllResultsButton, &QToolButton::clicked, this, &MainWindow::onClearAllResultsClicked);
    connect(ui->moveToPrevSpeedButton, &QToolButton::clicked, this, &MainWindow::onMoveToPrevSpeedClicked);
    connect(ui->moveToNextSpeedButton, &QToolButton::clicked, this, &MainWindow::onMoveToNextSpeedClicked);

    QLayoutItem *spacerItem = ui->verticalLayoutRight->itemAt(ui->verticalLayoutRight->count() - 1);
    if (spacerItem && spacerItem->spacerItem()) {
        ui->verticalLayoutRight->removeItem(spacerItem);
        delete spacerItem;
    }

    m_detailTitleLabel = new QLabel("Measurement Details", this);
    m_detailTitleLabel->setStyleSheet("font-weight: bold; font-size: 13px; margin-top: 6px;");
    ui->verticalLayoutRight->addWidget(m_detailTitleLabel);

    m_detailScrollArea = new QScrollArea(this);
    m_detailScrollArea->setWidgetResizable(true);
    m_detailScrollArea->setFrameShape(QFrame::NoFrame);

    m_detailContentWidget = new QWidget(m_detailScrollArea);
    m_detailContentLayout = new QVBoxLayout(m_detailContentWidget);
    m_detailContentLayout->setContentsMargins(0, 0, 0, 0);

    QLabel *placeholder = new QLabel("Select a speed row to see details");
    placeholder->setAlignment(Qt::AlignCenter);
    placeholder->setStyleSheet("color: gray; font-style: italic; padding: 20px;");
    m_detailContentLayout->addWidget(placeholder);
    m_detailContentLayout->addStretch();

    m_detailScrollArea->setWidget(m_detailContentWidget);
    ui->verticalLayoutRight->addWidget(m_detailScrollArea, 1);

    connect(ui->speedsTableWidget, &QTableWidget::itemSelectionChanged, this, &MainWindow::onSpeedsTableSelectionChanged);

    // Setup device status label in status bar. A permanent widget is not
    // hidden while temporary status messages (save/restore/disconnect, menu
    // status tips) are shown.
    m_deviceStatusLabel = new QLabel(this);
    m_deviceStatusLabel->setStyleSheet("padding: 2px 8px;");
    m_deviceStatusLabel->setToolTip("Current device connection status");
    statusBar()->addPermanentWidget(m_deviceStatusLabel);
    updateDeviceStatusBar();

    // Setup Light Setup panel in the left sidebar
    setupLightSetupPanel();
    setupStatusRulesPanel();
    loadStatusRulesFromSettings();

    onAvailablePortsChanged();
    QTimer::singleShot(0, this, &MainWindow::onConnectToDeviceTriggered);
}

MainWindow::~MainWindow()
{
    delete ui;
}

QJsonArray MainWindow::loadCustomSeries()
{
    QString jsonStr = m_settings.value("customSpeedSeriesJson", "[]").toString();
    QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (doc.isArray()) {
        return doc.array();
    }
    return QJsonArray();
}

void MainWindow::updateSpeedSeriesModel()
{
    ui->speedSeriesComboBox->blockSignals(true);
    ui->speedSeriesComboBox->clear();
    ui->speedSeriesComboBox->addItem("Old Style");
    ui->speedSeriesComboBox->addItem("New Style (ISO)");

    QJsonArray customSeries = loadCustomSeries();
    for (int i = 0; i < customSeries.size(); ++i) {
        QJsonObject obj = customSeries[i].toObject();
        ui->speedSeriesComboBox->addItem(obj["name"].toString());
    }

    ui->speedSeriesComboBox->addItem("Custom...");
    ui->speedSeriesComboBox->blockSignals(false);

    int count = ui->speedSeriesComboBox->count();
    ui->speedSeriesComboBox->setCurrentIndex(m_previousSpeedSeriesIndex < count ? m_previousSpeedSeriesIndex : 0);
    onSpeedSeriesComboBoxActivated(ui->speedSeriesComboBox->currentIndex());
}

void MainWindow::saveCustomSeries(const QString &name, const QString &speedsStr, bool temporary)
{
    QJsonArray series = loadCustomSeries();

    // If an identical series (same name and speeds) already exists, don't add duplicate.
    for (int i = 0; i < series.size(); ++i)
    {
        QJsonObject obj = series[i].toObject();
        if (obj["name"].toString() == name && obj["speeds"].toString() == speedsStr)
        {
            // Select existing entry
            m_previousSpeedSeriesIndex = 2 + i; // combo: 0=Old,1=ISO,2+=custom
            updateSpeedSeriesModel();
            return;
        }
    }

    QJsonObject newObj;
    newObj["name"] = name;
    newObj["speeds"] = speedsStr;
    newObj["temporary"] = temporary;
    series.append(newObj);

    m_settings.setValue("customSpeedSeriesJson", QString::fromUtf8(QJsonDocument(series).toJson(QJsonDocument::Compact)));

    // Newly added custom series will be the last in the custom series array.
    m_previousSpeedSeriesIndex = 2 + (series.size() - 1);
    updateSpeedSeriesModel();
}

void MainWindow::deleteCustomSeries(int index)
{
    QJsonArray series = loadCustomSeries();
    if (index >= 0 && index < series.size()) {
        series.removeAt(index);
        m_settings.setValue("customSpeedSeriesJson", QString::fromUtf8(QJsonDocument(series).toJson(QJsonDocument::Compact)));
        m_previousSpeedSeriesIndex = 0;
        updateSpeedSeriesModel();
    }
}

bool MainWindow::validateSpeeds(const QString &speedsStr)
{
    if (speedsStr.trimmed().isEmpty()) return false;
    QStringList parts = speedsStr.split(',');
    QRegularExpression reInt("^\\d+$");
    QRegularExpression reFrac("^1/\\d+$");
    QSet<QString> seen;

    for (const QString &part : parts) {
        QString speed = part.trimmed();
        QString normalized;
        if (reInt.match(speed).hasMatch()) {
            const int value = speed.toInt();
            if (value <= 0)
                return false;
            normalized = QString::number(value);
        } else if (reFrac.match(speed).hasMatch()) {
            const QStringList fraction = speed.split('/');
            const int denominator = fraction.value(1).toInt();
            if (denominator <= 0)
                return false;
            normalized = QStringLiteral("1/%1").arg(denominator);
        } else {
            return false;
        }

        if (seen.contains(normalized))
            return false;
        seen.insert(normalized);
    }
    return true;
}

void MainWindow::onSpeedSeriesComboBoxActivated(int index)
{
    int count = ui->speedSeriesComboBox->count();
    if (ui->speedSeriesComboBox->currentText() == "Custom...") {
        QDialog dialog(this);
        dialog.setWindowTitle("Create Custom Speed Series");
        dialog.resize(350, 250);

        QVBoxLayout *layout = new QVBoxLayout(&dialog);
        
        layout->addWidget(new QLabel("Series Name:"));
        QLineEdit *nameEdit = new QLineEdit(&dialog);
        layout->addWidget(nameEdit);

        layout->addWidget(new QLabel("Speed Series:"));
        QTextEdit *speedsEdit = new QTextEdit(&dialog);
        speedsEdit->setPlaceholderText("5, 8, 1/2, 1/4, 1/567, etc.");
        layout->addWidget(speedsEdit);

        QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
        layout->addWidget(buttonBox);

        connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

        while (true) {
            if (dialog.exec() == QDialog::Accepted) {
                QString name = nameEdit->text().trimmed();
                QString speeds = speedsEdit->toPlainText();

                if (name.isEmpty()) {
                    QMessageBox::critical(this, "Error", "Series Name cannot be empty.");
                    continue;
                }

                bool nameExists = false;
                const QJsonArray existingSeries = loadCustomSeries();
                for (const QJsonValue &value : existingSeries) {
                    if (value.toObject()["name"].toString().compare(name, Qt::CaseInsensitive) == 0) {
                        nameExists = true;
                        break;
                    }
                }

                if (nameExists) {
                    QMessageBox::critical(this, "Error",
                                          "A speed series with this name already exists.");
                    continue;
                }

                if (validateSpeeds(speeds)) {
                    saveCustomSeries(name, speeds);
                    break;
                } else {
                    QMessageBox::critical(this, "Error", "Invalid speeds format.\nPlease use a format like '1/2, 1/4, 1' or '6'.\nDo not use spaces inside fractions; values must be positive and unique.");
                    continue;
                }
            } else {
                ui->speedSeriesComboBox->setCurrentIndex(m_previousSpeedSeriesIndex);
                break;
            }
        }
    } else {
        m_previousSpeedSeriesIndex = index;
    }

    // Enable delete button only for custom series
    ui->deleteSeriesButton->setEnabled(m_previousSpeedSeriesIndex >= 2 && m_previousSpeedSeriesIndex < ui->speedSeriesComboBox->count() - 1);
    
    updateTableForCurrentSeries();
}

void MainWindow::updateTableForCurrentSeries()
{
    int index = ui->speedSeriesComboBox->currentIndex();
    if (index < 0) return;
    QString text = ui->speedSeriesComboBox->itemText(index);
    if (text == "Custom...") return;

    QStringList speeds;
    if (text == "Old Style") {
        speeds = {"1", "1/2", "1/5", "1/10", "1/25", "1/50", "1/100", "1/200", "1/500"};
    } else if (text == "New Style (ISO)") {
        speeds = {"1", "1/2", "1/4", "1/8", "1/15", "1/30", "1/60", "1/125", "1/250", "1/500", "1/1000", "1/2000"};
    } else {
        QJsonArray customSeries = loadCustomSeries();

        // Map combo box index to custom series index. Combo layout:
        // 0 = Old Style, 1 = New Style (ISO), 2..(2+N-1) = custom series, last = "Custom..."
        int comboIndex = ui->speedSeriesComboBox->currentIndex();
        int customIndex = comboIndex - 2;

        if (customIndex >= 0 && customIndex < customSeries.size())
        {
            QJsonObject obj = customSeries[customIndex].toObject();
            QString speedsStr = obj["speeds"].toString();
            QStringList parts = speedsStr.split(',');
            for (const QString &part : parts)
            {
                speeds.append(part.trimmed());
            }
        }
        else
        {
            // Fallback: search by name (keeps previous behavior for unexpected cases)
            for (int i = 0; i < customSeries.size(); ++i)
            {
                QJsonObject obj = customSeries[i].toObject();
                if (obj["name"].toString() == text)
                {
                    QString speedsStr = obj["speeds"].toString();
                    QStringList parts = speedsStr.split(',');
                    for (const QString &part : parts)
                    {
                        speeds.append(part.trimmed());
                    }
                    break;
                }
            }
        }
    }

    m_rowsData.clear();

    if (m_speedsHeader->isUserAdjusted())
        m_speedsColumnWidths = m_speedsHeader->dataColumnWidths();
    m_speedsHeader->beginRebuild();

    ui->speedsTableWidget->clear();
    m_rowMeasurements.clear();
    QStringList headers = {"Speed", "Sen. 1 avg speed\ntime (ms)", "Sen. 2 avg speed\ntime (ms)", "Avg speed\ntime (ms)", "CV (EV/%)", "Min-Max/Spread (EV)", "Dev. EV", "Progress", "Status", "Measure", "", ""};
    ui->speedsTableWidget->setColumnCount(headers.size());
    ui->speedsTableWidget->setHorizontalHeaderLabels(headers);

    // Explanatory tooltips for the speed table columns
    const QStringList headerTooltips = {
        "Nominal shutter speed",
        "Average measured time of sensor 1",
        "Average measured time of sensor 2",
        "Average measured time of both sensors",
        "Coefficient of variation of run averages: SD of log2(run average / mean) in EV and SD / mean in %",
        "Min and max run average as deviations from the mean in EV, and the max/min spread in EV",
        "Deviation from the nominal speed in EV (log2 of measured/target)",
        "Measurement progress for this speed (completed runs / total runs)",
        "PASS / WARN / FAIL based on the Warn and Fail thresholds",
        "Include this speed in the automatic measurement run (Start all)",
        "Start measuring this speed",
        "Clear the results of this speed"
    };
    for (int col = 0; col < headerTooltips.size(); ++col) {
        if (QTableWidgetItem *headerItem = ui->speedsTableWidget->horizontalHeaderItem(col))
            headerItem->setToolTip(headerTooltips[col]);
    }

    ui->speedsTableWidget->setRowCount(speeds.size());

    ui->speedsTableWidget->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    ui->speedsTableWidget->horizontalHeader()->setSectionResizeMode(TableColumn::MeasureCheck, QHeaderView::ResizeToContents);
    ui->speedsTableWidget->horizontalHeader()->setSectionResizeMode(TableColumn::MeasureButton, QHeaderView::ResizeToContents);
    ui->speedsTableWidget->horizontalHeader()->setSectionResizeMode(TableColumn::ClearButton, QHeaderView::ResizeToContents);
    ui->speedsTableWidget->verticalHeader()->setMinimumSectionSize(40);
    ui->speedsTableWidget->verticalHeader()->setDefaultSectionSize(40);

    for (int i = 0; i < speeds.size(); ++i) {
        QTableWidgetItem *speedItem = new QTableWidgetItem(speeds[i]);
        speedItem->setTextAlignment(Qt::AlignCenter);
        speedItem->setFlags(speedItem->flags() & ~Qt::ItemIsEditable);
        ui->speedsTableWidget->setItem(i, 0, speedItem);

        for (int col = TableColumn::Sensor1Avg; col <= TableColumn::MinMax; ++col) {
            QTableWidgetItem *item = new QTableWidgetItem("-");
            item->setTextAlignment(Qt::AlignCenter);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            ui->speedsTableWidget->setItem(i, col, item);
        }

        QTableWidgetItem *deviationItem = new QTableWidgetItem("-");
        deviationItem->setTextAlignment(Qt::AlignCenter);
        deviationItem->setFlags(deviationItem->flags() & ~Qt::ItemIsEditable);
        ui->speedsTableWidget->setItem(i, TableColumn::Deviation, deviationItem);

        QTableWidgetItem *progressItem = new QTableWidgetItem("-/-");
        progressItem->setTextAlignment(Qt::AlignCenter);
        progressItem->setFlags(progressItem->flags() & ~Qt::ItemIsEditable);
        ui->speedsTableWidget->setItem(i, TableColumn::Progress, progressItem);

        QTableWidgetItem *statusItem = new QTableWidgetItem("-");
        statusItem->setTextAlignment(Qt::AlignCenter);
        statusItem->setFlags(statusItem->flags() & ~Qt::ItemIsEditable);
        ui->speedsTableWidget->setItem(i, TableColumn::Status, statusItem);

        QCheckBox *measureCheckBox = new QCheckBox(this);
        measureCheckBox->setChecked(true);
        measureCheckBox->setToolTip("Include this speed in the automatic measurement run (Start all)");
        connect(measureCheckBox, &QCheckBox::toggled, this, [this, i](bool) {
            setSessionDirty(true);
            updateRowMeasureAppearance(i);
        });

        QWidget *checkBoxContainer = new QWidget(this);
        QHBoxLayout *checkBoxLayout = new QHBoxLayout(checkBoxContainer);
        checkBoxLayout->setContentsMargins(0, 0, 0, 0);
        checkBoxLayout->setAlignment(Qt::AlignCenter);
        checkBoxLayout->addWidget(measureCheckBox);
        ui->speedsTableWidget->setCellWidget(i, TableColumn::MeasureCheck, checkBoxContainer);

        QPushButton *measureButton = new QPushButton("Measure", this);
        measureButton->setToolTip("Measure this speed now (runs this speed only)");
        connect(measureButton, &QPushButton::clicked, this, [this, i]() {
            startMeasurement(i);
        });
        ui->speedsTableWidget->setCellWidget(i, TableColumn::MeasureButton, measureButton);

        QPushButton *clearButton = new QPushButton("Clear", this);
        clearButton->setToolTip("Clear the measurement results of this speed");
        connect(clearButton, &QPushButton::clicked, this, [this, i]() {
            clearRowResults(i);
        });
        ui->speedsTableWidget->setCellWidget(i, TableColumn::ClearButton, clearButton);
    }

    m_speedsHeader->setUserAdjusted(false);
    if (m_speedsColumnWidths.size() == TableColumn::Count) {
        m_speedsHeader->applyDataColumnWidths(m_speedsColumnWidths);
        m_speedsHeader->setUserAdjusted(true);
    } else {
        m_speedsHeader->distributeDataColumns();
    }
    m_speedsHeader->endRebuild();

    if (m_delegate)
        m_delegate->measureDisabledRows = QVector<bool>(speeds.size(), false);

    updateParameterLocks();
}

void MainWindow::onDeleteSeriesButtonClicked()
{
    int index = ui->speedSeriesComboBox->currentIndex();
    int count = ui->speedSeriesComboBox->count();
    if (index >= 2 && index < count - 1) {
        QMessageBox::StandardButton reply = QMessageBox::question(this, "Confirm Deletion",
                                      "Are you sure you want to delete this custom series?",
                                      QMessageBox::Yes | QMessageBox::No);
        if (reply == QMessageBox::Yes) {
            deleteCustomSeries(index - 2);
        }
    }
}

void MainWindow::onAvailablePortsChanged()
{
}

void MainWindow::onIsConnectedChanged()
{
    if (!m_serialController.isConnected()) {
        if (m_currentMeasurementRow >= 0)
            finalizeMeasurement(true); // the collected runs of the speed are kept
        m_sessionMeasurementsActive = false;
        if (m_lightSetupActive)
            hideLightSetupContent();
        updateParameterLocks();
        statusBar()->showMessage("Device disconnected", 5000);
    }
    updateDeviceStatusBar();
}

void MainWindow::onErrorOccurred(const QString &errorString)
{
    // ui->errorText->setText(errorString);
}

void MainWindow::onBlinkTimerTimeout()
{
    if (m_delegate && m_currentMeasurementRow >= 0) {
        if (m_delegate->fadingIn) {
            m_delegate->alpha += 15;
            if (m_delegate->alpha >= 255) {
                m_delegate->alpha = 255;
                m_delegate->fadingIn = false;
            }
        } else {
            m_delegate->alpha -= 15;
            if (m_delegate->alpha <= 0) {
                m_delegate->alpha = 0;
                m_delegate->fadingIn = true;
            }
        }
        ui->speedsTableWidget->viewport()->update();
    } else if (m_delegate) {
        m_delegate->alpha = 0;
        m_delegate->blinkingRow = -1;
        m_delegate->fadingIn = true;
    }
}

QString MainWindow::formatSpeed(double ms)
{
    if (ms <= 0) return "-";
    return QString("%1\n(%2 ms)").arg(speedFractionText(ms)).arg(ms, 0, 'f', 3);
}

void MainWindow::startMeasurement(int row)
{
    if (!m_serialController.isConnected()) {
        QMessageBox::warning(this, "Error", "Device not connected.");
        return;
    }

    // Starting a measurement leaves the main-panel light setup mode; the
    // measurement request itself also switches the device out of the light screen.
    if (m_lightSetupActive) {
        m_serialController.abortOperation();
        hideLightSetupContent();
    }

    QPushButton *clickedBtn = qobject_cast<QPushButton*>(ui->speedsTableWidget->cellWidget(row, TableColumn::MeasureButton));
    if (clickedBtn && clickedBtn->text() == "Stop") {
        QMessageBox::StandardButton reply = QMessageBox::question(this, "Stop measurements?",
                                      "Stop measurements?",
                                      QMessageBox::Yes | QMessageBox::No);
        if (reply == QMessageBox::Yes) {
            m_serialController.abortOperation();
            finalizeMeasurement(true);
        }
        return;
    }

    if (m_currentMeasurementRow >= 0) {
        if (m_currentMeasurementRow == row) {
            // Already handled by Stop above
            return;
        } else {
            QMessageBox::StandardButton reply = QMessageBox::question(this, "Stop current measuring and start another?",
                                          "Stop current measuring and start another?",
                                          QMessageBox::Yes | QMessageBox::No);
            if (reply == QMessageBox::Yes) {
                m_serialController.abortOperation();
                finalizeMeasurement(true);
                
                // Delay starting the new measurement to allow the hardware to process the abort
                QTimer::singleShot(250, this, [this, row]() {
                    startMeasurement(row);
                });
            }
            return;
        }
    }

    if (!m_sessionMeasuredAt.isValid())
        m_sessionMeasuredAt = QDateTime::currentDateTime();
    captureSessionDeviceInfo();

    m_currentMeasurementRow = row;
    m_measurementsTotal = qMax(1, ui->runsPerSpeedComboBox->currentText().toInt());
    if (m_rowsData.size() <= row)
        m_rowsData.resize(row + 1);

    // A partially measured speed continues from its saved runs; a fully
    // measured row starts over with a clean result set.
    const int keptRuns = m_rowsData[row].runs.size();
    if (keptRuns > 0 && keptRuns < m_measurementsTotal) {
        m_currentRuns = m_rowsData[row].runs;
        m_measurementsDone = keptRuns;
    } else {
        m_currentRuns.clear();
        m_measurementsDone = 0;
        resetRowResults(row);
    }

    ui->speedsTableWidget->item(m_currentMeasurementRow, TableColumn::Progress)->setText(QString("%1/%2").arg(m_measurementsDone).arg(m_measurementsTotal));

    if (m_delegate) {
        m_delegate->blinkingRow = m_currentMeasurementRow;
        m_delegate->alpha = 0;
        m_delegate->fadingIn = true;
    }
    m_blinkTimer.start();
    ui->speedsTableWidget->viewport()->update();

    updateParameterLocks();
    sendMeasurementRequest();
}

void MainWindow::sendMeasurementRequest()
{
    int sensorIndex = ui->frameSizeComboBox->currentIndex();
    int curtainMovement = ui->shutterTypeComboBox->currentIndex();

    QPushButton *btn = qobject_cast<QPushButton*>(ui->speedsTableWidget->cellWidget(m_currentMeasurementRow, TableColumn::MeasureButton));
    if (btn) {
        btn->setText("Stop");
        btn->setEnabled(true);
    }

    m_serialController.requestMeasurement(sensorIndex, curtainMovement);
}

void MainWindow::onMeasurementReceived(const QJsonObject &result)
{
    if (m_currentMeasurementRow < 0) return;

    if (result["status"].toString() != "API_RESPONSE_STATUS_OK") {
        const QString message = result["error"].toString("Unknown measurement error.");
        // A modal dialog opened inside this serial readyRead handler would block
        // incoming serial data (including the embedded Light Setup stream), so
        // the error dialog is shown on the next event-loop turn.
        QTimer::singleShot(0, this, [this, message]() { handleMeasurementError(message); });
        return;
    }

    double s0 = result["sensor0Time"].toDouble(-999.0);
    double s1 = result["sensor1Time"].toDouble(-999.0);

    // A leaf shutter has no two curtains, so one working sensor is enough;
    // the missing sensor is stored as "no data". Focal-plane shutters still
    // need both sensors (curtain speed and slit width require the pair).
    const bool leafShutter = ui->shutterTypeComboBox->currentText() == "Leaf Shutter";
    if (leafShutter) {
        if (s0 <= 0.0 && s1 <= 0.0) {
            const QString message = measurementFailureText(s0, s1);
            QTimer::singleShot(0, this, [this, message]() { handleMeasurementError(message); });
            return;
        }
        if (s0 <= 0.0) s0 = -999.0;
        if (s1 <= 0.0) s1 = -999.0;
    } else if (s0 < 0 || s1 < 0) {
        const QString message = measurementFailureText(s0, s1);
        QTimer::singleShot(0, this, [this, message]() { handleMeasurementError(message); });
        return;
    }

    MeasurementRun run;
    run.sensor0Time = s0;
    run.sensor1Time = s1;
    run.curtain1spanAtime = result["curtain1spanAtime"].toDouble(-999.0);
    run.curtain1spanAspeed = result["curtain1spanAspeed"].toDouble(-999.0);
    run.curtain2spanAtime = result["curtain2spanAtime"].toDouble(-999.0);
    run.curtain2spanAspeed = result["curtain2spanAspeed"].toDouble(-999.0);
    run.slitWidthSensor0 = result["slitWidthSensor0"].toDouble(-999.0);
    run.slitWidthSensor1 = result["slitWidthSensor1"].toDouble(-999.0);
    run.slitWidthAverage = result["slitWidthAverage"].toDouble(-999.0);

    m_rowMeasurements[m_currentMeasurementRow].append(run);
    m_currentRuns.append(run);

    m_measurementsDone++;

    ui->speedsTableWidget->item(m_currentMeasurementRow, TableColumn::Progress)->setText(QString("%1/%2").arg(m_measurementsDone).arg(m_measurementsTotal));

    if (ui->speedsTableWidget->currentRow() == m_currentMeasurementRow) {
        updateDetailPanel(m_currentMeasurementRow);
    }

    if (m_measurementsDone < m_measurementsTotal) {
        sendMeasurementRequest();
    } else {
        finalizeMeasurement(false);
    }
}

void MainWindow::finalizeMeasurement(bool aborted)
{
    if (m_currentMeasurementRow < 0) return;

    m_blinkTimer.stop();
    if (m_delegate) {
        m_delegate->blinkingRow = -1;
        m_delegate->alpha = 0;
        m_delegate->fadingIn = true;
    }
    ui->speedsTableWidget->viewport()->update();

    QPushButton *btn = qobject_cast<QPushButton*>(ui->speedsTableWidget->cellWidget(m_currentMeasurementRow, TableColumn::MeasureButton));
    if (btn) { btn->setText("Measure"); btn->setEnabled(true); }

    const int row = m_currentMeasurementRow;
    m_currentMeasurementRow = -1;

    if (m_measurementsDone == 0) {
        ui->speedsTableWidget->item(row, TableColumn::Progress)->setText("-/-");
        updateParameterLocks();
        return;
    }

    // Collected runs are kept even when the speed was interrupted (Stop,
    // device error or disconnect); the remaining runs can be topped up later.
    // Leaf runs may have data from one sensor only - averages use valid values.
    const SensorTimeAverages averages = averageSensorTimes(m_currentRuns);
    const double avg0 = averages.avg0;
    const double avg1 = averages.avg1;
    const double avg = averages.avg;

    ui->speedsTableWidget->item(row, 1)->setText(formatSpeed(avg0));
    ui->speedsTableWidget->item(row, 2)->setText(formatSpeed(avg1));
    ui->speedsTableWidget->item(row, 3)->setText(formatSpeed(avg));
    ui->speedsTableWidget->item(row, TableColumn::Progress)
        ->setText(QString("%1/%2").arg(m_measurementsDone).arg(m_measurementsTotal));

    QString speedStr = ui->speedsTableWidget->item(row, 0)->text();
    double targetTimeMs = 0.0;
    if (speedStr.contains('/')) {
        QStringList parts = speedStr.split('/');
        if (parts.size() == 2 && parts[1].toDouble() != 0) {
            targetTimeMs = 1000.0 * parts[0].toDouble() / parts[1].toDouble();
        }
    } else {
        targetTimeMs = 1000.0 * speedStr.toDouble();
    }

    RowData &rowData = m_rowsData[row];
    rowData.runs = m_currentRuns;
    rowData.avg0 = avg0;
    rowData.avg1 = avg1;
    rowData.avg = avg;
    updateRowConsistency(row);

    if (targetTimeMs > 0.0) {
        double devEV = std::log2(avg / targetTimeMs);

        rowData.devEV = devEV;

        ui->speedsTableWidget->item(row, TableColumn::Deviation)->setText(QString::number(devEV, 'f', 2));

        applyStatusToRow(row, statusForRow(row));
    }

    // Mark session as changed (unsaved) when any runs were collected
    setSessionDirty(true);

    if (ui->speedsTableWidget->currentRow() == row) {
        updateDetailPanel(row);
    }

    // Auto-advance to the next speed that still needs measurements
    if (m_sessionMeasurementsActive && !aborted) {
        int nextRow = findNextUnmeasuredRow(row + 1);
        if (nextRow >= 0) {
            QTimer::singleShot(250, this, [this, nextRow]() {
                startMeasurement(nextRow);
            });
        } else {
            showSessionComplete();
        }
    }

    updateParameterLocks();
}

void MainWindow::handleMeasurementError(const QString &message)
{
    if (m_currentMeasurementRow < 0)
        return;

    m_blinkTimer.stop();
    if (m_delegate) {
        m_delegate->blinkingRow = -1;
        m_delegate->alpha = 0;
        m_delegate->fadingIn = true;
    }
    ui->speedsTableWidget->viewport()->update();

    const int row = m_currentMeasurementRow;
    const QString speedLabel = ui->speedsTableWidget->item(row, TableColumn::Speed)->text();
    const int runNumber = qMin(m_measurementsDone + 1, m_measurementsTotal);
    const QString text = QString("Speed %1, run %2 of %3.\n%4")
                             .arg(speedLabel)
                             .arg(runNumber)
                             .arg(m_measurementsTotal)
                             .arg(message);

    MeasurementErrorDialog dialog(&m_serialController, text, m_sessionMeasurementsActive, this);
    dialog.exec();

    switch (dialog.action()) {
    case MeasurementErrorDialog::Action::Retry:
        if (!m_serialController.isConnected() || m_currentMeasurementRow != row) {
            finalizeMeasurement(true);
            m_sessionMeasurementsActive = false;
            updateParameterLocks();
            return;
        }
        if (m_delegate) {
            m_delegate->blinkingRow = row;
            m_delegate->alpha = 0;
            m_delegate->fadingIn = true;
        }
        m_blinkTimer.start();
        ui->speedsTableWidget->viewport()->update();
        // Let the device finish the light setup abort before the next request
        QTimer::singleShot(250, this, [this, row]() {
            if (m_currentMeasurementRow == row && m_serialController.isConnected())
                sendMeasurementRequest();
        });
        return;
    case MeasurementErrorDialog::Action::SkipSpeed: {
        const bool wasSessionActive = m_sessionMeasurementsActive;
        finalizeMeasurement(true);
        if (wasSessionActive) {
            int nextRow = findNextUnmeasuredRow(row + 1);
            if (nextRow >= 0) {
                QTimer::singleShot(250, this, [this, nextRow]() {
                    startMeasurement(nextRow);
                });
            } else {
                showSessionComplete();
            }
        }
        updateParameterLocks();
        return;
    }
    case MeasurementErrorDialog::Action::StopSession:
    default:
        finalizeMeasurement(true);
        m_sessionMeasurementsActive = false;
        updateParameterLocks();
        return;
    }
}

void MainWindow::showSessionComplete()
{
    m_sessionMeasurementsActive = false;

    const int expectedRuns = qMax(1, ui->runsPerSpeedComboBox->currentText().toInt());
    int incomplete = 0;
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i) {
        if (!isRowSelectedForMeasure(i))
            continue;
        const int runs = (i < m_rowsData.size()) ? m_rowsData[i].runs.size() : 0;
        if (runs > 0 && runs < expectedRuns)
            ++incomplete;
    }

    QString text = "All selected measurements in the session have been completed.";
    if (incomplete > 0)
        text += QString("\n%1 speed(s) remain partially measured and can be topped up later.").arg(incomplete);

    QMessageBox::information(this, "Session Complete", text);
}

void MainWindow::onStartMeasurementsClicked()
{
    if (!m_serialController.isConnected()) {
        QMessageBox::warning(this, "Error", "Device not connected.");
        return;
    }

    // Nothing to do if no speed is selected for the automatic run
    bool anyRowSelected = false;
    for (int i = 0; i < ui->speedsTableWidget->rowCount(); ++i) {
        if (isRowSelectedForMeasure(i)) {
            anyRowSelected = true;
            break;
        }
    }
    if (!anyRowSelected) {
        QMessageBox::information(this, "Nothing to Measure",
                                 "No speeds are selected for measurement.\nCheck the \"Measure\" boxes to include speeds in the run.");
        return;
    }

    // Check whether the table already holds measurements on some speeds
    bool hasExistingMeasurements = false;
    for (const RowData &rd : m_rowsData) {
        if (!rd.runs.isEmpty()) {
            hasExistingMeasurements = true;
            break;
        }
    }

    // Ask the user how to treat the already measured speeds
    bool keepExistingMeasurements = false;
    if (hasExistingMeasurements) {
        QMessageBox msgBox(this);
        msgBox.setIcon(QMessageBox::Question);
        msgBox.setWindowTitle("Existing Measurements");
        msgBox.setText("The table already contains measurements on some speeds.");
        msgBox.setInformativeText(
            "Clear & Start Over - delete all measurements and measure every selected speed.\n"
            "Keep & Skip Measured - keep the existing measurements, measure the selected speeds that have none and top up the partially measured ones.");
        QPushButton *clearButton = msgBox.addButton("Clear & Start Over", QMessageBox::DestructiveRole);
        QPushButton *keepButton = msgBox.addButton("Keep & Skip Measured", QMessageBox::AcceptRole);
        msgBox.addButton(QMessageBox::Cancel);
        msgBox.setDefaultButton(keepButton);
        msgBox.exec();

        if (msgBox.clickedButton() == keepButton) {
            keepExistingMeasurements = true;
        } else if (msgBox.clickedButton() != clearButton) {
            // Cancel pressed or the dialog was closed - leave everything untouched
            return;
        }
    }

    // If a measurement is already in progress, abort it; its collected runs
    // are kept and the speed can be topped up by the automatic run
    if (m_currentMeasurementRow >= 0) {
        m_serialController.abortOperation();
        finalizeMeasurement(true);
        m_sessionMeasurementsActive = false;
    }

    if (!keepExistingMeasurements) {
        // Clear all existing results before starting fresh
        const int rowCount = ui->speedsTableWidget->rowCount();
        for (int i = 0; i < rowCount; ++i)
            resetRowResults(i);
        m_rowMeasurements.clear();
        m_rowsData.clear();
        m_sessionMeasuredAt = QDateTime();
        updateDetailPanel(-1);
    }

    // Start from the first selected speed that still needs runs
    int startRow = findNextUnmeasuredRow(0);
    if (startRow < 0) {
        QMessageBox::information(this, "Nothing to Measure",
                                 "All selected speeds are already fully measured.");
        return;
    }

    m_sessionMeasurementsActive = true;
    updateParameterLocks();
    QTimer::singleShot(250, this, [this, startRow]() {
        startMeasurement(startRow);
    });
}

void MainWindow::onStopCurrentSpeedMeasurementClicked()
{
    if (m_currentMeasurementRow >= 0) {
        m_serialController.abortOperation();
        finalizeMeasurement(true);
    }
    m_sessionMeasurementsActive = false;
    updateParameterLocks();
}

void MainWindow::onClearAllResultsClicked()
{
    QMessageBox::StandardButton reply = QMessageBox::question(this, "Clear All Results",
                                  "Are you sure you want to clear all measurement results?",
                                  QMessageBox::Yes | QMessageBox::No);
    if (reply != QMessageBox::Yes) return;

    m_sessionMeasurementsActive = false;

    // Abort any ongoing measurement
    if (m_currentMeasurementRow >= 0) {
        m_serialController.abortOperation();
        finalizeMeasurement(true);
    }

    clearAllResultsData();
    updateParameterLocks();
}

bool MainWindow::hasSessionData() const
{
    if (m_currentMeasurementRow >= 0 || m_sessionMeasurementsActive)
        return true;
    for (const RowData &rd : m_rowsData) {
        if (!rd.runs.isEmpty())
            return true;
    }
    return false;
}

bool MainWindow::hasMeasurementResults() const
{
    for (const RowData &rd : m_rowsData) {
        if (!rd.runs.isEmpty())
            return true;
    }
    return false;
}

QCheckBox *MainWindow::rowMeasureCheckBox(int row) const
{
    QWidget *container = ui->speedsTableWidget->cellWidget(row, TableColumn::MeasureCheck);
    return container ? container->findChild<QCheckBox*>() : nullptr;
}

bool MainWindow::isRowSelectedForMeasure(int row) const
{
    QCheckBox *checkBox = rowMeasureCheckBox(row);
    return checkBox ? checkBox->isChecked() : true;
}

void MainWindow::updateRowMeasureAppearance(int row)
{
    if (!m_delegate || row < 0 || row >= m_delegate->measureDisabledRows.size())
        return;

    m_delegate->measureDisabledRows[row] = !isRowSelectedForMeasure(row);
    ui->speedsTableWidget->viewport()->update();
}

void MainWindow::resetRowResults(int row)
{
    if (row < 0 || row >= ui->speedsTableWidget->rowCount())
        return;

    for (int col = TableColumn::Sensor1Avg; col <= TableColumn::Average; ++col) {
        QTableWidgetItem *item = ui->speedsTableWidget->item(row, col);
        if (item) item->setText("-");
    }
    for (int col = TableColumn::Cv; col <= TableColumn::MinMax; ++col) {
        QTableWidgetItem *item = ui->speedsTableWidget->item(row, col);
        if (item) {
            item->setText("-");
            item->setToolTip(QString());
        }
    }
    QTableWidgetItem *deviationItem = ui->speedsTableWidget->item(row, TableColumn::Deviation);
    if (deviationItem) deviationItem->setText("-");
    QTableWidgetItem *progressItem = ui->speedsTableWidget->item(row, TableColumn::Progress);
    if (progressItem) progressItem->setText("-/-");
    QTableWidgetItem *statusItem = ui->speedsTableWidget->item(row, TableColumn::Status);
    if (statusItem) {
        statusItem->setText("-");
        statusItem->setData(Qt::ForegroundRole, QVariant());
        QFont font = statusItem->font();
        font.setBold(false);
        statusItem->setFont(font);
    }

    m_rowMeasurements.remove(row);
    if (row < m_rowsData.size())
        m_rowsData[row] = RowData();

    if (ui->speedsTableWidget->currentRow() == row)
        updateDetailPanel(row);
}

void MainWindow::updateRowConsistency(int row)
{
    if (row < 0 || row >= ui->speedsTableWidget->rowCount())
        return;

    QTableWidgetItem *cvItem = ui->speedsTableWidget->item(row, TableColumn::Cv);
    QTableWidgetItem *minMaxItem = ui->speedsTableWidget->item(row, TableColumn::MinMax);
    if (!cvItem || !minMaxItem)
        return;

    const RunConsistency stats = (row < m_rowsData.size())
        ? computeRunConsistency(m_rowsData[row].runs)
        : RunConsistency();

    if (stats.count >= 2) {
        cvItem->setText(QString("%1 EV\n%2 %")
                            .arg(stats.cvEv, 0, 'f', 2)
                            .arg(stats.cvPercent, 0, 'f', 2));
        cvItem->setToolTip(QString("CV (EV): SD of log2(run average / mean) = %1 EV\n"
                                   "CV: SD / mean = %2 %\nRuns: %3")
                               .arg(stats.cvEv, 0, 'f', 2)
                               .arg(stats.cvPercent, 0, 'f', 2)
                               .arg(stats.count));
    } else {
        cvItem->setText("-");
        cvItem->setToolTip("At least two completed runs are required.");
    }

    if (stats.count >= 1) {
        const QString minText = QString::number(stats.minEv, 'f', 2);
        const QString maxText = (stats.maxEv >= 0.0 ? "+" : "") + QString::number(stats.maxEv, 'f', 2);
        minMaxItem->setText(QString("%1…%2 EV\n%3 EV")
                                .arg(minText, maxText)
                                .arg(stats.spreadEv, 0, 'f', 2));
        minMaxItem->setToolTip(QString("Min and max run average deviation from the mean (EV)\n"
                                       "Spread (max/min): %1 EV\nRuns: %2")
                                   .arg(stats.spreadEv, 0, 'f', 2)
                                   .arg(stats.count));
    } else {
        minMaxItem->setText("-");
        minMaxItem->setToolTip(QString());
    }
}

void MainWindow::clearRowResults(int row)
{
    if (row < 0 || row >= ui->speedsTableWidget->rowCount())
        return;

    // Nothing to clear if the speed has no measurement data
    const bool hasRuns = (row < m_rowsData.size() && !m_rowsData[row].runs.isEmpty());
    if (!hasRuns && !m_rowMeasurements.contains(row))
        return;

    if (row == m_currentMeasurementRow) {
        QMessageBox::information(this, "Clear Results",
                                 "This speed is currently being measured. Stop the measurement first.");
        return;
    }

    QMessageBox::StandardButton reply = QMessageBox::question(this, "Clear Speed Results",
                                  "Are you sure you want to clear the measurement results of this speed?",
                                  QMessageBox::Yes | QMessageBox::No);
    if (reply != QMessageBox::Yes)
        return;

    resetRowResults(row);
    setSessionDirty(true);
    updateParameterLocks();
}

int MainWindow::findNextUnmeasuredRow(int fromRow) const
{
    const int expectedRuns = qMax(1, ui->runsPerSpeedComboBox->currentText().toInt());
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = qMax(0, fromRow); i < rowCount; ++i) {
        // Speeds unchecked in the "Measure" column are skipped by the automatic run
        if (!isRowSelectedForMeasure(i))
            continue;
        // Partially measured speeds are returned too - the run tops them up
        const int runs = (i < m_rowsData.size()) ? m_rowsData[i].runs.size() : 0;
        if (runs < expectedRuns)
            return i;
    }
    return -1;
}

void MainWindow::updateParameterLocks()
{
    const bool locked = hasSessionData();
    const QString lockTooltip = locked
        ? QString("Locked while a measurement session is active. Click \"New Session\" to end it and change parameters.")
        : QString();
    const QString lockSuffix = locked
        ? QString(" Locked while a measurement session is active - click \"New Session\" to change it.")
        : QString();

    ui->frameSizeComboBox->setEnabled(!locked);
    ui->shutterTypeComboBox->setEnabled(!locked);
    ui->speedSeriesComboBox->setEnabled(!locked);
    ui->runsPerSpeedComboBox->setEnabled(!locked);

    ui->frameSizeComboBox->setToolTip(
        QString("Frame size of the tested camera; affects the expected measured values.") + lockSuffix);
    ui->shutterTypeComboBox->setToolTip(
        QString("Shutter type determines the measurement mode and which report data is available.") + lockSuffix);
    ui->speedSeriesComboBox->setToolTip(
        QString("Set of shutter speeds to be measured.") + lockSuffix);
    ui->runsPerSpeedComboBox->setToolTip(
        QString("Number of measurements averaged per speed.") + lockSuffix);

    // WARN/FAIL conditions stay editable - they only affect PASS/WARN/FAIL evaluation
    if (m_statusRulesSummaryLabel)
        m_statusRulesSummaryLabel->setToolTip(
            "Affects PASS/WARN/FAIL evaluation only. Statuses are recalculated instantly.");
    if (m_statusRulesButton)
        m_statusRulesButton->setToolTip("Open the WARN/FAIL conditions settings");

    const bool measuring = m_currentMeasurementRow >= 0;
    ui->startMeasurementsButton->setEnabled(!measuring);
    ui->moveToPrevSpeedButton->setEnabled(measuring);
    ui->moveToNextSpeedButton->setEnabled(measuring);
    ui->stopCurrentSpeedMeasurementButton->setEnabled(measuring);
    ui->clearAllResultsButton->setEnabled(hasSessionData());

    // Delete button is available only for custom series and only outside of an active session
    const bool isCustomSeries = m_previousSpeedSeriesIndex >= 2
                                && m_previousSpeedSeriesIndex < ui->speedSeriesComboBox->count() - 1;
    ui->deleteSeriesButton->setEnabled(!locked && isCustomSeries);
    ui->deleteSeriesButton->setToolTip(locked ? lockTooltip : QString("Delete custom series"));

    if (m_sessionBanner)
        m_sessionBanner->setVisible(locked);
}

void MainWindow::applyStatusToRow(int row, const QString &status)
{
    if (row < 0 || row >= ui->speedsTableWidget->rowCount())
        return;

    if (row < m_rowsData.size())
        m_rowsData[row].status = status;

    QTableWidgetItem *statusItem = ui->speedsTableWidget->item(row, TableColumn::Status);
    if (!statusItem)
        return;

    statusItem->setText(status);

    QFont font = statusItem->font();
    font.setBold(status != "-");
    statusItem->setFont(font);

    if (status == "PASS" || status == "WARN" || status == "FAIL")
        statusItem->setForeground(QBrush(statusColorFor(status)));
    else
        statusItem->setData(Qt::ForegroundRole, QVariant());
}

void MainWindow::recalculateAllStatuses()
{
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < m_rowsData.size() && i < rowCount; ++i) {
        if (m_rowsData[i].runs.isEmpty())
            continue;
        applyStatusToRow(i, statusForRow(i));
    }
}

QString MainWindow::statusForRow(int row) const
{
    if (row < 0 || row >= m_rowsData.size() || m_statusRules.size() < StatusRules::kRangeCount)
        return QStringLiteral("-");

    const RowData &rowData = m_rowsData[row];
    if (rowData.runs.isEmpty())
        return QStringLiteral("-");

    // A partially measured speed has no verdict until all runs are collected
    const int expectedRuns = qMax(1, ui->runsPerSpeedComboBox->currentText().toInt());
    if (rowData.runs.size() < expectedRuns)
        return QStringLiteral("-");

    if (rowData.avg <= 0.0)
        return QStringLiteral("-");

    QTableWidgetItem *speedItem = ui->speedsTableWidget->item(row, 0);
    if (!speedItem)
        return QStringLiteral("-");

    const int rangeIndex = StatusRules::rangeIndexForSpeed(speedItem->text());
    if (rangeIndex < 0)
        return QStringLiteral("-");

    const StatusRule &rule = m_statusRules[rangeIndex];
    double metric = 0.0;
    bool available = false;

    switch (rule.condition) {
    case StatusCondition::Deviation:
        metric = std::abs(rowData.devEV);
        available = true;
        break;
    case StatusCondition::CvPercent:
    case StatusCondition::CvEv:
    case StatusCondition::SpreadEv: {
        const RunConsistency consistency = computeRunConsistency(rowData.runs);
        available = consistency.count >= 2;
        if (rule.condition == StatusCondition::CvPercent)
            metric = consistency.cvPercent;
        else if (rule.condition == StatusCondition::CvEv)
            metric = consistency.cvEv;
        else
            metric = consistency.spreadEv;
        break;
    }
    }

    if (!available)
        return QStringLiteral("-");
    return statusForMetric(metric, rule.warn, rule.fail);
}

void MainWindow::setupStatusRulesPanel()
{
    QGroupBox *group = new QGroupBox("WARN/FAIL conditions", this);
    group->setToolTip("Current PASS/WARN/FAIL conditions per speed range");

    QVBoxLayout *layout = new QVBoxLayout(group);
    layout->setContentsMargins(6, 6, 6, 6);

    m_statusRulesSummaryLabel = new QLabel(group);
    m_statusRulesSummaryLabel->setWordWrap(true);
    m_statusRulesSummaryLabel->setTextFormat(Qt::RichText);
    m_statusRulesSummaryLabel->setToolTip("Current PASS/WARN/FAIL conditions per speed range");
    layout->addWidget(m_statusRulesSummaryLabel);

    m_statusRulesButton = new QPushButton("WARN/FAIL settings", group);
    m_statusRulesButton->setMinimumHeight(28);
    m_statusRulesButton->setMaximumWidth(200);
    m_statusRulesButton->setStyleSheet("font-size: 11px;");
    m_statusRulesButton->setToolTip("Open the WARN/FAIL conditions settings");
    connect(m_statusRulesButton, &QPushButton::clicked, this, &MainWindow::onWarnFailSettingsTriggered);
    layout->addWidget(m_statusRulesButton, 0, Qt::AlignCenter);

    ui->verticalLayoutLeft->insertWidget(ui->verticalLayoutLeft->count() - 1, group);
    updateStatusRulesSummary();
}

void MainWindow::onWarnFailSettingsTriggered()
{
    WarnFailSettingsDialog dialog(m_statusRules, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_statusRules = dialog.rules();
    saveStatusRulesToSettings();
    updateStatusRulesSummary();
    recalculateAllStatuses();
    if (hasSessionData())
        setSessionDirty(true);
}

void MainWindow::updateStatusRulesSummary()
{
    if (m_statusRulesSummaryLabel)
        m_statusRulesSummaryLabel->setText(StatusRules::summaryTableHtml(m_statusRules));
}

QJsonArray MainWindow::statusRulesToJson() const
{
    return StatusRules::toJson(m_statusRules);
}

void MainWindow::saveStatusRulesToSettings()
{
    m_settings.setValue(QString::fromLatin1(kStatusRulesSettingsKey),
                        QString::fromUtf8(QJsonDocument(statusRulesToJson()).toJson(QJsonDocument::Compact)));
}

void MainWindow::loadStatusRulesFromSettings()
{
    const QString json = m_settings.value(QString::fromLatin1(kStatusRulesSettingsKey)).toString();
    if (!json.isEmpty()) {
        const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        m_statusRules = doc.isArray() ? StatusRules::fromJson(doc.array())
                                      : StatusRules::defaultRules();
    } else {
        m_statusRules = StatusRules::defaultRules();
    }
    updateStatusRulesSummary();
}

void MainWindow::applyStatusRulesFromJson(const QJsonArray &rules)
{
    m_statusRules = StatusRules::fromJson(rules);
    saveStatusRulesToSettings();
    updateStatusRulesSummary();
}

void MainWindow::applyLegacyThresholds(int warnIndex, int failIndex)
{
    m_statusRules = StatusRules::legacyRules(warnIndex, failIndex);
    saveStatusRulesToSettings();
    updateStatusRulesSummary();
}

void MainWindow::clearAllResultsData()
{
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i)
        resetRowResults(i);

    m_rowMeasurements.clear();
    m_rowsData.clear();
    m_sessionMeasuredAt = QDateTime();
    updateDetailPanel(-1);
}

void MainWindow::onNewSessionClicked()
{
    // Abort an ongoing measurement, if any
    if (m_currentMeasurementRow >= 0) {
        m_serialController.abortOperation();
        finalizeMeasurement(true);
    }
    m_sessionMeasurementsActive = false;

    // Protect unsaved session data before clearing it
    if (!maybeSaveSession())
        return;

    // A new session is not associated with any file or previous device context
    m_currentSessionFilePath.clear();
    m_sessionMeasuredAt = QDateTime();
    m_sessionDeviceName.clear();
    m_sessionDeviceSerial.clear();
    m_sessionFirmware.clear();
    m_sessionHardware.clear();
    captureSessionDeviceInfo();
    setSessionDirty(false);
    clearAllResultsData();

    // A new session starts with every speed selected for the automatic run
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i) {
        QCheckBox *checkBox = rowMeasureCheckBox(i);
        if (!checkBox)
            continue;
        QSignalBlocker blocker(checkBox);
        checkBox->setChecked(true);
    }
    for (int i = 0; i < rowCount; ++i)
        updateRowMeasureAppearance(i);

    updateParameterLocks();
}

void MainWindow::onMoveToPrevSpeedClicked()
{
    if (m_currentMeasurementRow < 0) return;

    int currentRow = m_currentMeasurementRow;

    // Abort current measurement; its collected runs are kept.
    m_serialController.abortOperation();
    finalizeMeasurement(true);

    int targetRow = qMax(0, currentRow - 1);
    QTimer::singleShot(250, this, [this, targetRow]() {
        startMeasurement(targetRow);
    });
}

void MainWindow::onMoveToNextSpeedClicked()
{
    if (m_currentMeasurementRow < 0) return;

    int currentRow = m_currentMeasurementRow;

    // Abort current measurement; its collected runs are kept.
    m_serialController.abortOperation();
    finalizeMeasurement(true);

    int targetRow = qMin(currentRow + 1, ui->speedsTableWidget->rowCount() - 1);
    QTimer::singleShot(250, this, [this, targetRow]() {
        startMeasurement(targetRow);
    });
}

void MainWindow::onSpeedsTableSelectionChanged()
{
    int row = ui->speedsTableWidget->currentRow();
    updateDetailPanel(row);
}

void MainWindow::updateDetailPanel(int row)
{
    QLayoutItem *item;
    while ((item = m_detailContentLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            delete item->widget();
        }
        delete item;
    }

    if (row < 0 || !m_rowMeasurements.contains(row) || m_rowMeasurements[row].isEmpty()) {
        m_detailTitleLabel->setText("Measurement Details");
        QLabel *noDataLabel = new QLabel("No measurement data for this speed.");
        noDataLabel->setAlignment(Qt::AlignCenter);
        noDataLabel->setStyleSheet("color: gray; font-style: italic; padding: 20px;");
        m_detailContentLayout->addWidget(noDataLabel);
        m_detailContentLayout->addStretch();
        return;
    }

    QString speedStr = ui->speedsTableWidget->item(row, 0) ? ui->speedsTableWidget->item(row, 0)->text() : "";
    m_detailTitleLabel->setText(QString("Measurement Details — %1").arg(speedStr));

    const QVector<MeasurementRun> &runs = m_rowMeasurements[row];

    auto valuesFor = [&runs](const ParamDef &def) {
        QVector<double> values;
        for (const MeasurementRun &run : runs) {
            const double val = paramValue(run, def);
            if (val >= 0)
                values.append(val);
        }
        return values;
    };

    // Related parameters share one block and one chart with a legend.
    // Average speed and Slit Width Average have no pair and keep their own block.
    struct DetailBlock {
        QVector<int> params;
        QString title;
    };
    const QVector<DetailBlock> blocks = {
        {{0, 1}, "Sensor 1 / Sensor 2 Time"},
        {{9, 10}, "Sensor 1 / Sensor 2 Speed"},
        {{11}, QString::fromUtf8(paramDefs[11].name)},
        {{2, 4}, "Curtain 1 / Curtain 2 Travel Time"},
        {{3, 5}, "Curtain 1 / Curtain 2 Speed"},
        {{6, 7}, "Slit Width Sensor 1 / Sensor 2"},
        {{8}, QString::fromUtf8(paramDefs[8].name)},
    };

    // First line of a pair is blue, the second one is green.
    static const QColor kSeriesColors[] = { QColor("#1565c0"), QColor("#2e7d32") };

    // Curtain and slit data does not exist for leaf shutters - never show it
    const bool isFocalPlane = ui->shutterTypeComboBox->currentText() != "Leaf Shutter";

    for (const DetailBlock &block : blocks) {
        if (!isFocalPlane && paramIsFocalPlaneOnly(paramDefs[block.params.first()]))
            continue;

        QVector<QVector<double>> blockValues;
        bool hasAny = false;
        for (int p : block.params) {
            blockValues.append(valuesFor(paramDefs[p]));
            hasAny = hasAny || !blockValues.last().isEmpty();
        }
        if (!hasAny)
            continue;

        QGroupBox *groupBox = new QGroupBox(block.title, this);
        QVBoxLayout *groupLayout = new QVBoxLayout(groupBox);
        groupLayout->setContentsMargins(6, 8, 6, 6);
        groupLayout->setSpacing(4);

        QFont statsFont;
        statsFont.setPointSize(8);

        for (int i = 0; i < block.params.size(); ++i) {
            const ParamDef &def = paramDefs[block.params[i]];
            const QVector<double> &values = blockValues[i];
            if (values.isEmpty())
                continue;

            double minVal = *std::min_element(values.constBegin(), values.constEnd());
            double maxVal = *std::max_element(values.constBegin(), values.constEnd());
            double sumVal = 0;
            for (double v : values) sumVal += v;
            double avgVal = sumVal / values.size();

            // Sensor exposure times are shown with 3 decimals; other parameters 2.
            const int valueDecimals = paramDecimals(def);

            QHBoxLayout *statsLayout = new QHBoxLayout();
            statsLayout->setSpacing(12);

            if (block.params.size() > 1) {
                QLabel *nameLabel = new QLabel(QString::fromUtf8(def.name) + ":");
                QFont nameFont = statsFont;
                nameFont.setBold(true);
                nameLabel->setFont(nameFont);
                // Wrapping keeps the labels from setting a hard minimum width
                // for the whole right panel when it is resized narrower.
                nameLabel->setWordWrap(true);
                statsLayout->addWidget(nameLabel);
            }

            if (values.size() == 1) {
                // Only one measurement - show just the value
                QLabel *valueLabel = new QLabel(QString("%1 %2").arg(values[0], 0, 'f', valueDecimals).arg(def.unit));
                valueLabel->setFont(statsFont);
                valueLabel->setWordWrap(true);
                statsLayout->addWidget(valueLabel);
            } else {
                // Multiple measurements - show min/max/avg
                QLabel *minLabel = new QLabel(QString("Min: %1 %2").arg(minVal, 0, 'f', valueDecimals).arg(def.unit));
                QLabel *maxLabel = new QLabel(QString("Max: %1 %2").arg(maxVal, 0, 'f', valueDecimals).arg(def.unit));
                QLabel *avgLabel = new QLabel(QString("Avg: %1 %2").arg(avgVal, 0, 'f', valueDecimals).arg(def.unit));

                minLabel->setFont(statsFont);
                maxLabel->setFont(statsFont);
                avgLabel->setFont(statsFont);

                minLabel->setWordWrap(true);
                maxLabel->setWordWrap(true);
                avgLabel->setWordWrap(true);

                statsLayout->addWidget(minLabel);
                statsLayout->addWidget(maxLabel);
                statsLayout->addWidget(avgLabel);
            }

            statsLayout->addStretch();
            groupLayout->addLayout(statsLayout);
        }

        int maxCount = 0;
        for (const QVector<double> &values : blockValues)
            maxCount = qMax(maxCount, values.size());

        if (maxCount > 2) {
            double chartMin = std::numeric_limits<double>::max();
            double chartMax = std::numeric_limits<double>::lowest();
            for (const QVector<double> &values : blockValues) {
                for (double value : values) {
                    chartMin = qMin(chartMin, value);
                    chartMax = qMax(chartMax, value);
                }
            }

            QChart *chart = new QChart();
            chart->legend()->hide();
            chart->setMargins(QMargins(3, 3, 3, 3));
            // No minimum width so the chart can shrink with the panel.
            chart->setMinimumSize(0, 150);

            QValueAxis *axisX = new QValueAxis();
            axisX->setTitleText("Run #");
            // Keep the axis bounds on whole numbers so the ticks line up exactly
            // with the data points (1, 2, 3, ...). Half-integer bounds such as
            // 0.5..N+0.5 would place the ticks halfway between the points.
            axisX->setRange(0, maxCount + 1);
            axisX->setTickCount(maxCount + 2);
            axisX->setLabelFormat("%.0f");
            chart->addAxis(axisX, Qt::AlignBottom);

            QValueAxis *axisY = new QValueAxis();
            axisY->setTitleText(QString::fromUtf8(paramDefs[block.params.first()].unit));
            double yRange = chartMax - chartMin;
            double yPadding = yRange * 0.25;
            if (yPadding < 0.01) yPadding = chartMax * 0.25;
            if (yPadding < 0.01) yPadding = 1.0;
            axisY->setRange(chartMin - yPadding, chartMax + yPadding);
            const int axisDecimals = paramDecimals(paramDefs[block.params.first()]);
            axisY->setLabelFormat(axisDecimals == 3 ? "%.3f" : "%.2f");
            chart->addAxis(axisY, Qt::AlignLeft);

            int seriesIndex = 0;
            for (int i = 0; i < block.params.size(); ++i) {
                const QVector<double> &values = blockValues[i];
                if (values.isEmpty())
                    continue;

                const ParamDef &def = paramDefs[block.params[i]];
                const int valueDecimals = paramDecimals(def);
                const double roundingScale = (valueDecimals == 3) ? 1000.0 : 100.0;

                QLineSeries *series = new QLineSeries();
                series->setName(QString::fromUtf8(def.name));
                const QColor seriesColor = kSeriesColors[seriesIndex % 2];
                QPen seriesPen(seriesColor);
                seriesPen.setWidthF(1.6);
                series->setPen(seriesPen);
                for (int k = 0; k < values.size(); ++k) {
                    // Display rounding: time values keep 3 decimals, other parameters 2.
                    series->append(k + 1, std::round(values[k] * roundingScale) / roundingScale);
                }
                series->setPointsVisible(true);
                series->setPointLabelsVisible(true);
                series->setPointLabelsFormat("@yPoint");
                series->setPointLabelsClipping(false);

                chart->addSeries(series);
                series->attachAxis(axisX);
                series->attachAxis(axisY);
                ++seriesIndex;
            }

            QChartView *chartView = new LegendHoverChartView(chart);
            chartView->setRenderHint(QPainter::Antialiasing);
            chartView->setMinimumHeight(180);
            chartView->setMaximumHeight(250);

            if (block.params.size() > 1) {
                // The legend doubles as a show/hide control for each line.
                chart->legend()->show();
                const QList<QLegendMarker*> markers = chart->legend()->markers();
                for (QLegendMarker *marker : markers) {
                    const QColor seriesColor = static_cast<QXYSeries*>(marker->series())->pen().color();
                    connect(marker, &QLegendMarker::clicked, chartView, [marker, seriesColor, chartView]() {
                        QAbstractSeries *series = marker->series();
                        series->setVisible(!series->isVisible());
                        // Hiding a series also hides its legend marker; keep the
                        // entry visible so the series can be shown again, and
                        // dim it while the series is hidden.
                        marker->setVisible(true);
                        const qreal alpha = series->isVisible() ? 1.0 : 0.4;
                        QColor labelColor = seriesColor;
                        labelColor.setAlphaF(alpha);
                        marker->setLabelBrush(QBrush(labelColor));
                        QColor iconColor = seriesColor;
                        iconColor.setAlphaF(alpha);
                        marker->setBrush(QBrush(iconColor));
                        // Point labels are not part of the series bounding rect,
                        // so hiding a series leaves stale label fragments behind;
                        // repaint the whole viewport to clear them.
                        chartView->viewport()->update();
                    });
                }
            }

            groupLayout->addWidget(chartView);
        }

        m_detailContentLayout->addWidget(groupBox);
    }

    m_detailContentLayout->addStretch();
}

QString MainWindow::buildChartsSectionHtml(const QJsonObject &reportStyle, const ReportChartOptions &chartOptions)
{
    if (!chartOptions.anySelected())
        return QString();

    const ChartStyle chartStyle = ReportChartStyle::fromProfile(reportStyle);

    const int perRow = qBound(1, chartOptions.chartsPerRow, 4);

    // Usable content width of the A4 page in points: 210 mm - 2 * 10 mm margins
    // at 72 DPI (~538.58 pt). The QTextDocument <img width> attribute is a raw
    // document length (points), so the sizes must be computed in points too —
    // otherwise a 2-per-row grid overflows the page.
    const qreal pageContentWidthPt = (210.0 - 20.0) * 72.0 / 25.4;
    // The grid lives inside a bordered/padded panel (.section-panel: 1px border +
    // 10px padding) and every cell adds 4px padding on both sides. Subtract all of
    // that (plus a small safety gap) so the panel's right border never gets pushed
    // off the page and stays visible in the exported/printed document.
    const qreal panelInsetsPt = 2.0 * (1.0 + 10.0);
    const qreal cellInsetsPt = 2.0 * 4.0;
    const qreal safetyGapPt = 2.0;
    const qreal colWidthPt = (pageContentWidthPt - panelInsetsPt) / perRow;
    const int imgWidthPt = qMax(60, int(colWidthPt - cellInsetsPt - safetyGapPt));
    const int imgHeightPt = qMax(40, int(imgWidthPt * 0.6));
    // Render at 3x so the embedded PNG stays crisp when scaled down to the page.
    const QSize renderSize(imgWidthPt * 3, imgHeightPt * 3);

    const int rowCount = ui->speedsTableWidget->rowCount();

    // Flatten the selection in a stable order (row ascending, then parameter ascending).
    QVector<QPair<int, int>> items; // (table row, paramDefs index)
    for (auto it = chartOptions.selection.constBegin(); it != chartOptions.selection.constEnd(); ++it) {
        QList<int> params = it.value().values();
        std::sort(params.begin(), params.end(), [](int a, int b) {
            return chartParamOrderIndex(a) < chartParamOrderIndex(b);
        });
        for (int p : params)
            items.append(qMakePair(it.key(), p));
    }

    QString content;
    int col = 0;
    bool rowOpen = false;
    int rendered = 0;

    // Collect the per-run values of every selected chart with enough data first:
    // paired charts need their partner's values to share one Y scale.
    // Curtain/slit charts are never rendered for leaf shutters, even if an old
    // saved chart selection still lists them.
    const bool isFocalPlane = ui->shutterTypeComboBox->currentText() != "Leaf Shutter";
    QMap<QPair<int, int>, QVector<double>> chartValues; // (table row, paramDef) -> values
    for (const QPair<int, int> &item : items) {
        const int row = item.first;
        const int p = item.second;
        if (row < 0 || row >= rowCount || p < 0 || p >= paramCount)
            continue;
        if (!isFocalPlane && paramIsFocalPlaneOnly(paramDefs[p]))
            continue;
        if (!m_rowMeasurements.contains(row))
            continue;

        QVector<double> values;
        for (const MeasurementRun &run : m_rowMeasurements[row]) {
            const double v = paramValue(run, paramDefs[p]);
            if (v >= 0.0)
                values.append(v);
        }
        if (values.size() <= 2)
            continue;
        chartValues.insert(item, values);
    }

    auto vectorMin = [](const QVector<double> &values) {
        return *std::min_element(values.constBegin(), values.constEnd());
    };
    auto vectorMax = [](const QVector<double> &values) {
        return *std::max_element(values.constBegin(), values.constEnd());
    };

    for (const QPair<int, int> &item : items) {
        if (!chartValues.contains(item))
            continue;
        const int row = item.first;
        const int p = item.second;
        const QVector<double> &values = chartValues.value(item);
        const ParamDef &def = paramDefs[p];

        // Paired charts share one Y scale (min of the mins, max of the maxes)
        // whenever both charts of the pair are rendered for this speed.
        double forcedYMin = qQNaN();
        double forcedYMax = qQNaN();
        const int partner = pairedParamIndex(p);
        if (partner >= 0) {
            const QPair<int, int> partnerKey(row, partner);
            if (chartValues.contains(partnerKey)) {
                const QVector<double> &partnerValues = chartValues.value(partnerKey);
                forcedYMin = qMin(vectorMin(values), vectorMin(partnerValues));
                forcedYMax = qMax(vectorMax(values), vectorMax(partnerValues));
            }
        }

        const QString speedText = ui->speedsTableWidget->item(row, 0)
                ? ui->speedsTableWidget->item(row, 0)->text()
                : QString::number(row);
        // Title is drawn inside the chart image (see buildParamChart) so it stays
        // on the same page as the chart itself.
        const QString title = QString("%1 \u00B7 %2 (%3)")
                .arg(speedText,
                     QString::fromUtf8(def.name),
                     QString::fromUtf8(def.unit));

        QChart *chart = createParamChart(values, def, chartStyle, title, forcedYMin, forcedYMax);
        if (!chart)
            continue;
        // chartToBase64Png takes ownership of the chart and deletes it.
        const QString base64 = chartToBase64Png(chart, renderSize);
        if (base64.isEmpty())
            continue;

        if (!rowOpen) {
            content += "<tr>";
            rowOpen = true;
        }

        content += QString("<td width=\"%1%\" align=\"center\" valign=\"top\" style=\"padding:4px;\">")
                .arg(100 / perRow);
        content += QString("<img width=\"%1\" height=\"%2\" src=\"data:image/png;base64,%3\">")
                .arg(imgWidthPt).arg(imgHeightPt).arg(base64);
        content += "</td>";

        ++col;
        ++rendered;
        if (col == perRow) {
            content += "</tr>";
            col = 0;
            rowOpen = false;
        }
    }

    if (rendered == 0)
        return QString();

    // Close a partially filled last row.
    if (rowOpen) {
        for (; col < perRow; ++col)
            content += "<td></td>";
        content += "</tr>";
    }

    return "<table width=\"100%\" cellpadding=\"0\" cellspacing=\"0\" border=\"0\" "
           "style=\"margin-top:6px;\">" + content + "</table>";
}

QString MainWindow::generateReportHtml(const QJsonObject &reportStyle, bool printCurtainTable, bool curtainTableOnSecondPage, bool renderUntestedSpeedRows, const ReportChartOptions &chartOptions)
{
    m_reportGeneratedAt = QDateTime::currentDateTime();

    // Leaf shutters have no curtain travel/speed or slit width data - the
    // curtain table must never be rendered for them
    if (ui->shutterTypeComboBox->currentText() == "Leaf Shutter") {
        printCurtainTable = false;
        curtainTableOnSecondPage = false;
    }

    #ifdef Q_OS_MAC
    // On Mac, go up one level from MacOS/ and enter Resources/
    QDir dir(QCoreApplication::applicationDirPath());
    dir.cdUp();
    dir.cd("Resources");
    QString templatePath = dir.absolutePath() + "/assets/st2_fp_report_template.html";
    #else
    // On Windows/Linux everything remains the same
    QString templatePath = QCoreApplication::applicationDirPath() + "/assets/st2_fp_report_template.html";
    #endif

    QFile file(templatePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Report Error", QString("Cannot open template file:\n%1").arg(templatePath));
        return QString();
    }

    QString html = QString::fromUtf8(file.readAll());
    file.close();

    // Extract row templates
    static const QRegularExpression speedRowRe(
        QStringLiteral("<!--FOCAL_PLANE_SPEED_ROW_TEMPLATE_START(.*?)FOCAL_PLANE_SPEED_ROW_TEMPLATE_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    static const QRegularExpression curtainRowRe(
        QStringLiteral("<!--FOCAL_PLANE_CURTAIN_ROW_TEMPLATE_START(.*?)FOCAL_PLANE_CURTAIN_ROW_TEMPLATE_END-->"),
        QRegularExpression::DotMatchesEverythingOption);

    QRegularExpressionMatch speedMatch = speedRowRe.match(html);
    QRegularExpressionMatch curtainMatch = curtainRowRe.match(html);

    QString speedRowTemplate = speedMatch.hasMatch() ? speedMatch.captured(1).trimmed() : QString();
    QString curtainRowTemplate = curtainMatch.hasMatch() ? curtainMatch.captured(1).trimmed() : QString();

    // Build speed rows
    QString speedRowsHtml;
    int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i) {
        // Skip untested rows if the option is not enabled
        if (!renderUntestedSpeedRows) {
            bool hasData = (i < m_rowsData.size() && !m_rowsData[i].runs.isEmpty());
            if (!hasData) continue;
        }

        QString rowHtml = speedRowTemplate;
        QString speedText = ui->speedsTableWidget->item(i, 0)->text();
        QString s1Text = ui->speedsTableWidget->item(i, 1)->text();
        QString s2Text = ui->speedsTableWidget->item(i, 2)->text();
        QString avgText = ui->speedsTableWidget->item(i, 3)->text();
        QString devEvText = ui->speedsTableWidget->item(i, TableColumn::Deviation)->text();
        QString statusText = ui->speedsTableWidget->item(i, TableColumn::Status)->text();

        // Clean newlines from avg text for html
        s1Text.replace("\n", "<br>");
        s2Text.replace("\n", "<br>");
        avgText.replace("\n", "<br>");

        rowHtml.replace("{{SPEED}}", speedText);
        rowHtml.replace("{{MEASURED_SPEED_S1}}", s1Text);
        rowHtml.replace("{{MEASURED_SPEED_S2}}", s2Text);
        rowHtml.replace("{{AVERAGE_SPEED}}", avgText);
        rowHtml.replace("{{DEVIATION_EV}}", devEvText);
        rowHtml.replace("{{SPEED_STATUS_VALUE}}", statusText);

        // Run consistency: CV (EV/%) and Min-Max/Spread (EV), same as the UI
        const RunConsistency consistency = (i < m_rowsData.size())
            ? computeRunConsistency(m_rowsData[i].runs)
            : RunConsistency();
        const QString cvText = (consistency.count >= 2)
            ? QString("%1 / %2").arg(consistency.cvEv, 0, 'f', 2)
                                .arg(consistency.cvPercent, 0, 'f', 2)
            : QString("-");
        const QString minText = QString::number(consistency.minEv, 'f', 2);
        const QString maxText = (consistency.maxEv >= 0.0 ? "+" : "") + QString::number(consistency.maxEv, 'f', 2);
        const QString minMaxText = (consistency.count >= 1)
            ? QString("%1…%2<br>%3").arg(minText, maxText)
                                          .arg(consistency.spreadEv, 0, 'f', 2)
            : QString("-");
        rowHtml.replace("{{CV}}", cvText);
        rowHtml.replace("{{MIN_MAX}}", minMaxText);

        // Pill colors based on status
        if (statusText == "PASS") {
            rowHtml.replace("{{PILL_BG}}", "#e8f5e9");
            rowHtml.replace("{{PILL_COLOR}}", "#2e7d32");
            rowHtml.replace("{{PILL_BORDER}}", "#2e7d32");
        } else if (statusText == "WARN") {
            rowHtml.replace("{{PILL_BG}}", "#fff8e1");
            rowHtml.replace("{{PILL_COLOR}}", "#ef6c00");
            rowHtml.replace("{{PILL_BORDER}}", "#ef6c00");
        } else if (statusText == "FAIL") {
            rowHtml.replace("{{PILL_BG}}", "#ffebee");
            rowHtml.replace("{{PILL_COLOR}}", "#c62828");
            rowHtml.replace("{{PILL_BORDER}}", "#c62828");
        } else {
            rowHtml.replace("{{PILL_BG}}", "#f5f5f5");
            rowHtml.replace("{{PILL_COLOR}}", "#777770");
            rowHtml.replace("{{PILL_BORDER}}", "#bbb");
        }

        speedRowsHtml += rowHtml + "\n";
    }

    // Build curtain rows
    QString curtainRowsHtml;
    for (int i = 0; i < rowCount; ++i) {
        // Skip untested rows if the option is not enabled
        if (!renderUntestedSpeedRows) {
            bool hasData = (i < m_rowsData.size() && !m_rowsData[i].runs.isEmpty());
            if (!hasData) continue;
        }

        QString rowHtml = curtainRowTemplate;
        QString speedText = ui->speedsTableWidget->item(i, 0)->text();

        double fcSpeed = 0.0, scSpeed = 0.0, fcTime = 0.0, scTime = 0.0;
        double slitS1 = 0.0, slitS2 = 0.0;
        if (i < m_rowsData.size() && !m_rowsData[i].runs.isEmpty()) {
            // Average curtain data across runs
            double sumFcSpeed = 0.0, sumScSpeed = 0.0, sumFcTime = 0.0, sumScTime = 0.0;
            double sumSlitS1 = 0.0, sumSlitS2 = 0.0;
            int validRuns = 0;
            for (const auto &run : m_rowsData[i].runs) {
                sumFcSpeed += run.curtain1spanAspeed;
                sumScSpeed += run.curtain2spanAspeed;
                sumFcTime += run.curtain1spanAtime;
                sumScTime += run.curtain2spanAtime;
                sumSlitS1 += run.slitWidthSensor0;
                sumSlitS2 += run.slitWidthSensor1;
                validRuns++;
            }
            if (validRuns > 0) {
                fcSpeed = sumFcSpeed / validRuns;
                scSpeed = sumScSpeed / validRuns;
                fcTime = sumFcTime / validRuns;
                scTime = sumScTime / validRuns;
                slitS1 = sumSlitS1 / validRuns;
                slitS2 = sumSlitS2 / validRuns;
            }
        }

        auto fmt = [](double v, int decimals) -> QString {
            if (v <= 0.0) return QString("&mdash;");
            return QString::number(v, 'f', decimals);
        };

        rowHtml.replace("{{SPEED}}", speedText);
        rowHtml.replace("{{FC_SPEED}}", fmt(fcSpeed, 2));
        rowHtml.replace("{{SC_SPEED}}", fmt(scSpeed, 2));
        rowHtml.replace("{{FC_TIME}}", fmt(fcTime, 2));
        rowHtml.replace("{{SC_TIME}}", fmt(scTime, 2));
        rowHtml.replace("{{SLIT_WIDTH_AT_S1}}", fmt(slitS1, 2));
        rowHtml.replace("{{SLIT_WIDTH_AT_S2}}", fmt(slitS2, 2));

        curtainRowsHtml += rowHtml + "\n";
    }

    // Replace row templates with generated rows
    html.replace(speedRowRe, speedRowsHtml);
    html.replace(curtainRowRe, curtainRowsHtml);

    // Process curtain table visibility and page divider markers
    // NEXT_PAGE_DIVIDER is a single HTML comment: <!--NEXT_PAGE_DIVIDER_START\n<div .../>\nNEXT_PAGE_DIVIDER_END-->
    static const QRegularExpression nextPageDividerRe(
        QStringLiteral("<!--NEXT_PAGE_DIVIDER_START(.*?)NEXT_PAGE_DIVIDER_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    // CURTAINS_DATA_TABLE is bounded by two separate HTML comments
    static const QRegularExpression curtainTableRe(
        QStringLiteral("<!--CURTAINS_DATA_TABLE_START-->(.*?)<!--CURTAINS_DATA_TABLE_END-->"),
        QRegularExpression::DotMatchesEverythingOption);

    if (!printCurtainTable) {
        // Remove curtain table block entirely
        html.remove(curtainTableRe);
        // Remove page divider entirely
        html.remove(nextPageDividerRe);
    } else {
        // Keep curtain table — strip markers, leaving inner content
        QRegularExpressionMatch curtainTableMatch = curtainTableRe.match(html);
        if (curtainTableMatch.hasMatch()) {
            html.replace(curtainTableRe, curtainTableMatch.captured(1).trimmed());
        }
        // Handle page divider
        QRegularExpressionMatch dividerMatch = nextPageDividerRe.match(html);
        if (curtainTableOnSecondPage) {
            // Replace marker block with the inner divider content (the <div> page-break element)
            if (dividerMatch.hasMatch()) {
                html.replace(nextPageDividerRe, dividerMatch.captured(1).trimmed());
            }
        } else {
            // Remove page divider entirely (curtain table stays on same page)
            html.remove(nextPageDividerRe);
        }
    }

    // Charts section (only when the user selected at least one chart)
    static const QRegularExpression chartsSectionRe(
        QStringLiteral("<!--CHARTS_SECTION_START-->(.*?)<!--CHARTS_SECTION_END-->"),
        QRegularExpression::DotMatchesEverythingOption);

    QRegularExpressionMatch chartsMatch = chartsSectionRe.match(html);
    if (chartsMatch.hasMatch()) {
        QString chartsContent = buildChartsSectionHtml(reportStyle, chartOptions);
        if (chartsContent.isEmpty()) {
            // No charts selected (or none could be built) - drop the whole section
            html.remove(chartsSectionRe);
        } else {
            QString section = chartsMatch.captured(1);
            section.replace("{{CHARTS_CONTENT}}", chartsContent);
            html.replace(chartsSectionRe, section.trimmed());
        }
    }

    // Overall stats
    int tested = 0, passed = 0, warned = 0, failed = 0;
    QString overallStatus = "PASS";
    for (int i = 0; i < rowCount; ++i) {
        QString st = (i < m_rowsData.size()) ? m_rowsData[i].status : QString("-");
        if (st == "PASS" || st == "WARN" || st == "FAIL") {
            tested++;
            if (st == "PASS") passed++;
            else if (st == "WARN") warned++;
            else failed++;
        }
    }
    if (failed > 0) overallStatus = "FAIL";
    else if (warned > 0) overallStatus = "WARN";
    else if (tested == 0) overallStatus = "N/A";

    QString statusColor, statusBg, statusBorder;
    if (overallStatus == "PASS") {
        statusColor = "#2e7d32"; statusBg = "#e8f5e9"; statusBorder = "#2e7d32";
    } else if (overallStatus == "WARN") {
        statusColor = "#ef6c00"; statusBg = "#fff8e1"; statusBorder = "#ef6c00";
    } else if (overallStatus == "FAIL") {
        statusColor = "#c62828"; statusBg = "#ffebee"; statusBorder = "#c62828";
    } else {
        statusColor = "#777770"; statusBg = "#f5f5f5"; statusBorder = "#bbb";
    }

    html.replace("{{STATUS}}", overallStatus);
    html.replace("{{STATUS_COLOR}}", statusColor);
    html.replace("{{STATUS_BG_COLOR}}", statusBg);
    html.replace("{{STATUS_BORDER_COLOR}}", statusBorder);
    html.replace("{{SPEEDS_TESTED}}", QString::number(tested));
    html.replace("{{PASSED_COUNT}}", QString::number(passed));
    html.replace("{{WARNED_COUNT}}", QString::number(warned));
    html.replace("{{FAILED_COUNT}}", QString::number(failed));

    // Global placeholders
    html.replace("{{DATE}}", AppDateTime::formatDateTime(m_reportGeneratedAt));
    const QString measurementDate = reportMeasurementDate();
    html.replace("{{MEASUREMENT_DATE}}", measurementDate.isEmpty() ? QString("N/A") : measurementDate);
    html.replace("{{DEVICE_SERIAL}}", reportDeviceSerial().isEmpty() ? QString("N/A") : reportDeviceSerial().toHtmlEscaped());
    html.replace("{{HARDWARE}}", reportHardwareVersion().isEmpty() ? QString("N/A") : reportHardwareVersion().toHtmlEscaped());
    const QString firmwareVersion = reportFirmwareVersion();
    html.replace("{{FIRMWARE}}", firmwareVersion.isEmpty() ? QString("ST-2 FW N/A") : QString("ST-2 FW %1").arg(firmwareVersion.toHtmlEscaped()));
    html.replace("{{APP_VERSION}}", QString(APP_VERSION));
    html.replace("{{CAMERA_MODEL}}", ui->cameraModelField->text().toHtmlEscaped());
    html.replace("{{SERIAL_NUMBER}}", ui->serialNumberField->text().toHtmlEscaped());
    html.replace("{{SHUTTER_TYPE}}", ui->shutterTypeComboBox->currentText().toHtmlEscaped());
    html.replace("{{FRAME_FORMAT}}", ui->frameSizeComboBox->currentText().toHtmlEscaped());
    html.replace("{{SPEED_SERIES}}", ui->speedSeriesComboBox->currentText().toHtmlEscaped());
    html.replace("{{MEASUREMENT_RUNS}}", ui->runsPerSpeedComboBox->currentText());

    html.replace("{{TOLERANCE}}", StatusRules::summaryHtml(m_statusRules));
    html.replace("{{NOTES}}", ui->notesTextEdit->toPlainText().toHtmlEscaped().replace("\n", "<br>"));

    // Remove footer section from main HTML (it will be rendered separately on last page)
    static const QRegularExpression footerRe(
        QStringLiteral("<!--FOOTER_START-->.*?<!--FOOTER_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    html.remove(footerRe);

    // Apply report style if provided
    if (!reportStyle.isEmpty()) {
        applyReportStyleToHtml(html, reportStyle);
    }

    return html;
}

QString MainWindow::generateFooterHtml(const QJsonObject &reportStyle)
{
    // Read the same template to extract footer section
    #ifdef Q_OS_MAC
    QDir dir(QCoreApplication::applicationDirPath());
    dir.cdUp();
    dir.cd("Resources");
    QString templatePath = dir.absolutePath() + "/assets/st2_fp_report_template.html";
    #else
    QString templatePath = QCoreApplication::applicationDirPath() + "/assets/st2_fp_report_template.html";
    #endif

    QFile file(templatePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }
    QString templateHtml = QString::fromUtf8(file.readAll());
    file.close();

    // Extract footer content between markers
    static const QRegularExpression footerRe(
        QStringLiteral("<!--FOOTER_START-->(.*?)<!--FOOTER_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatch footerMatch = footerRe.match(templateHtml);
    if (!footerMatch.hasMatch()) {
        return QString();
    }
    QString footerContent = footerMatch.captured(1).trimmed();

    // Extract CSS styles from the template <style> block
    static const QRegularExpression styleRe(
        QStringLiteral("<style>(.*?)</style>"),
        QRegularExpression::DotMatchesEverythingOption);
    QRegularExpressionMatch styleMatch = styleRe.match(templateHtml);
    QString cssContent = styleMatch.hasMatch() ? styleMatch.captured(1) : QString();

    // Build a self-contained HTML document for the footer
    QString footerHtml = QStringLiteral(
        "<!DOCTYPE html>\n"
        "<html>\n<head>\n<meta charset=\"UTF-8\">\n"
        "<style>\n%1\n</style>\n"
        "</head>\n<body>\n%2\n</body>\n</html>"
    ).arg(cssContent, footerContent);

    // Replace placeholders
    const QDateTime generatedAt = m_reportGeneratedAt.isValid()
        ? m_reportGeneratedAt
        : QDateTime::currentDateTime();
    footerHtml.replace("{{DATE}}", AppDateTime::formatDateTime(generatedAt));
    const QString firmwareVersion = reportFirmwareVersion();
    footerHtml.replace("{{FIRMWARE}}", firmwareVersion.isEmpty() ? QString("ST-2 FW N/A") : QString("ST-2 FW %1").arg(firmwareVersion.toHtmlEscaped()));
    footerHtml.replace("{{APP_VERSION}}", QString(APP_VERSION));

    // Apply report style if provided
    if (!reportStyle.isEmpty()) {
        applyReportStyleToHtml(footerHtml, reportStyle);
    }

    return footerHtml;
}

namespace {

// Formats a scaled font size (in points) as a CSS length.
// The final size is basePt multiplied by the global scale and the region scale (both in %).
QString scaledFontPt(double basePt, int globalScalePct, int regionScalePct)
{
    double value = basePt * (globalScalePct / 100.0) * (regionScalePct / 100.0);
    if (value < 0.1)
        value = 0.1;

    QString text = QString::number(value, 'f', 2);
    while (text.endsWith('0'))
        text.chop(1);
    if (text.endsWith('.'))
        text.chop(1);
    return text + "pt";
}

// Reads a font scale percentage from the report style, defaulting to 100% when absent or invalid.
int scalePercent(const QJsonObject &style, const QString &key)
{
    if (!style.contains(key))
        return 100;
    const int value = style.value(key).toInt(100);
    return value > 0 ? value : 100;
}

} // namespace

void MainWindow::applyReportStyleToHtml(QString &html, const QJsonObject &style)
{
    QJsonObject colors = style["colors"].toObject();

    // Colors
    html.replace("{{PRIMARY_FONT_COLOR}}", colors["PRIMARY_FONT_COLOR"].toString("#f0ead8"));
    html.replace("{{SECONDARY_FONT_COLOR}}", colors["SECONDARY_FONT_COLOR"].toString("#c8a96e"));
    html.replace("{{INSTRUMENT_ID_LABEL_FONT_COLOR}}", colors["INSTRUMENT_ID_LABEL_FONT_COLOR"].toString("#777770"));
    html.replace("{{INSTRUMENT_ID_VALUE_FONT_COLOR}}", colors["INSTRUMENT_ID_VALUE_FONT_COLOR"].toString("#1a1a1e"));
    html.replace("{{INSTRUMENT_ID_DIVIDER_FONT_COLOR}}", colors["INSTRUMENT_ID_DIVIDER_FONT_COLOR"].toString("#2c2518"));
    html.replace("{{VALUES_1_FONT_COLOR}}", colors["VALUES_1_FONT_COLOR"].toString("#1a1a1e"));
    html.replace("{{TABLE_BG_COLOR}}", colors["TABLE_BG_COLOR"].toString("#faf8f4"));
    html.replace("{{CURTAINS_DATA_TABLE_BG_COLOR}}", colors["CURTAINS_DATA_TABLE_BG_COLOR"].toString("#faf8f4"));
    html.replace("{{FONT_FAMILY}}", colors["FONT_FAMILY"].toString("Arial"));

    // Text scaling: final size = base size * global scale * region scale
    const int globalScale         = scalePercent(style, "GLOBAL_FONT_SCALE");
    const int headerScale         = scalePercent(style, "HEADER_FONT_SCALE");
    const int instrumentIdScale   = scalePercent(style, "INSTRUMENT_ID_FONT_SCALE");
    const int shutterSpeedsScale  = scalePercent(style, "SHUTTER_SPEEDS_FONT_SCALE");
    const int curtainTableScale   = scalePercent(style, "CURTAIN_TABLE_FONT_SCALE");
    const int statusBlockScale    = scalePercent(style, "STATUS_BLOCK_FONT_SCALE");
    const int remarksScale        = scalePercent(style, "REMARKS_FONT_SCALE");
    const int footerScale         = scalePercent(style, "FOOTER_FONT_SCALE");

    // Header
    html.replace("{{HEADER_TITLE_FONT_SIZE}}", scaledFontPt(15.0, globalScale, headerScale));
    html.replace("{{HEADER_SUB_FONT_SIZE}}", scaledFontPt(8.0, globalScale, headerScale));
    html.replace("{{HEADER_META_FONT_SIZE}}", scaledFontPt(7.0, globalScale, headerScale));

    // Instrument identification
    html.replace("{{INSTRUMENT_ID_VALUE_FONT_SIZE}}", scaledFontPt(8.5, globalScale, instrumentIdScale));
    html.replace("{{INSTRUMENT_ID_LABEL_FONT_SIZE}}", scaledFontPt(6.2, globalScale, instrumentIdScale));
    html.replace("{{INSTRUMENT_ID_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, instrumentIdScale));

    // Shutter speed measurements
    html.replace("{{SHUTTER_SPEEDS_TABLE_FONT_SIZE}}", scaledFontPt(8.0, globalScale, shutterSpeedsScale));
    html.replace("{{SHUTTER_SPEEDS_HEADER_FONT_SIZE}}", scaledFontPt(6.8, globalScale, shutterSpeedsScale));
    html.replace("{{SHUTTER_SPEEDS_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, shutterSpeedsScale));
    html.replace("{{PILL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, shutterSpeedsScale));
    html.replace("{{BADGE_FONT_SIZE}}", scaledFontPt(6.8, globalScale, shutterSpeedsScale));

    // Measurement charts section label
    html.replace("{{CHARTS_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, shutterSpeedsScale));

    // Curtain measurements table
    html.replace("{{CURTAIN_TABLE_FONT_SIZE}}", scaledFontPt(8.0, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_HEADER_FONT_SIZE}}", scaledFontPt(8.0, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_UNIT_FONT_SIZE}}", scaledFontPt(5.5, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, curtainTableScale));
    html.replace("{{FP_NOTE_FONT_SIZE}}", scaledFontPt(5.8, globalScale, curtainTableScale));

    // Status block
    html.replace("{{STATUS_TITLE_FONT_SIZE}}", scaledFontPt(10.0, globalScale, statusBlockScale));
    html.replace("{{STATUS_STATS_FONT_SIZE}}", scaledFontPt(7.5, globalScale, statusBlockScale));

    // Remarks
    html.replace("{{REMARKS_FONT_SIZE}}", scaledFontPt(7.5, globalScale, remarksScale));
    html.replace("{{REMARKS_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, remarksScale));

    // Footer
    html.replace("{{SIG_FONT_SIZE}}", scaledFontPt(6.0, globalScale, footerScale));
    html.replace("{{FOOTER_FONT_SIZE}}", scaledFontPt(5.8, globalScale, footerScale));

    // Cell padding is independent of the font scaling
    html.replace("{{TABLES_CELL_PADDING}}", style["TABLE_CELL_PADDING"].toString("5px"));

    // Header image
    QString imageBase64 = style["HEADER_IMAGE_BASE64"].toString();
    html.replace("{{HEADER_IMAGE_BASE64}}", imageBase64);
}

QJsonObject MainWindow::selectReportStyle(bool &printCurtainTable, bool &curtainTableOnSecondPage, bool &renderUntestedSpeedRows, ReportChartOptions &chartOptions)
{
    // Show curtain table options only for focal plane shutters (not Leaf Shutter)
    bool isFocalPlane = ui->shutterTypeComboBox->currentText() != "Leaf Shutter";

    // Build the chart selection matrix data from the currently measured rows.
    QList<QPair<int, QString>> speeds;      // (table row, speed label)
    QList<QPair<int, QString>> params;      // (paramDefs index, "short\nfull (unit)")
    QMap<int, QSet<int>> availableParams;   // table row -> chartable parameter indices

    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i) {
        if (!m_rowMeasurements.contains(i) || m_rowMeasurements[i].isEmpty())
            continue; // Speeds with fewer than 3 runs are excluded entirely

        QSet<int> paramsForRow;
        for (int p = 0; p < paramCount; ++p) {
            if (!isFocalPlane && paramIsFocalPlaneOnly(paramDefs[p]))
                continue; // Curtain travel/speed and slit width are focal-plane only
            if (validValueCount(m_rowMeasurements[i], paramDefs[p]) > 2)
                paramsForRow.insert(p);
        }
        if (paramsForRow.isEmpty())
            continue;

        QTableWidgetItem *item = ui->speedsTableWidget->item(i, 0);
        speeds.append(qMakePair(i, item ? item->text() : QString::number(i)));
        availableParams.insert(i, paramsForRow);
    }

    // Only expose parameter columns that actually have data in at least one
    // row, in the fixed chart display order (any parameter missing from that
    // order still gets appended so nothing silently disappears).
    QVector<int> orderedParams = chartParamOrder();
    for (int p = 0; p < paramCount; ++p) {
        if (!orderedParams.contains(p))
            orderedParams.append(p);
    }
    for (int p : orderedParams) {
        bool used = false;
        for (const QSet<int> &s : availableParams) {
            if (s.contains(p)) { used = true; break; }
        }
        if (!used)
            continue;
        const QString label = QString("%1\n%2 (%3)")
                .arg(QString::fromUtf8(paramShortNames[p]),
                     QString::fromUtf8(paramDefs[p].name),
                     QString::fromUtf8(paramDefs[p].unit));
        params.append(qMakePair(p, label));
    }

    ReportStyleSelectionDialog dialog(speeds, params, availableParams, isFocalPlane, this);
    if (dialog.exec() == QDialog::Accepted) {
        printCurtainTable = dialog.printCurtainTable();
        curtainTableOnSecondPage = dialog.curtainTableOnSecondPage();
        renderUntestedSpeedRows = dialog.renderUntestedSpeedRows();
        chartOptions.selection = dialog.chartSelection();
        const QJsonObject profile = dialog.selectedProfile();
        // Charts per row is stored per style profile (edited in Report Style).
        chartOptions.chartsPerRow = ReportChartStyle::fromProfile(profile).chartsPerRow;
        return profile;
    }
    // User cancelled — set defaults
    printCurtainTable = false;
    curtainTableOnSecondPage = false;
    renderUntestedSpeedRows = false;
    chartOptions = ReportChartOptions();
    return QJsonObject();
}

void MainWindow::onReportSettingsTriggered()
{
    ReportSettingsDialog dialog(this);
    dialog.exec();
}

void MainWindow::onDateFormatTriggered()
{
    DateFormatDialog dialog(this);
    dialog.exec();
}

void MainWindow::onFirmwareUpdateTriggered()
{
    FirmwareUpdateDialog dialog(&m_serialController, this);
    dialog.exec();
}

void MainWindow::setupLightSetupPanel()
{
    QVBoxLayout *contentLayout = ui->lightSetupContentLayout;

    QVBoxLayout *groupBoxLayout = ui->verticalLayoutLightSetup;

    // Create toggle button - placed directly in the group box outer layout, centered
    m_lightSetupToggleButton = new QPushButton("Light Setup", this);
    m_lightSetupToggleButton->setMinimumHeight(28);
    m_lightSetupToggleButton->setMaximumWidth(200);
    m_lightSetupToggleButton->setStyleSheet("font-size: 11px;");
    m_lightSetupToggleButton->setToolTip("Enter light setup mode to check and adjust the light level on both sensors");

    // Create quality label (hidden initially)
    m_lightSetupQualityLabel = new QLabel("Waiting for data...", this);
    m_lightSetupQualityLabel->setAlignment(Qt::AlignCenter);
    m_lightSetupQualityLabel->setStyleSheet("font-size: 10px; padding: 2px 4px; border-radius: 2px;");
    m_lightSetupQualityLabel->setToolTip("Overall light quality across the sensors (OK / BAD)");
    m_lightSetupQualityLabel->hide();

    // Sensor 1 title
    QLabel *sensor1Title = new QLabel("Sensor 1", this);
    QFont sensorFont = sensor1Title->font();
    sensorFont.setBold(false);
    sensorFont.setPointSize(9);
    sensor1Title->setFont(sensorFont);
    sensor1Title->hide();
    sensor1Title->setObjectName("sensor1Title");

    m_lightSetupSensor1Bar = new QProgressBar(this);
    m_lightSetupSensor1Bar->setRange(0, 100);
    m_lightSetupSensor1Bar->setValue(0);
    m_lightSetupSensor1Bar->setTextVisible(true);
    m_lightSetupSensor1Bar->setMinimumHeight(18);
    m_lightSetupSensor1Bar->setMaximumHeight(18);
    m_lightSetupSensor1Bar->setFormat("%p% — Waiting...");
    m_lightSetupSensor1Bar->setToolTip("Real-time light level on sensor 1");
    m_lightSetupSensor1Bar->setStyleSheet(
        "QProgressBar { border: 1px solid #ccc; border-radius: 3px; text-align: center; "
        "font-size: 9px; font-weight: bold; color: #000000; "
        "background-color: #f0f0f0; }"
        "QProgressBar::chunk { background-color: #9E9E9E; border-radius: 2px; }");
    m_lightSetupSensor1Bar->hide();

    // Sensor 2 title
    QLabel *sensor2Title = new QLabel("Sensor 2", this);
    sensor2Title->setFont(sensorFont);
    sensor2Title->hide();
    sensor2Title->setObjectName("sensor2Title");

    m_lightSetupSensor2Bar = new QProgressBar(this);
    m_lightSetupSensor2Bar->setRange(0, 100);
    m_lightSetupSensor2Bar->setValue(0);
    m_lightSetupSensor2Bar->setTextVisible(true);
    m_lightSetupSensor2Bar->setMinimumHeight(18);
    m_lightSetupSensor2Bar->setMaximumHeight(18);
    m_lightSetupSensor2Bar->setFormat("%p% — Waiting...");
    m_lightSetupSensor2Bar->setToolTip("Real-time light level on sensor 2");
    m_lightSetupSensor2Bar->setStyleSheet(
        "QProgressBar { border: 1px solid #ccc; border-radius: 3px; text-align: center; "
        "font-size: 9px; font-weight: bold; color: #000000; "
        "background-color: #f0f0f0; }"
        "QProgressBar::chunk { background-color: #9E9E9E; border-radius: 2px; }");
    m_lightSetupSensor2Bar->hide();

    // Add quality layout
    QVBoxLayout *qualityLayout = new QVBoxLayout();
    QLabel *qualityTitle = new QLabel("Light Quality", this);
    qualityTitle->hide();
    qualityTitle->setObjectName("qualityTitle");
    qualityLayout->addWidget(qualityTitle);
    qualityLayout->addWidget(m_lightSetupQualityLabel);

    // Add all sensor widgets to content layout (hidden initially)
    contentLayout->addWidget(sensor1Title);
    contentLayout->addWidget(m_lightSetupSensor1Bar);
    contentLayout->addWidget(sensor2Title);
    contentLayout->addWidget(m_lightSetupSensor2Bar);
    contentLayout->addLayout(qualityLayout);

    // Button goes into the group box outer layout, between two stretches for centering
    groupBoxLayout->addStretch(1);
    groupBoxLayout->addWidget(m_lightSetupToggleButton, 0, Qt::AlignCenter);
    groupBoxLayout->addStretch(1);

    // Connect toggle button
    connect(m_lightSetupToggleButton, &QPushButton::clicked, this, &MainWindow::onLightSetupToggleClicked);

    // Connect serial data
    connect(&m_serialController, &SerialController::lightSetupDataReceived,
            this, &MainWindow::onLightSetupDataReceived);

    // Show initial idle state
    hideLightSetupContent();
}

void MainWindow::showLightSetupContent()
{
    // Show the quality label directly (it was hidden in the inner layout)
    m_lightSetupQualityLabel->show();
    m_lightSetupToggleButton->setText("Exit Light Setup");

    // Show all hidden widgets in the content layout (sensor titles, bars, quality)
    for (int i = 0; i < ui->lightSetupContentLayout->count(); ++i) {
        QLayoutItem *item = ui->lightSetupContentLayout->itemAt(i);
        if (item->widget()) {
            item->widget()->show();
        }
    }

    // Show widgets inside the quality layout (which is nested inside the content layout)
    QLabel *qualityTitle = ui->groupBoxLightSetup->findChild<QLabel*>("qualityTitle");
    if (qualityTitle) {
        qualityTitle->show();
    }

    // Remove the height caps and let the layout size the group box to its
    // content; an explicit minimum here would clip the quality label/bar.
    ui->groupBoxLightSetup->setMinimumHeight(0);
    ui->groupBoxLightSetup->setMaximumHeight(QWIDGETSIZE_MAX);

    m_lightSetupActive = true;
}

void MainWindow::hideLightSetupContent()
{
    // Hide all widgets in the content layout (sensor titles, bars, quality label)
    for (int i = 0; i < ui->lightSetupContentLayout->count(); ++i) {
        QLayoutItem *item = ui->lightSetupContentLayout->itemAt(i);
        if (item->widget()) {
            item->widget()->hide();
        }
    }

    // Hide widgets inside the quality layout (which is nested inside the content layout)
    m_lightSetupQualityLabel->hide();
    QLabel *qualityTitle = ui->groupBoxLightSetup->findChild<QLabel*>("qualityTitle");
    if (qualityTitle) {
        qualityTitle->hide();
    }

    m_lightSetupToggleButton->setText("Light Setup");

    // Compact the group box - just enough for title bar + button height + margins
    ui->groupBoxLightSetup->setMinimumHeight(0);
    ui->groupBoxLightSetup->setMaximumHeight(70);

    m_lightSetupActive = false;
}

void MainWindow::onLightSetupToggleClicked()
{
    if (!m_lightSetupActive) {
        // Enter light setup mode
        if (!m_serialController.isConnected()) {
            QMessageBox::warning(this, "Error", "Device not connected.");
            return;
        }

        // If a measurement is in progress, abort it first
        if (m_currentMeasurementRow >= 0) {
            m_serialController.abortOperation();
            finalizeMeasurement(true);
        }

        showLightSetupContent();
        m_serialController.requestLightSetup();
    } else {
        // Exit light setup mode
        if (m_serialController.isConnected()) {
            m_serialController.abortOperation();
        }
        hideLightSetupContent();
    }
}

void MainWindow::onLightSetupDataReceived(const QJsonObject &data)
{
    LightSetupLevels::applySensorBar(m_lightSetupSensor1Bar,
                                     data["sensor1Level"].toInt(0),
                                     data["sensor1Status"].toString("LIGHT_STATUS_UNKNOWN"));
    LightSetupLevels::applySensorBar(m_lightSetupSensor2Bar,
                                     data["sensor2Level"].toInt(0),
                                     data["sensor2Status"].toString("LIGHT_STATUS_UNKNOWN"));
    LightSetupLevels::applyQualityLabel(m_lightSetupQualityLabel,
                                        data["lightQuality"].toString("LIGHT_QUALITY_UNKNOWN"));
}

void MainWindow::onConnectToDeviceTriggered()
{
    bool isStartup = (sender() == nullptr); // singleShot passes nullptr
    ConnectionDialog dialog(&m_serialController, isStartup, this);
    dialog.exec();
}

void MainWindow::renderReportWithFooter(QPagedPaintDevice *device, const QString &mainHtml, const QString &footerHtml)
{
    // Get device resolution (DPI)
    int deviceDpi = device->logicalDpiX();

    // Scale factor from points (72 DPI) to device DPI
    qreal scale = deviceDpi / 72.0;

    // Page dimensions in points (A4 with 10mm margins)
    qreal pageWidthPt = (210.0 - 20.0) * 72.0 / 25.4;   // ~538.58 pt
    qreal pageHeightPt = (297.0 - 20.0) * 72.0 / 25.4;  // ~785.2 pt

    // Reserve a thin strip at the bottom of every page for the page number so it
    // never overlaps the report content.
    const qreal pageNumberStripPt = 16.0;
    const qreal contentHeightPt = pageHeightPt - pageNumberStripPt;

    // Create main document (using point-based coordinates)
    QTextDocument mainDoc;
    mainDoc.setDocumentMargin(0);
    mainDoc.setTextWidth(pageWidthPt);
    mainDoc.setPageSize(QSizeF(pageWidthPt, contentHeightPt));
    mainDoc.setHtml(mainHtml);

    // Create footer document
    QTextDocument footerDoc;
    footerDoc.setDocumentMargin(0);
    footerDoc.setTextWidth(pageWidthPt);
    footerDoc.setHtml(footerHtml);
    QSizeF footerSize = footerDoc.size();

    // Get page count
    int pageCount = mainDoc.pageCount();
    if (pageCount < 1) pageCount = 1;

    // The footer is drawn over the last page, so make sure the main content
    // actually ends above it. If the last page is full, move the footer to
    // an extra page instead of letting it overlap the report content.
    const qreal footerGapPt = 10.0;
    const qreal footerY = contentHeightPt - footerSize.height();
    const qreal lastPageContentHeight =
        mainDoc.size().height() - (pageCount - 1) * contentHeightPt;
    const bool footerOnNewPage = lastPageContentHeight > footerY - footerGapPt;
    const int totalPages = pageCount + (footerOnNewPage ? 1 : 0);

    // Small, subtle font used for the "Page X of Y" label.
    QFont pageNumberFont;
    pageNumberFont.setPointSizeF(6.5);

    // Render page by page
    QPainter painter(device);

    for (int i = 0; i < totalPages; ++i) {
        if (i > 0) {
            device->newPage();
        }

        const bool isFooterPage = footerOnNewPage ? (i == totalPages - 1)
                                                  : (i == pageCount - 1);

        if (i < pageCount) {
            painter.save();

            // Scale painter to match device resolution with document's point-based coordinates
            painter.scale(scale, scale);

            // Clip to the content area (above the page-number strip, in points)
            painter.setClipRect(QRectF(0, 0, pageWidthPt, contentHeightPt));

            // Translate to show this page's portion of the document
            qreal yOffset = -i * contentHeightPt;
            painter.translate(0, yOffset);

            // Draw the entire document (only the clipped page area will be visible)
            mainDoc.drawContents(&painter);

            painter.restore();
        }

        // Page number, bottom-right, on every page
        painter.save();
        painter.scale(scale, scale);
        painter.setFont(pageNumberFont);
        painter.setPen(QColor(0x66, 0x66, 0x66));
        const QString pageText = QString("Page %1 of %2").arg(i + 1).arg(totalPages);
        painter.drawText(QRectF(0, contentHeightPt, pageWidthPt, pageNumberStripPt),
                         Qt::AlignRight | Qt::AlignVCenter, pageText);
        painter.restore();

        // Footer, just above the page-number strip on the last page
        if (isFooterPage) {
            painter.save();
            painter.scale(scale, scale);
            painter.translate(0, footerY);
            footerDoc.drawContents(&painter);
            painter.restore();
        }
    }

    painter.end();
}

void MainWindow::onSavePDFReportClicked()
{
    if (!hasMeasurementResults()) {
        QMessageBox::information(this, "Report", "Make at least one measurement before generating a report.");
        return;
    }

    // Show report style selection dialog
    bool printCurtainTable = false;
    bool curtainTableOnSecondPage = false;
    bool renderUntestedSpeedRows = false;
    ReportChartOptions chartOptions;
    QJsonObject reportStyle = selectReportStyle(printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (reportStyle.isEmpty()) return; // User cancelled

    QString html = generateReportHtml(reportStyle, printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (html.isEmpty()) return;
    
    QString footerHtml = generateFooterHtml(reportStyle);

    // Determine the starting directory: use last used dir from settings,
    // or default to the user's Documents location.
    QString lastDir = m_settings.value("lastReportDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists()) {
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    QString defaultReport = lastDir + QDir::separator() + buildReportFileName("pdf");
    QString fileName = QFileDialog::getSaveFileName(this, "Save PDF Report", defaultReport, "PDF Files (*.pdf)");
    if (fileName.isEmpty()) return;

    // Remember the directory for next time
    m_settings.setValue("lastReportDir", QFileInfo(fileName).absolutePath());

    QPdfWriter writer(fileName);
    writer.setPageSize(QPageSize::A4);
    writer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);
    writer.setResolution(72);  // Use 72 DPI to match QTextDocument point-based coordinates

    // Render report with footer on last page
    renderReportWithFooter(&writer, html, footerHtml);

    QMessageBox::information(this, "Report Saved", QString("PDF saved to:\n%1").arg(fileName));
}

void MainWindow::onSaveHTMLReportClicked()
{
    if (!hasMeasurementResults()) {
        QMessageBox::information(this, "Report", "Make at least one measurement before generating a report.");
        return;
    }

    // Show report style selection dialog
    bool printCurtainTable = false;
    bool curtainTableOnSecondPage = false;
    bool renderUntestedSpeedRows = false;
    ReportChartOptions chartOptions;
    QJsonObject reportStyle = selectReportStyle(printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (reportStyle.isEmpty()) return; // User cancelled

    QString html = generateReportHtml(reportStyle, printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (html.isEmpty()) return;

    // The standalone HTML export keeps the footer inline; PDF/print render it
    // separately on the last page.
    const QString footerDocument = generateFooterHtml(reportStyle);
    const int footerBodyStart = footerDocument.indexOf("<body>");
    const int footerBodyEnd = footerDocument.lastIndexOf("</body>");
    if (footerBodyStart >= 0 && footerBodyEnd > footerBodyStart) {
        const QString footerFragment = footerDocument.mid(
            footerBodyStart + 6, footerBodyEnd - footerBodyStart - 6);
        const int mainBodyEnd = html.lastIndexOf("</body>");
        if (mainBodyEnd >= 0)
            html.insert(mainBodyEnd, footerFragment);
        else
            html += footerFragment;
    }

    // Determine the starting directory: use last used dir from settings,
    // or default to the user's Documents location.
    QString lastDir = m_settings.value("lastReportDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists()) {
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }
    QString defaultReport = lastDir + QDir::separator() + buildReportFileName("html");
    QString fileName = QFileDialog::getSaveFileName(this, "Save HTML Report", defaultReport, "HTML Files (*.html)");
    if (fileName.isEmpty()) return;

    // Remember the directory for next time
    m_settings.setValue("lastReportDir", QFileInfo(fileName).absolutePath());

    QFile file(fileName);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Error", QString("Cannot save HTML report to:\n%1").arg(fileName));
        return;
    }
    file.write(html.toUtf8());
    file.close();

    QMessageBox::information(this, "Report Saved", QString("HTML saved to:\n%1").arg(fileName));
}

void MainWindow::onExportCsvTriggered()
{
    // Only speeds with finalized measurements can be exported
    QList<QPair<int, QString>> speeds;
    const int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i) {
        if (i >= m_rowsData.size() || m_rowsData[i].runs.isEmpty())
            continue;
        QTableWidgetItem *item = ui->speedsTableWidget->item(i, 0);
        speeds.append(qMakePair(i, item ? item->text() : QString::number(i)));
    }

    if (speeds.isEmpty()) {
        QMessageBox::information(this, "Export CSV", "No measurement results to export.");
        return;
    }

    const bool isFocalPlane = ui->shutterTypeComboBox->currentText() != "Leaf Shutter";
    CsvExportDialog dialog(speeds, isFocalPlane, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    const QList<int> rows = dialog.selectedRows();
    if (rows.isEmpty())
        return;

    const QString csv = buildCsvContent(rows,
                                        dialog.selectedAggregateColumns(),
                                        dialog.selectedRunColumns(),
                                        dialog.exportAggregates(),
                                        dialog.exportRuns(),
                                        dialog.exportMetadata());

    // Reuse the report directory so all exports land in the same place
    QString lastDir = m_settings.value("lastReportDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists())
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultFile = lastDir + QDir::separator() + buildExportFileName("ST-2_export", "csv");
    const QString fileName = QFileDialog::getSaveFileName(this, "Export CSV", defaultFile, "CSV Files (*.csv)");
    if (fileName.isEmpty())
        return;

    m_settings.setValue("lastReportDir", QFileInfo(fileName).absolutePath());

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly)
        || file.write("\xEF\xBB\xBF") < 0
        || file.write(csv.toUtf8()) < 0
        || !file.commit()) {
        QMessageBox::warning(this, "Error", QString("Cannot save CSV file to:\n%1").arg(fileName));
        return;
    }

    QMessageBox::information(this, "CSV Saved",
                             QString("CSV saved to:\n%1").arg(QDir::toNativeSeparators(fileName)));
}

void MainWindow::onPrintReportTriggered()
{
    if (!hasMeasurementResults()) {
        QMessageBox::information(this, "Report", "Make at least one measurement before printing a report.");
        return;
    }

    // Show report style selection dialog
    bool printCurtainTable = false;
    bool curtainTableOnSecondPage = false;
    bool renderUntestedSpeedRows = false;
    ReportChartOptions chartOptions;
    QJsonObject reportStyle = selectReportStyle(printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (reportStyle.isEmpty()) return; // User cancelled

    QString html = generateReportHtml(reportStyle, printCurtainTable, curtainTableOnSecondPage, renderUntestedSpeedRows, chartOptions);
    if (html.isEmpty()) return;
    
    QString footerHtml = generateFooterHtml(reportStyle);

    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize::A4);
    printer.setPageMargins(QMarginsF(10, 10, 10, 10), QPageLayout::Millimeter);

    QPrintDialog printDialog(&printer, this);
    printDialog.setWindowTitle("Print Report");
    if (printDialog.exec() != QDialog::Accepted) {
        return;
    }

    // Render report with footer on last page
    renderReportWithFooter(&printer, html, footerHtml);
}

void MainWindow::updateDeviceStatusBar()
{
    if (!m_deviceStatusLabel) return;

    if (m_serialController.isConnected()) {
        QString deviceName = m_serialController.deviceName().isEmpty() ? "Unknown" : m_serialController.deviceName();
        QString fwVersion = m_serialController.swVersion().isEmpty() ? "N/A" : m_serialController.swVersion();
        QString hwVersion = m_serialController.hwVersion().isEmpty() ? "N/A" : m_serialController.hwVersion();
        QString portName = m_serialController.portName().isEmpty() ? "N/A" : m_serialController.portName();
        QString serialNumber = m_serialController.deviceSerialNumber().isEmpty()
            ? "N/A"
            : m_serialController.deviceSerialNumber();

        QString statusText = QString("<span style='color: #45ba4a; font-size: 16px;'>●</span> Connected device: %1 on port %2 | S/N: %3 | Firmware ver: %4 | Hardware version: %5")
                                 .arg(deviceName)
                                 .arg(portName)
                                 .arg(serialNumber)
                                 .arg(fwVersion)
                                 .arg(hwVersion);

        m_deviceStatusLabel->setText(statusText);
        m_deviceStatusLabel->setStyleSheet("padding: 2px 8px;");
        captureSessionDeviceInfo();
    } else {
        m_deviceStatusLabel->setText("<span style='color: #e21e1e; font-size: 16px;'>●</span> No device connected");
        m_deviceStatusLabel->setStyleSheet("padding: 2px 8px;");
    }
}

void MainWindow::onSaveSessionTriggered()
{
    // Save to the current file; falls back to "Save As" for an untitled session
    saveSessionInteractive();
}

void MainWindow::onSaveSessionAsTriggered()
{
    saveSessionAsInteractive();
}

void MainWindow::onSaveSessionCopyTriggered()
{
    // Save to another file without changing the current session file association
    QString defaultPath = sessionDialogDirectory() + QDir::separator() + suggestedSessionFileName();
    QString fileName = QFileDialog::getSaveFileName(this, "Save A Copy", defaultPath, "ST-2 Session Files (*.stapp)");
    if (fileName.isEmpty())
        return;

    if (saveSessionToFile(fileName))
        m_settings.setValue("lastSessionDirectory", QFileInfo(fileName).absolutePath());
}

bool MainWindow::saveSessionInteractive()
{
    if (m_currentSessionFilePath.isEmpty())
        return saveSessionAsInteractive();

    if (!saveSessionToFile(m_currentSessionFilePath))
        return false;

    setSessionDirty(false);
    return true;
}

bool MainWindow::saveSessionAsInteractive()
{
    QString defaultPath = m_currentSessionFilePath.isEmpty()
        ? sessionDialogDirectory() + QDir::separator() + suggestedSessionFileName()
        : m_currentSessionFilePath;
    QString fileName = QFileDialog::getSaveFileName(this, "Save Session As", defaultPath, "ST-2 Session Files (*.stapp)");
    if (fileName.isEmpty())
        return false;

    if (!saveSessionToFile(fileName))
        return false;

    m_currentSessionFilePath = fileName;
    m_settings.setValue("lastSessionDirectory", QFileInfo(fileName).absolutePath());
    addToRecentSessionFiles(fileName);
    setSessionDirty(false);
    return true;
}

QJsonObject MainWindow::buildSessionJson()
{
    QJsonObject session;

    // Save app version
    session["appVersion"] = APP_VERSION;

    // Measurement context: when and on which tester it was captured
    captureSessionDeviceInfo();
    session["measuredAt"] = m_sessionMeasuredAt.isValid()
        ? m_sessionMeasuredAt.toString(Qt::ISODateWithMs)
        : QString();
    session["deviceName"] = m_sessionDeviceName;
    session["deviceSerial"] = m_sessionDeviceSerial;
    session["firmware"] = m_sessionFirmware;
    session["hardware"] = m_sessionHardware;

    // Save report data
    session["cameraModel"] = ui->cameraModelField->text();
    session["serialNumber"] = ui->serialNumberField->text();
    session["frameSizeIndex"] = ui->frameSizeComboBox->currentIndex();
    session["shutterTypeIndex"] = ui->shutterTypeComboBox->currentIndex();
    session["runsPerSpeedIndex"] = ui->runsPerSpeedComboBox->currentIndex();
    session["statusRules"] = statusRulesToJson();
    session["notes"] = ui->notesTextEdit->toPlainText();

    // Save speed series - smart handling
    int seriesIndex = ui->speedSeriesComboBox->currentIndex();
    if (seriesIndex == 0 || seriesIndex == 1)
    {
        // Standard built-in series - save index
        session["speedSeriesIndex"] = seriesIndex;
    }
    else
    {
        // Custom series - save name and speeds string
        QString seriesName = ui->speedSeriesComboBox->itemText(seriesIndex);
        session["speedSeriesName"] = seriesName;

        // Find the speeds string for this custom series
        QJsonArray customSeries = loadCustomSeries();
        for (int i = 0; i < customSeries.size(); ++i)
        {
            QJsonObject obj = customSeries[i].toObject();
            if (obj["name"].toString() == seriesName)
            {
                session["speedSeriesSpeeds"] = obj["speeds"].toString();
                break;
            }
        }
    }

    // Save measurements data (complete and partially measured rows alike,
    // no computed fields - aggregates and statuses are recalculated on restore)
    QJsonArray rowsDataArray;
    for (int i = 0; i < m_rowsData.size(); ++i) {
        const RowData &rowData = m_rowsData[i];
        if (rowData.runs.isEmpty()) continue;

        QJsonObject rowObj;
        rowObj["rowIndex"] = i;

        QJsonArray runsArray;
        for (const MeasurementRun &run : rowData.runs) {
            QJsonObject runObj;
            runObj["sensor0Time"] = run.sensor0Time;
            runObj["sensor1Time"] = run.sensor1Time;
            runObj["curtain1spanAtime"] = run.curtain1spanAtime;
            runObj["curtain1spanAspeed"] = run.curtain1spanAspeed;
            runObj["curtain2spanAtime"] = run.curtain2spanAtime;
            runObj["curtain2spanAspeed"] = run.curtain2spanAspeed;
            runObj["slitWidthSensor0"] = run.slitWidthSensor0;
            runObj["slitWidthSensor1"] = run.slitWidthSensor1;
            runObj["slitWidthAverage"] = run.slitWidthAverage;
            runsArray.append(runObj);
        }
        rowObj["runs"] = runsArray;
        rowsDataArray.append(rowObj);
    }
    session["rowsData"] = rowsDataArray;

    // Save the per-row "Measure" selection used by the automatic run
    QJsonArray rowMeasureFlags;
    const int measureRowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < measureRowCount; ++i) {
        rowMeasureFlags.append(isRowSelectedForMeasure(i));
    }
    session["rowMeasureFlags"] = rowMeasureFlags;

    return session;
}

bool MainWindow::saveSessionToFile(const QString &filePath)
{
    // QSaveFile writes through a temporary file and commits atomically,
    // so an existing session file cannot be corrupted by a failed write
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "Error", QString("Cannot save session to:\n%1").arg(filePath));
        return false;
    }

    QJsonDocument doc(buildSessionJson());
    file.write(doc.toJson(QJsonDocument::Indented));

    if (!file.commit()) {
        QMessageBox::warning(this, "Error", QString("Cannot save session to:\n%1").arg(filePath));
        return false;
    }

    statusBar()->showMessage(QString("Session saved to: %1").arg(QDir::toNativeSeparators(filePath)), 5000);
    return true;
}

bool MainWindow::maybeSaveSession()
{
    if (!m_sessionDirty)
        return true;

    QMessageBox msg(this);
    msg.setWindowTitle("Unsaved Session");
    msg.setText("The current session has unsaved results. Save the session before continuing?");

    QAbstractButton *saveBtn = msg.addButton("Save Session", QMessageBox::AcceptRole);
    msg.addButton("Discard", QMessageBox::DestructiveRole);
    QAbstractButton *cancelBtn = msg.addButton("Cancel", QMessageBox::RejectRole);

    msg.exec();

    QAbstractButton *clicked = msg.clickedButton();
    if (clicked == saveBtn)
        return saveSessionInteractive(); // false if the save dialog was cancelled
    if (clicked == cancelBtn)
        return false;
    return true; // Discard
}

void MainWindow::setSessionDirty(bool dirty)
{
    m_sessionDirty = dirty;
    updateWindowTitle();
}

void MainWindow::updateWindowTitle()
{
    const QString sessionName = m_currentSessionFilePath.isEmpty()
        ? QString("Untitled Session")
        : QFileInfo(m_currentSessionFilePath).fileName();
    // "[*]" is the Qt placeholder for the window-modified indicator
    setWindowTitle(QString("[*]%1 — Shutter Tester App v%2").arg(sessionName, APP_VERSION));
    setWindowModified(m_sessionDirty);
}

void MainWindow::captureSessionDeviceInfo()
{
    if (m_sessionDeviceName.isEmpty())
        m_sessionDeviceName = m_serialController.deviceName();
    if (m_sessionDeviceSerial.isEmpty())
        m_sessionDeviceSerial = m_serialController.deviceSerialNumber();
    if (m_sessionFirmware.isEmpty())
        m_sessionFirmware = m_serialController.swVersion();
    if (m_sessionHardware.isEmpty())
        m_sessionHardware = m_serialController.hwVersion();
}

QString MainWindow::reportDeviceName() const
{
    return m_sessionDeviceName.isEmpty() ? m_serialController.deviceName() : m_sessionDeviceName;
}

QString MainWindow::reportDeviceSerial() const
{
    return m_sessionDeviceSerial.isEmpty() ? m_serialController.deviceSerialNumber() : m_sessionDeviceSerial;
}

QString MainWindow::reportFirmwareVersion() const
{
    return m_sessionFirmware.isEmpty() ? m_serialController.swVersion() : m_sessionFirmware;
}

QString MainWindow::reportHardwareVersion() const
{
    return m_sessionHardware.isEmpty() ? m_serialController.hwVersion() : m_sessionHardware;
}

QString MainWindow::reportMeasurementDate() const
{
    if (!m_sessionMeasuredAt.isValid())
        return QString();
    return AppDateTime::formatDateTime(m_sessionMeasuredAt);
}

QString MainWindow::suggestedSessionFileName() const
{
    return buildExportFileName(QStringLiteral("ST-2_session"), QStringLiteral("stapp"));
}

QString MainWindow::buildReportFileName(const QString &extension) const
{
    return buildExportFileName(QStringLiteral("ST-2_report"), extension);
}

QString MainWindow::buildCsvContent(const QList<int> &rows,
                                    const QSet<int> &aggregateColumns,
                                    const QSet<int> &runColumns,
                                    bool exportAggregates,
                                    bool exportRuns,
                                    bool exportMetadata) const
{
    // RFC 4180 escaping: quote fields that contain the delimiter, quotes or line breaks.
    auto escapeField = [](const QString &value) -> QString {
        if (value.contains(',') || value.contains('"') || value.contains('\n') || value.contains('\r')) {
            QString escaped = value;
            escaped.replace('"', "\"\"");
            return QStringLiteral("\"%1\"").arg(escaped);
        }
        return value;
    };

    QStringList lines;
    auto appendRow = [&lines, &escapeField](const QStringList &fields) {
        QStringList escaped;
        for (const QString &field : fields)
            escaped.append(escapeField(field));
        lines.append(escaped.join(','));
    };

    // Invalid device values are negative (-999 or error codes); they become empty cells.
    auto formatValue = [](double value) -> QString {
        return value > 0.0 ? QString::number(value, 'f', 2) : QString();
    };
    auto formatTimeValue = [](double value) -> QString {
        return value > 0.0 ? QString::number(value, 'f', 3) : QString();
    };
    // Leaf rows may have a single valid sensor; a missing sensor stays empty.
    auto formatSensorAvg = [](double value) -> QString {
        return value > 0.0 ? QString::number(value, 'f', 3) : QString();
    };

    const bool isFocalPlane = ui->shutterTypeComboBox->currentText() != "Leaf Shutter";

    auto averageValid = [](const QVector<MeasurementRun> &runs,
                           double MeasurementRun::*member) -> double {
        double sum = 0.0;
        int count = 0;
        for (const MeasurementRun &run : runs) {
            const double value = run.*member;
            if (value > 0.0) {
                sum += value;
                ++count;
            }
        }
        return count > 0 ? sum / count : -1.0;
    };

    // --- Session metadata as comments (left panel + live device info) ---
    if (exportMetadata) {
        lines.append("# ST-2 Shutter Tester CSV export");
        lines.append(QString("# Export Date: %1").arg(AppDateTime::formatCurrentDateTime()));
        const QString measurementDate = reportMeasurementDate();
        lines.append(QString("# Measurement Date: %1")
                         .arg(measurementDate.isEmpty() ? QStringLiteral("N/A") : measurementDate));
        lines.append(QString("# App Version: %1").arg(APP_VERSION));
        lines.append(QString("# Camera Model: %1").arg(ui->cameraModelField->text()));
        lines.append(QString("# Serial Number: %1").arg(ui->serialNumberField->text()));
        lines.append(QString("# Frame Size: %1").arg(ui->frameSizeComboBox->currentText()));
        lines.append(QString("# Shutter Type: %1").arg(ui->shutterTypeComboBox->currentText()));
        lines.append(QString("# Speed Series: %1").arg(ui->speedSeriesComboBox->currentText()));
        lines.append(QString("# Runs Per Speed: %1").arg(ui->runsPerSpeedComboBox->currentText()));
        const QStringList statusRuleLines = StatusRules::summaryText(m_statusRules).split('\n');
        for (const QString &line : statusRuleLines)
            lines.append(QString("# Status Rule: %1").arg(line));

        const QString firmware = reportFirmwareVersion();
        lines.append(QString("# Firmware: %1")
                         .arg(firmware.isEmpty() ? QStringLiteral("N/A")
                                                 : QStringLiteral("ST-2 FW %1").arg(firmware)));
        const QString hardware = reportHardwareVersion();
        lines.append(QString("# Hardware: %1")
                         .arg(hardware.isEmpty() ? QStringLiteral("N/A") : hardware));
        const QString testerSerial = reportDeviceSerial();
        lines.append(QString("# Tester Serial Number: %1")
                         .arg(testerSerial.isEmpty() ? QStringLiteral("N/A") : testerSerial));

        QString device = reportDeviceName();
        if (device.isEmpty())
            device = QStringLiteral("N/A");
        const QString portName = m_serialController.isConnected()
            ? m_serialController.portName()
            : QString();
        if (!portName.isEmpty())
            device += QStringLiteral(" (%1)").arg(portName);
        lines.append(QString("# Device: %1").arg(device));

        QString notes = ui->notesTextEdit->toPlainText();
        if (!notes.isEmpty()) {
            notes.replace("\r\n", "\n");
            QStringList noteLines = notes.split('\n');
            while (!noteLines.isEmpty() && noteLines.last().trimmed().isEmpty())
                noteLines.removeLast();
            for (QString noteLine : noteLines) {
                noteLine.remove('\r');
                lines.append(QString("# Notes: %1").arg(noteLine));
            }
        }
    }

    const auto speedLabel = [this](int row) -> QString {
        QTableWidgetItem *item = ui->speedsTableWidget->item(row, 0);
        return item ? item->text() : QString::number(row);
    };

    // --- Aggregate results: one row per speed ---
    if (exportAggregates) {
        // Emit columns in the dialog's list order (enum ids are only stable keys).
        QList<int> orderedColumns;
        for (int column : CsvExportDialog::aggregateColumnOrder()) {
            if (!isFocalPlane && csvAggregateColumnIsFocalPlaneOnly(column))
                continue;
            if (aggregateColumns.contains(column))
                orderedColumns.append(column);
        }

        if (!lines.isEmpty())
            lines.append(QString());
        lines.append("# Aggregate results (one row per speed)");

        QStringList header;
        for (int column : orderedColumns)
            header.append(CsvExportDialog::aggregateHeader(column));
        appendRow(header);

        for (int row : rows) {
            if (row < 0 || row >= m_rowsData.size())
                continue;
            const RowData &rowData = m_rowsData[row];
            if (rowData.runs.isEmpty())
                continue;

            // Run consistency: CV (EV/%) and Min-Max/Spread (EV), same as the UI
            const RunConsistency consistency = computeRunConsistency(rowData.runs);

            QStringList fields;
            for (int column : orderedColumns) {
                switch (column) {
                case CsvExportDialog::AggSpeed:
                    fields.append(speedLabel(row));
                    break;
                case CsvExportDialog::AggSensor1Avg:
                    fields.append(formatSensorAvg(rowData.avg0));
                    break;
                case CsvExportDialog::AggSensor2Avg:
                    fields.append(formatSensorAvg(rowData.avg1));
                    break;
                case CsvExportDialog::AggAverage:
                    fields.append(formatSensorAvg(rowData.avg));
                    break;
                case CsvExportDialog::AggDeviationEv:
                    fields.append(QString::number(rowData.devEV, 'f', 2));
                    break;
                case CsvExportDialog::AggCv:
                    fields.append(consistency.count >= 2
                        ? QString("%1/%2").arg(consistency.cvEv, 0, 'f', 2)
                                          .arg(consistency.cvPercent, 0, 'f', 2)
                        : QString());
                    break;
                case CsvExportDialog::AggMinMax:
                    fields.append(consistency.count >= 1
                        ? QString("%1/%2;%3")
                              .arg(QString::number(consistency.minEv, 'f', 2))
                              .arg(QString(consistency.maxEv >= 0.0 ? "+" : "")
                                   + QString::number(consistency.maxEv, 'f', 2))
                              .arg(consistency.spreadEv, 0, 'f', 2)
                        : QString());
                    break;
                case CsvExportDialog::AggStatus:
                    fields.append(rowData.status);
                    break;
                case CsvExportDialog::AggRuns:
                    fields.append(QString::number(rowData.runs.size()));
                    break;
                case CsvExportDialog::AggCurtain1Speed:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::curtain1spanAspeed)));
                    break;
                case CsvExportDialog::AggCurtain2Speed:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::curtain2spanAspeed)));
                    break;
                case CsvExportDialog::AggCurtain1Time:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::curtain1spanAtime)));
                    break;
                case CsvExportDialog::AggCurtain2Time:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::curtain2spanAtime)));
                    break;
                case CsvExportDialog::AggSlitWidthSensor1:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::slitWidthSensor0)));
                    break;
                case CsvExportDialog::AggSlitWidthSensor2:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::slitWidthSensor1)));
                    break;
                case CsvExportDialog::AggSlitWidthAverage:
                    fields.append(formatValue(averageValid(rowData.runs, &MeasurementRun::slitWidthAverage)));
                    break;
                case CsvExportDialog::AggSensor1Speed: {
                    const QString speed = speedFractionText(rowData.avg0);
                    fields.append(speed == "-" ? QString() : speed);
                    break;
                }
                case CsvExportDialog::AggSensor2Speed: {
                    const QString speed = speedFractionText(rowData.avg1);
                    fields.append(speed == "-" ? QString() : speed);
                    break;
                }
                case CsvExportDialog::AggAverageSpeed: {
                    const QString speed = speedFractionText(rowData.avg);
                    fields.append(speed == "-" ? QString() : speed);
                    break;
                }
                default:
                    fields.append(QString());
                    break;
                }
            }
            appendRow(fields);
        }
    }

    // --- Raw measurement runs: one row per run ---
    if (exportRuns) {
        QList<int> orderedColumns;
        for (int column = 0; column < CsvExportDialog::RunColumnCount; ++column) {
            if (!isFocalPlane && csvRunColumnIsFocalPlaneOnly(column))
                continue;
            if (runColumns.contains(column))
                orderedColumns.append(column);
        }

        if (!lines.isEmpty())
            lines.append(QString());
        lines.append("# Raw measurement runs (one row per run)");

        QStringList header;
        for (int column : orderedColumns)
            header.append(CsvExportDialog::runHeader(column));
        appendRow(header);

        for (int row : rows) {
            if (row < 0 || row >= m_rowsData.size())
                continue;
            const RowData &rowData = m_rowsData[row];
            if (rowData.runs.isEmpty())
                continue;

            for (int runIndex = 0; runIndex < rowData.runs.size(); ++runIndex) {
                const MeasurementRun &run = rowData.runs[runIndex];
                QStringList fields;
                for (int column : orderedColumns) {
                    switch (column) {
                    case CsvExportDialog::RunSpeed:
                        fields.append(speedLabel(row));
                        break;
                    case CsvExportDialog::RunIndex:
                        fields.append(QString::number(runIndex + 1));
                        break;
                    case CsvExportDialog::RunSensor1Time:
                        fields.append(formatTimeValue(run.sensor0Time));
                        break;
                    case CsvExportDialog::RunSensor2Time:
                        fields.append(formatTimeValue(run.sensor1Time));
                        break;
                    case CsvExportDialog::RunCurtain1Time:
                        fields.append(formatValue(run.curtain1spanAtime));
                        break;
                    case CsvExportDialog::RunCurtain1Speed:
                        fields.append(formatValue(run.curtain1spanAspeed));
                        break;
                    case CsvExportDialog::RunCurtain2Time:
                        fields.append(formatValue(run.curtain2spanAtime));
                        break;
                    case CsvExportDialog::RunCurtain2Speed:
                        fields.append(formatValue(run.curtain2spanAspeed));
                        break;
                    case CsvExportDialog::RunSlitWidthSensor1:
                        fields.append(formatValue(run.slitWidthSensor0));
                        break;
                    case CsvExportDialog::RunSlitWidthSensor2:
                        fields.append(formatValue(run.slitWidthSensor1));
                        break;
                    case CsvExportDialog::RunSlitWidthAverage:
                        fields.append(formatValue(run.slitWidthAverage));
                        break;
                    default:
                        fields.append(QString());
                        break;
                    }
                }
                appendRow(fields);
            }
        }
    }

    // CRLF is required by RFC 4180 and is what Excel expects
    return lines.join("\r\n") + "\r\n";
}

QString MainWindow::buildExportFileName(const QString &prefix, const QString &extension) const
{
    // Template: <prefix>[_<camera model>][_SN<serial>]_<date>_<time>.<ext>
    // Missing model/serial parts are simply omitted (no empty placeholder).
    auto sanitize = [](const QString &value) -> QString {
        QString text = value.trimmed();
        text.replace(QRegularExpression("[^A-Za-z0-9._-]+"), "_");
        text.remove(QRegularExpression("^_+|_+$"));
        return text;
    };

    QString name = prefix;

    const QString model = sanitize(ui->cameraModelField->text());
    if (!model.isEmpty())
        name += "_" + model;

    const QString serial = sanitize(ui->serialNumberField->text());
    if (!serial.isEmpty())
        name += "_SN" + serial;

    name += "_" + AppDateTime::fileTimestamp();

    return name + "." + extension;
}

QString MainWindow::sessionDialogDirectory() const
{
    QString dir = m_settings.value("lastSessionDirectory").toString();
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return dir;
}

void MainWindow::addToRecentSessionFiles(const QString &filePath)
{
    const QString canonical = QDir::toNativeSeparators(QFileInfo(filePath).absoluteFilePath());

    QStringList recent = m_settings.value("recentSessionFiles").toStringList();
    // Remove duplicates (paths are compared case-insensitively)
    for (int i = recent.size() - 1; i >= 0; --i) {
        if (recent[i].compare(canonical, Qt::CaseInsensitive) == 0)
            recent.removeAt(i);
    }
    recent.prepend(canonical);
    while (recent.size() > MAX_RECENT_SESSIONS)
        recent.removeLast();

    m_settings.setValue("recentSessionFiles", recent);
    updateRecentSessionsMenu();
}

void MainWindow::updateRecentSessionsMenu()
{
    ui->menuRecentSessions->clear();

    const QStringList recent = m_settings.value("recentSessionFiles").toStringList();
    if (recent.isEmpty()) {
        QAction *emptyAction = ui->menuRecentSessions->addAction("(No Recent Sessions)");
        emptyAction->setEnabled(false);
        return;
    }

    int index = 1;
    for (const QString &path : recent) {
        QAction *action = ui->menuRecentSessions->addAction(
            QString("&%1 %2").arg(index++).arg(QFileInfo(path).fileName()));
        action->setToolTip(path);
        action->setStatusTip(path);
        connect(action, &QAction::triggered, this, [this, path]() { openRecentSession(path); });
    }

    ui->menuRecentSessions->addSeparator();
    QAction *clearAction = ui->menuRecentSessions->addAction("Clear Recent Sessions");
    clearAction->setIcon(QIcon::fromTheme("edit-clear"));
    connect(clearAction, &QAction::triggered, this, [this]() {
        m_settings.remove("recentSessionFiles");
        updateRecentSessionsMenu();
    });
}

void MainWindow::openRecentSession(const QString &filePath)
{
    if (!QFileInfo::exists(filePath)) {
        QMessageBox::warning(this, "Open Session",
            QString("The session file no longer exists:\n%1\n\nIt will be removed from the recent list.").arg(filePath));
        QStringList recent = m_settings.value("recentSessionFiles").toStringList();
        recent.removeAll(filePath);
        m_settings.setValue("recentSessionFiles", recent);
        updateRecentSessionsMenu();
        return;
    }

    if (!maybeSaveSession())
        return;

    if (restoreSessionFromFile(filePath)) {
        m_currentSessionFilePath = filePath;
        addToRecentSessionFiles(filePath); // Bump to the top of the list
        setSessionDirty(false);
    }
}

void MainWindow::onOpenSessionTriggered()
{
    if (!maybeSaveSession())
        return;

    QString fileName = QFileDialog::getOpenFileName(this, "Open Session", sessionDialogDirectory(), "ST-2 Session Files (*.stapp);;All Files (*)");
    if (fileName.isEmpty())
        return;

    if (restoreSessionFromFile(fileName)) {
        m_currentSessionFilePath = fileName;
        m_settings.setValue("lastSessionDirectory", QFileInfo(fileName).absolutePath());
        addToRecentSessionFiles(fileName);
        setSessionDirty(false);
    }
}

bool MainWindow::restoreSessionFromFile(const QString &fileName)
{
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Error", QString("Cannot open session file:\n%1").arg(fileName));
        return false;
    }

    QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();

    if (!doc.isObject()) {
        QMessageBox::warning(this, "Error", "Invalid session file format.");
        return false;
    }

    QJsonObject session = doc.object();

    const QString measuredAt = session.value("measuredAt").toString();
    m_sessionMeasuredAt = QDateTime::fromString(measuredAt, Qt::ISODateWithMs);
    if (!m_sessionMeasuredAt.isValid())
        m_sessionMeasuredAt = QDateTime::fromString(measuredAt, Qt::ISODate);
    m_sessionDeviceName = session.value("deviceName").toString();
    m_sessionDeviceSerial = session.value("deviceSerial").toString();
    m_sessionFirmware = session.value("firmware").toString();
    m_sessionHardware = session.value("hardware").toString();

    // Abort an ongoing measurement, if any - the table is about to be rebuilt
    if (m_currentMeasurementRow >= 0) {
        m_serialController.abortOperation();
        finalizeMeasurement(true);
    }
    m_sessionMeasurementsActive = false;

    // Restore report data
    ui->cameraModelField->setText(session["cameraModel"].toString());
    ui->serialNumberField->setText(session["serialNumber"].toString());
    ui->frameSizeComboBox->setCurrentIndex(session["frameSizeIndex"].toInt(0));
    ui->shutterTypeComboBox->setCurrentIndex(session["shutterTypeIndex"].toInt(0));
    ui->runsPerSpeedComboBox->setCurrentIndex(session["runsPerSpeedIndex"].toInt(2)); // Fallback: 3 runs per speed
    // Status rules: new sessions store per-range rules; older ones store a single
    // Warn/Fail pair in EV that was applied to every speed.
    if (session.contains("statusRules")) {
        applyStatusRulesFromJson(session["statusRules"].toArray());
    } else {
        // Older session files store "acceptanceThresholdIndex" (Warn only) or
        // warnThresholdIndex/failThresholdIndex.
        const int legacyWarnIndex = session["acceptanceThresholdIndex"].toInt(1);
        const int warnIndex = session["warnThresholdIndex"].toInt(legacyWarnIndex);
        const int failIndex = session["failThresholdIndex"].toInt(warnIndex + 1);
        applyLegacyThresholds(warnIndex, failIndex);
    }
    ui->notesTextEdit->setPlainText(session["notes"].toString());

    // Restore speed series selection
    QStringList speeds;
    bool customSeriesFound = false;

    if (session.contains("speedSeriesName"))
    {
        // Custom series - find by name and speeds
        QString seriesName = session["speedSeriesName"].toString();
        QString seriesSpeeds = session["speedSeriesSpeeds"].toString();

        QJsonArray customSeries = loadCustomSeries();
        bool exactMatch = false;
        int matchIndex = -1;

        for (int i = 0; i < customSeries.size(); ++i)
        {
            QJsonObject obj = customSeries[i].toObject();
            if (obj["name"].toString() == seriesName)
            {
                if (obj["speeds"].toString() == seriesSpeeds)
                {
                    // Exact match found
                    exactMatch = true;
                    matchIndex = i;
                    break;
                }
                else if (matchIndex < 0)
                {
                    // Name match but different speeds - remember for fallback
                    matchIndex = i;
                }
            }
        }

        if (exactMatch)
        {
            // Exact match - select it
            int comboIndex = 2 + matchIndex; // 0=Old, 1=ISO, 2+=custom
            if (comboIndex < ui->speedSeriesComboBox->count())
            {
                ui->speedSeriesComboBox->setCurrentIndex(comboIndex);
                m_previousSpeedSeriesIndex = comboIndex;
                customSeriesFound = true;
            }
        }
        else
        {
            // No exact match — add temporary custom series without removing existing one
            saveCustomSeries(seriesName, seriesSpeeds, true);

            // Find the newly added series in the combo box (last one with this name)
            for (int i = ui->speedSeriesComboBox->count() - 1; i >= 0; --i)
            {
                if (ui->speedSeriesComboBox->itemText(i) == seriesName)
                {
                    ui->speedSeriesComboBox->setCurrentIndex(i);
                    m_previousSpeedSeriesIndex = i;
                    customSeriesFound = true;
                    break;
                }
            }
        }
    }
    else
    {
        // Standard built-in series - use index
        int speedSeriesIndex = session["speedSeriesIndex"].toInt(0);
        if (speedSeriesIndex >= 0 && speedSeriesIndex < ui->speedSeriesComboBox->count())
        {
            ui->speedSeriesComboBox->setCurrentIndex(speedSeriesIndex);
            m_previousSpeedSeriesIndex = speedSeriesIndex;
            customSeriesFound = true;
        }
    }

    if (!customSeriesFound)
    {
        QMessageBox::warning(this, "Warning", "Could not restore speed series. Using 'Old Style'.");
        ui->speedSeriesComboBox->setCurrentIndex(0);
        m_previousSpeedSeriesIndex = 0;
    }

    // Trigger table update for the selected series
    onSpeedSeriesComboBoxActivated(ui->speedSeriesComboBox->currentIndex());

    // Now get the speeds from the table that was just built
    int rowCount = ui->speedsTableWidget->rowCount();
    for (int i = 0; i < rowCount; ++i)
    {
        speeds.append(ui->speedsTableWidget->item(i, 0)->text());
    }

    // Restore the per-row "Measure" selection (older session files have no such
    // field - in that case every speed stays selected)
    const QJsonArray rowMeasureFlags = session["rowMeasureFlags"].toArray();
    for (int i = 0; i < rowCount && i < rowMeasureFlags.size(); ++i)
    {
        QCheckBox *checkBox = rowMeasureCheckBox(i);
        if (!checkBox)
            continue;
        QSignalBlocker blocker(checkBox);
        checkBox->setChecked(rowMeasureFlags[i].toBool(true));
    }
    for (int i = 0; i < rowCount; ++i)
        updateRowMeasureAppearance(i);

    // Restore measurements data (recompute avg/dev/status from runs)
    QJsonArray rowsDataArray = session["rowsData"].toArray();
    for (const QJsonValue &v : rowsDataArray) {
        QJsonObject rowObj = v.toObject();
        int rowIndex = rowObj["rowIndex"].toInt();

        if (rowIndex < 0 || rowIndex >= speeds.size()) continue;

        // Ensure m_rowsData is large enough
        if (m_rowsData.size() <= rowIndex) {
            m_rowsData.resize(rowIndex + 1);
        }

        RowData &rowData = m_rowsData[rowIndex];

        // Load runs
        QJsonArray runsArray = rowObj["runs"].toArray();
        for (const QJsonValue &rv : runsArray) {
            QJsonObject runObj = rv.toObject();
            MeasurementRun run;
            run.sensor0Time = runObj["sensor0Time"].toDouble();
            run.sensor1Time = runObj["sensor1Time"].toDouble();
            run.curtain1spanAtime = runObj["curtain1spanAtime"].toDouble();
            run.curtain1spanAspeed = runObj["curtain1spanAspeed"].toDouble();
            run.curtain2spanAtime = runObj["curtain2spanAtime"].toDouble();
            run.curtain2spanAspeed = runObj["curtain2spanAspeed"].toDouble();
            run.slitWidthSensor0 = runObj["slitWidthSensor0"].toDouble();
            run.slitWidthSensor1 = runObj["slitWidthSensor1"].toDouble();
            run.slitWidthAverage = runObj["slitWidthAverage"].toDouble();
            rowData.runs.append(run);
            m_rowMeasurements[rowIndex].append(run);
        }

        if (rowData.runs.isEmpty())
            continue;

        // Recompute avg0, avg1, avg from the valid sensor values
        const SensorTimeAverages averages = averageSensorTimes(rowData.runs);
        rowData.avg0 = averages.avg0;
        rowData.avg1 = averages.avg1;
        rowData.avg = averages.avg;

        // Recompute devEV and status from speed text
        QString speedStr = speeds[rowIndex];
        double targetTimeMs = 0.0;
        if (speedStr.contains('/'))
        {
            QStringList parts = speedStr.split('/');
            if (parts.size() == 2 && parts[1].toDouble() != 0)
            {
                targetTimeMs = 1000.0 * parts[0].toDouble() / parts[1].toDouble();
            }
        }
        else
        {
            targetTimeMs = 1000.0 * speedStr.toDouble();
        }

        if (targetTimeMs > 0.0 && rowData.avg > 0.0)
        {
            rowData.devEV = std::log2(rowData.avg / targetTimeMs);
            applyStatusToRow(rowIndex, statusForRow(rowIndex));
        }

        // Update table display
        const int expectedRuns = qMax(1, ui->runsPerSpeedComboBox->currentText().toInt());
        ui->speedsTableWidget->item(rowIndex, 1)->setText(formatSpeed(rowData.avg0));
        ui->speedsTableWidget->item(rowIndex, 2)->setText(formatSpeed(rowData.avg1));
        ui->speedsTableWidget->item(rowIndex, 3)->setText(formatSpeed(rowData.avg));
        ui->speedsTableWidget->item(rowIndex, TableColumn::Deviation)->setText(QString::number(rowData.devEV, 'f', 2));
        ui->speedsTableWidget->item(rowIndex, TableColumn::Progress)
            ->setText(QString("%1/%2").arg(rowData.runs.size()).arg(expectedRuns));
        updateRowConsistency(rowIndex);
    }

    // Restored session is considered saved state (the caller resets the dirty flag)
    updateParameterLocks();

    statusBar()->showMessage(QString("Session restored from: %1").arg(QDir::toNativeSeparators(fileName)), 5000);
    return true;
}

void MainWindow::onExitTriggered()
{
    // Trigger window close, which will run the closeEvent handling
    close();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_settings.setValue("mainWindowGeometry", saveGeometry());
    m_settings.setValue("mainSplitterState", ui->splitter->saveState());
    if (m_speedsHeader->isUserAdjusted()) {
        QVariantList columnWidths;
        for (int width : m_speedsHeader->dataColumnWidths())
            columnWidths.append(width);
        m_settings.setValue("speedsTableColumnWidths", columnWidths);
    }
    m_settings.sync();

    if (maybeSaveSession())
        event->accept();
    else
        event->ignore();
}

void MainWindow::cleanupTemporaryCustomSeries()
{
    QJsonArray customSeries = loadCustomSeries();
    bool changed = false;

    for (int i = customSeries.size() - 1; i >= 0; --i)
    {
        QJsonObject obj = customSeries[i].toObject();
        if (obj["temporary"].toBool(false))
        {
            customSeries.removeAt(i);
            changed = true;
        }
    }

    if (changed)
    {
        m_settings.setValue("customSpeedSeriesJson", QString::fromUtf8(QJsonDocument(customSeries).toJson(QJsonDocument::Compact)));
    }

    // Clear old-style temporary list for backwards compatibility
    m_settings.remove("temporaryCustomSeries");
}

void MainWindow::onAboutTriggered()
{
    QMessageBox::about(this, QString("About Shutter Tester App v%1").arg(APP_VERSION),
        QString(
            "<h3>Shutter Tester ST-2 App v%1</h3>"
            "<p>A desktop application for the ST-2 shutter speed tester &mdash; "
            "designed for measuring and calibrating film camera shutters.</p>"
            "<p>Copyright &copy; 2026 Alexander Litvinov</p>"
            "<hr>"
            "<p><b>License</b></p>"
            "<p>This program is free software: you can redistribute it and/or modify "
            "it under the terms of the <b>GNU General Public License v3.0</b> "
            "as published by the Free Software Foundation.</p>"
            "<p>This program is distributed in the hope that it will be useful, "
            "but <b>WITHOUT ANY WARRANTY</b>; without even the implied warranty of "
            "<b>MERCHANTABILITY</b> or <b>FITNESS FOR A PARTICULAR PURPOSE</b>. See the "
            "<a href='https://www.gnu.org/licenses/gpl-3.0.html'>GNU GPLv3</a> for more details.</p>"
            "<p>Source code: <a href='https://github.com/Alexander077/Shutter-Tester-ST-2'>GitHub</a></p>"
            "<hr>"
            "<p><b>Qt Framework Attribution</b></p>"
            "<p>This application uses the <a href='https://www.qt.io'>Qt framework</a>. "
            "Core and GUI modules are licensed under the LGPLv3, while the Qt Charts module is licensed under the GPLv3.</p>"
            "<p>Copyright &copy; The Qt Company Ltd and other licensors.<br>"
            "Qt source code is available at <a href='https://code.qt.io'>code.qt.io</a>.</p>"
             "<hr>"
             "<p><b>Icons</b></p>"
             "<p>Uicons by <a href='https://www.flaticon.com/uicons'>Flaticon</a></p>"
         ).arg(APP_VERSION)
    );
}
