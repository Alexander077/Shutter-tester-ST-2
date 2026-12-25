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
#include "ReportChartStyle.h"

#include <QtCharts/QChart>
#include <QtCharts/QLineSeries>
#include <QtCharts/QScatterSeries>
#include <QtCharts/QValueAxis>
#include <QFont>
#include <QPen>
#include <QColor>
#include <QBrush>
#include <QMargins>

#include <algorithm>
#include <cmath>

namespace {

// Reads a double from a JSON object, keeping the provided default when the key
// is absent or not a number.
double doubleValue(const QJsonObject &obj, const QString &key, double fallback)
{
    if (!obj.contains(key))
        return fallback;
    const QJsonValue value = obj.value(key);
    return value.isDouble() ? value.toDouble() : fallback;
}

// Reads a color string from a JSON object (falls back when absent/empty).
QString stringValue(const QJsonObject &obj, const QString &key, const QString &fallback)
{
    const QString value = obj.value(key).toString();
    return value.isEmpty() ? fallback : value;
}

} // namespace

ChartStyle ReportChartStyle::fromProfile(const QJsonObject &profile)
{
    ChartStyle style;
    // Font family is shared with the rest of the report (defined in "colors").
    const QString fontFamily = profile.value("colors").toObject()
                                   .value("FONT_FAMILY").toString();
    if (!fontFamily.isEmpty())
        style.fontFamily = fontFamily;

    const QJsonObject chart = profile.value("chart").toObject();
    if (chart.isEmpty())
        return style;

    style.titleColor = stringValue(chart, "TITLE_FONT_COLOR", style.titleColor);
    style.titleFontSize = doubleValue(chart, "TITLE_FONT_SIZE", style.titleFontSize);
    style.axisTitleColor = stringValue(chart, "AXIS_TITLE_FONT_COLOR", style.axisTitleColor);
    style.axisTitleFontSize = doubleValue(chart, "AXIS_TITLE_FONT_SIZE", style.axisTitleFontSize);
    style.axisLabelColor = stringValue(chart, "AXIS_LABEL_FONT_COLOR", style.axisLabelColor);
    style.axisLabelFontSize = doubleValue(chart, "AXIS_LABEL_FONT_SIZE", style.axisLabelFontSize);
    style.axisLineColor = stringValue(chart, "AXIS_LINE_COLOR", style.axisLineColor);
    style.backgroundColor = stringValue(chart, "BACKGROUND_COLOR", style.backgroundColor);
    style.pointLabelColor = stringValue(chart, "POINT_LABEL_FONT_COLOR", style.pointLabelColor);
    style.pointLabelFontSize = doubleValue(chart, "POINT_LABEL_FONT_SIZE", style.pointLabelFontSize);
    style.pointColor = stringValue(chart, "POINT_COLOR", style.pointColor);
    style.pointSize = doubleValue(chart, "POINT_SIZE", style.pointSize);
    style.lineColor = stringValue(chart, "LINE_COLOR", style.lineColor);
    style.lineWidth = doubleValue(chart, "LINE_WIDTH", style.lineWidth);

    const int perRow = chart.value("CHARTS_PER_ROW").toInt(style.chartsPerRow);
    style.chartsPerRow = qBound(1, perRow, 4);

    return style;
}

QChart *buildParamChart(const QVector<double> &values, const QString &yAxisTitle,
                        const ChartStyle &style, double sizeScale, const QString &title,
                        int decimals, double forcedYMin, double forcedYMax)
{
    if (values.size() <= 2)
        return nullptr;

    double minVal = *std::min_element(values.constBegin(), values.constEnd());
    double maxVal = *std::max_element(values.constBegin(), values.constEnd());
    // Paired charts pass the combined bounds of both series so their axes match.
    if (std::isfinite(forcedYMin))
        minVal = forcedYMin;
    if (std::isfinite(forcedYMax))
        maxVal = forcedYMax;

    // Display rounding: sensor exposure times use 3 decimals, other parameters 2.
    const double roundingScale = (decimals == 3) ? 1000.0 : 100.0;
    auto roundValue = [roundingScale](double v) { return std::round(v * roundingScale) / roundingScale; };

    const QColor lineColor(style.lineColor);
    const QColor pointColor(style.pointColor);
    const QColor axisTextColor(style.axisLabelColor);
    const QColor axisTitleColor(style.axisTitleColor);
    const QColor axisColor(style.axisLineColor);

    // Line without visible markers. A separate scatter series draws the data
    // points so their color/size can be styled independently of the line.
    QLineSeries *line = new QLineSeries();
    for (int i = 0; i < values.size(); ++i)
        line->append(i + 1, roundValue(values[i]));
    line->setPointsVisible(false);

    QPen linePen(lineColor);
    linePen.setWidthF(style.lineWidth * sizeScale);
    line->setPen(linePen);

    // Data point markers
    QScatterSeries *points = new QScatterSeries();
    for (int i = 0; i < values.size(); ++i)
        points->append(i + 1, roundValue(values[i]));
    points->setColor(pointColor);
    points->setBorderColor(pointColor);
    points->setMarkerSize(style.pointSize * sizeScale);
    // Value labels are drawn on the visible scatter series
    points->setPointLabelsVisible(true);
    points->setPointLabelsFormat("@yPoint");
    points->setPointLabelsClipping(false);
    points->setPointLabelsColor(QColor(style.pointLabelColor));

    QFont pointLabelFont;
    pointLabelFont.setFamily(style.fontFamily);
    pointLabelFont.setPointSizeF(style.pointLabelFontSize * sizeScale);
    points->setPointLabelsFont(pointLabelFont);

    QChart *chart = new QChart();
    chart->addSeries(line);
    chart->addSeries(points);
    chart->legend()->hide();
    chart->setMargins(QMargins(6, 6, 6, 6));
    // Outer background stays white; the configurable background colors the plot area.
    chart->setBackgroundBrush(Qt::white);
    chart->setBackgroundPen(Qt::NoPen);
    chart->setPlotAreaBackgroundVisible(true);
    chart->setPlotAreaBackgroundBrush(QColor(style.backgroundColor));
    chart->setPlotAreaBackgroundPen(Qt::NoPen);

    // Chart title is drawn inside the chart image so the title and the chart can
    // never end up on different pages of the report.
    if (!title.isEmpty()) {
        chart->setTitle(title);
        QFont titleFont;
        titleFont.setFamily(style.fontFamily);
        titleFont.setPointSizeF(style.titleFontSize * sizeScale);
        titleFont.setBold(true);
        chart->setTitleFont(titleFont);
        chart->setTitleBrush(QColor(style.titleColor));
    }

    QFont axisTitleFont;
    axisTitleFont.setFamily(style.fontFamily);
    axisTitleFont.setPointSizeF(style.axisTitleFontSize * sizeScale);

    QFont axisLabelFont;
    axisLabelFont.setFamily(style.fontFamily);
    axisLabelFont.setPointSizeF(style.axisLabelFontSize * sizeScale);

    QValueAxis *axisX = new QValueAxis();
    axisX->setTitleText("Run #");
    // Whole-number bounds keep the ticks aligned with the data points (1, 2, 3, ...).
    axisX->setRange(0, values.size() + 1);
    axisX->setTickCount(values.size() + 2);
    axisX->setLabelFormat("%.0f");
    axisX->setTitleFont(axisTitleFont);
    axisX->setTitleBrush(axisTitleColor);
    axisX->setLabelsFont(axisLabelFont);
    axisX->setLabelsBrush(axisTextColor);
    axisX->setLinePenColor(axisColor);
    axisX->setGridLineColor(axisColor);
    chart->addAxis(axisX, Qt::AlignBottom);
    line->attachAxis(axisX);
    points->attachAxis(axisX);

    QValueAxis *axisY = new QValueAxis();
    axisY->setTitleText(yAxisTitle);
    double yRange = maxVal - minVal;
    double yPadding = yRange * 0.25;
    if (yPadding < 0.01) yPadding = maxVal * 0.25;
    if (yPadding < 0.01) yPadding = 1.0;
    axisY->setRange(minVal - yPadding, maxVal + yPadding);
    axisY->setLabelFormat(decimals == 3 ? "%.3f" : "%.2f");
    axisY->setTitleFont(axisTitleFont);
    axisY->setTitleBrush(axisTitleColor);
    axisY->setLabelsFont(axisLabelFont);
    axisY->setLabelsBrush(axisTextColor);
    axisY->setLinePenColor(axisColor);
    axisY->setGridLineColor(axisColor);
    chart->addAxis(axisY, Qt::AlignLeft);
    line->attachAxis(axisY);
    points->attachAxis(axisY);

    return chart;
}

