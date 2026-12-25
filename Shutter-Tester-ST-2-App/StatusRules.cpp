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
#include "StatusRules.h"

#include <QJsonObject>
#include <cmath>

namespace StatusRules {

const char* const kRangeTitles[kRangeCount] = {
    "1/15 s and slower",
    "Medium Speeds (faster than 1/15 s, up to 1/250 s)",
    "Fast Speeds (faster than 1/250 s, up to 1/1000 s)",
    "Ultra-Fast Speeds (faster than 1/1000 s)"
};

const char* const kRangeShortTitles[kRangeCount] = {
    "spd ≤ 1/15",
    "spd > 1/15 up to 1/250",
    "spd > 1/250 up to 1/1000",
    "spd > 1/1000"
};

// Legacy threshold steps - only used to migrate session files saved before
// per-range status rules were introduced.
namespace {
const double kLegacyThresholdSteps[] = {0.05, 0.1, 0.2, 0.5, 1.0};
const int kLegacyThresholdCount = sizeof(kLegacyThresholdSteps) / sizeof(kLegacyThresholdSteps[0]);
const int kLegacyDoNotUseIndex = kLegacyThresholdCount - 1;
}

QString conditionLabel(StatusCondition condition)
{
    switch (condition) {
    case StatusCondition::Deviation: return QStringLiteral("Dev.");
    case StatusCondition::CvPercent: return QStringLiteral("CV (%)");
    case StatusCondition::CvEv: return QStringLiteral("CV (EV)");
    case StatusCondition::SpreadEv: return QStringLiteral("Spread (EV)");
    }
    return QString();
}

QStringList presetLabels(StatusCondition condition)
{
    switch (condition) {
    case StatusCondition::Deviation:
        return {"0.1 EV", "0.2 EV", "0.33 EV", "0.5 EV", "0.7 EV", "1 EV", "1.5 EV", "2 EV"};
    case StatusCondition::CvPercent:
        return {"1%", "2%", "3%", "4%", "5%", "7%", "10%", "15%", "20%", "25%", "50%", "100%"};
    case StatusCondition::CvEv:
    case StatusCondition::SpreadEv:
        return {"0.1 EV", "0.2 EV", "0.33 EV", "0.5 EV", "0.7 EV", "1 EV", "1.5 EV", "2 EV", "3 EV", "5 EV"};
    }
    return {};
}

// WARN cannot use the highest preset - FAIL must stay above it.
QStringList warnPresetLabels(StatusCondition condition)
{
    const QStringList presets = presetLabels(condition);
    return presets.mid(0, qMax(0, presets.size() - 1));
}

void defaultValue(StatusCondition condition, double &warn, double &fail)
{
    switch (condition) {
    case StatusCondition::CvPercent:
        warn = 7.0;
        fail = 15.0;
        return;
    case StatusCondition::Deviation:
    case StatusCondition::CvEv:
    case StatusCondition::SpreadEv:
        warn = 0.1;
        fail = 0.2;
        return;
    }
    warn = 7.0;
    fail = 15.0;
}

QString valueText(StatusCondition condition, double value)
{
    QString number = QString::number(value, 'f', 3);
    while (number.endsWith('0'))
        number.chop(1);
    if (number.endsWith('.'))
        number.chop(1);
    return number + (condition == StatusCondition::CvPercent ? QStringLiteral("%")
                                                             : QStringLiteral(" EV"));
}

// Accepts an optional matching unit suffix and a decimal comma.
bool parseValue(StatusCondition condition, const QString &text, double &value)
{
    QString t = text.trimmed();
    if (t.isEmpty())
        return false;

    t.replace(',', '.');
    const QString expectedUnit = (condition == StatusCondition::CvPercent)
        ? QStringLiteral("%") : QStringLiteral("EV");
    const QString otherUnit = (condition == StatusCondition::CvPercent)
        ? QStringLiteral("EV") : QStringLiteral("%");
    if (t.endsWith(otherUnit, Qt::CaseInsensitive))
        return false;
    if (t.endsWith(expectedUnit, Qt::CaseInsensitive)) {
        t.chop(expectedUnit.size());
        t = t.trimmed();
    }

    bool ok = false;
    const double parsed = t.toDouble(&ok);
    if (!ok || !std::isfinite(parsed) || parsed <= 0.0)
        return false;
    value = parsed;
    return true;
}

namespace {
bool speedLabelToSeconds(const QString &label, double &seconds)
{
    const QString text = label.trimmed();
    if (text.contains('/')) {
        const QStringList parts = text.split('/');
        if (parts.size() != 2)
            return false;
        bool okNum = false;
        bool okDen = false;
        const double num = parts[0].toDouble(&okNum);
        const double den = parts[1].toDouble(&okDen);
        if (!okNum || !okDen || num <= 0.0 || den <= 0.0)
            return false;
        seconds = num / den;
        return true;
    }

    bool ok = false;
    const double value = text.toDouble(&ok);
    if (!ok || value <= 0.0)
        return false;
    seconds = value;
    return true;
}
}

// 0: 1/15 s and slower, 1: medium, 2: fast, 3: ultra-fast. -1 if unparsable.
int rangeIndexForSpeed(const QString &speedLabel)
{
    double seconds = 0.0;
    if (!speedLabelToSeconds(speedLabel, seconds))
        return -1;
    if (seconds >= 1.0 / 15.0)
        return 0;
    if (seconds >= 1.0 / 250.0)
        return 1;
    if (seconds >= 1.0 / 1000.0)
        return 2;
    return 3;
}

QString summaryHtml(const QVector<StatusRule> &rules)
{
    QStringList lines;
    for (int i = 0; i < rules.size() && i < kRangeCount; ++i) {
        const StatusRule &rule = rules[i];
        lines << QString("%1: %2 WARN %3 / FAIL %4")
                     .arg(QString::fromUtf8(kRangeShortTitles[i]),
                          conditionLabel(rule.condition),
                          valueText(rule.condition, rule.warn),
                          valueText(rule.condition, rule.fail))
                     .toHtmlEscaped();
    }
    return lines.join(QStringLiteral("<br>"));
}

QString summaryText(const QVector<StatusRule> &rules)
{
    QStringList lines;
    for (int i = 0; i < rules.size() && i < kRangeCount; ++i) {
        const StatusRule &rule = rules[i];
        lines << QString("%1: %2 WARN %3 / FAIL %4")
                     .arg(QString::fromUtf8(kRangeShortTitles[i]),
                          conditionLabel(rule.condition),
                          valueText(rule.condition, rule.warn),
                          valueText(rule.condition, rule.fail));
    }
    return lines.join(QStringLiteral("\n"));
}

QString summaryTableHtml(const QVector<StatusRule> &rules)
{
    // Two columns so the rule text of every range starts at the same offset;
    // padding between rows keeps the lines readable in the narrow side panel.
    QString html = QStringLiteral("<table cellspacing=\"0\" cellpadding=\"0\">");
    for (int i = 0; i < rules.size() && i < kRangeCount; ++i) {
        const StatusRule &rule = rules[i];
        html += QStringLiteral(
                    "<tr>"
                    "<td style=\"padding: 0 8px 6px 0; vertical-align: top;\">%1:</td>"
                    "<td style=\"padding: 0 0 6px 0; vertical-align: top;\">%2 WARN %3 / FAIL %4</td>"
                    "</tr>")
                    .arg(QString::fromUtf8(kRangeShortTitles[i]).toHtmlEscaped(),
                         conditionLabel(rule.condition).toHtmlEscaped(),
                         valueText(rule.condition, rule.warn).toHtmlEscaped(),
                         valueText(rule.condition, rule.fail).toHtmlEscaped());
    }
    html += QStringLiteral("</table>");
    return html;
}

QJsonArray toJson(const QVector<StatusRule> &rules)
{
    QJsonArray result;
    for (const StatusRule &rule : rules) {
        QJsonObject obj;
        obj["condition"] = static_cast<int>(rule.condition);
        obj["warn"] = rule.warn;
        obj["fail"] = rule.fail;
        result.append(obj);
    }
    return result;
}

QVector<StatusRule> defaultRules()
{
    QVector<StatusRule> rules;
    rules.reserve(kRangeCount);
    for (int i = 0; i < kRangeCount; ++i) {
        StatusRule rule;
        defaultValue(rule.condition, rule.warn, rule.fail);
        rules.append(rule);
    }
    return rules;
}

QVector<StatusRule> fromJson(const QJsonArray &rules)
{
    QVector<StatusRule> result = defaultRules();
    for (int i = 0; i < rules.size() && i < kRangeCount; ++i) {
        const QJsonObject obj = rules.at(i).toObject();

        StatusRule rule;
        const int conditionIndex = obj.value("condition")
            .toInt(static_cast<int>(StatusCondition::CvPercent));
        if (conditionIndex >= 0 && conditionIndex <= static_cast<int>(StatusCondition::SpreadEv))
            rule.condition = static_cast<StatusCondition>(conditionIndex);

        rule.warn = obj.value("warn").toDouble(0.0);
        rule.fail = obj.value("fail").toDouble(0.0);

        const bool valid = std::isfinite(rule.warn) && std::isfinite(rule.fail)
                           && rule.warn > 0.0 && rule.fail > 0.0 && rule.warn <= rule.fail;
        if (!valid)
            defaultValue(rule.condition, rule.warn, rule.fail);

        result[i] = rule;
    }
    return result;
}

QVector<StatusRule> legacyRules(int warnIndex, int failIndex)
{
    warnIndex = qBound(0, warnIndex, kLegacyDoNotUseIndex);
    failIndex = qBound(0, failIndex, kLegacyThresholdCount - 1);

    double warn = kLegacyThresholdSteps[warnIndex];
    double fail = kLegacyThresholdSteps[failIndex];
    if (warnIndex == kLegacyDoNotUseIndex) {
        warn = fail; // Legacy "Do Not Use": no WARN zone (PASS or FAIL only)
    } else if (warn >= fail) {
        if (warnIndex + 1 < kLegacyThresholdCount)
            fail = kLegacyThresholdSteps[warnIndex + 1];
        if (warn >= fail && failIndex > 0)
            warn = kLegacyThresholdSteps[failIndex - 1];
    }

    QVector<StatusRule> rules;
    rules.reserve(kRangeCount);
    for (int i = 0; i < kRangeCount; ++i) {
        StatusRule rule;
        rule.condition = StatusCondition::Deviation;
        rule.warn = warn;
        rule.fail = fail;
        rules.append(rule);
    }
    return rules;
}

} // namespace StatusRules
