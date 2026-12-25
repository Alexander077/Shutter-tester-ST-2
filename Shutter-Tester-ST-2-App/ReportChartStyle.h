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

#include <QString>
#include <QJsonObject>
#include <QVector>
#include <QtGlobal>

class QChart;

// Visual settings for the measurement charts embedded into reports.
// Stored per report style profile in a nested "chart" JSON object so every
// profile can carry its own chart look. Shared by the report generator
// (mainwindow.cpp) and the report style editor dialog (ReportSettingsDialog).
struct ChartStyle {
    QString fontFamily = QStringLiteral("Arial");
    // Chart title caption (drawn as HTML above the chart in the report)
    QString titleColor = QStringLiteral("#1a1a1e");
    double titleFontSize = 7.5;
    // Axis titles ("Run #" / unit)
    QString axisTitleColor = QStringLiteral("#1a1a1e");
    double axisTitleFontSize = 7.0;
    // Axis value labels (tick numbers)
    QString axisLabelColor = QStringLiteral("#1a1a1e");
    double axisLabelFontSize = 7.0;
    // Axis lines and grid
    QString axisLineColor = QStringLiteral("#777770");
    // Background of the chart plot area
    QString backgroundColor = QStringLiteral("#faf8f4");
    // Value labels drawn next to the data points
    QString pointLabelColor = QStringLiteral("#1a1a1e");
    double pointLabelFontSize = 7.0;
    // Data point markers
    QString pointColor = QStringLiteral("#c8a96e");
    double pointSize = 5.0;
    // Line connecting the data points
    QString lineColor = QStringLiteral("#c8a96e");
    double lineWidth = 1.6;
    // How many charts are placed side by side in the report
    int chartsPerRow = 2;
};

namespace ReportChartStyle {

// ---------------------------------------------------------------------------
// GLOBAL CHART SIZE MULTIPLIER
// ---------------------------------------------------------------------------
// Value by which EVERY chart size (font sizes, point marker size and line
// width) is multiplied when the chart is rasterized for the report. The report
// renders charts at a higher pixel resolution and then scales the image down to
// the page, which shrinks the text and markers. Multiplying all sizes by the
// same factor makes the charts on the exported/printed page look exactly like
// the preview in the Report Settings dialog.
//
// Increase this value to make the charts significantly bigger on the page;
// it should normally equal the report's chart supersampling factor (see
// buildChartsSectionHtml() in mainwindow.cpp, currently 3x).
constexpr double kChartSizeMultiplier = 2.5;
// ---------------------------------------------------------------------------

// Reads the nested "chart" object of a report style profile. Any missing key
// falls back to the default value, so old profiles without a "chart" object
// keep the previous (hard-coded) appearance.
ChartStyle fromProfile(const QJsonObject &profile);

} // namespace ReportChartStyle

// Builds a styled line chart (run index vs. value). Returns nullptr when there
// are not enough values to draw a meaningful line (fewer than three).
// sizeScale multiplies every size (fonts, markers, line width); the report
// passes kChartSizeMultiplier, the editor preview uses the default 1.0.
// When title is not empty it is drawn inside the chart (so the title and the
// chart itself can never be split across pages in the report).
// forcedYMin/forcedYMax replace the data-derived Y bounds (the same padding is
// still applied on top), so paired report charts can share one Y scale.
QChart *buildParamChart(const QVector<double> &values, const QString &yAxisTitle,
                        const ChartStyle &style,
                        double sizeScale = 1.0,
                        const QString &title = QString(),
                        int decimals = 2,
                        double forcedYMin = qQNaN(),
                        double forcedYMax = qQNaN());
