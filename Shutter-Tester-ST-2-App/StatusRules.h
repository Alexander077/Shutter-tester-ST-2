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

#include <QJsonArray>
#include <QString>
#include <QStringList>
#include <QVector>

enum class StatusCondition {
    Deviation = 0,
    CvPercent,
    CvEv,
    SpreadEv
};

struct StatusRule {
    StatusCondition condition = StatusCondition::CvPercent;
    double warn = 7.0;
    double fail = 15.0;
};

namespace StatusRules {

constexpr int kRangeCount = 4;

extern const char* const kRangeTitles[kRangeCount];
extern const char* const kRangeShortTitles[kRangeCount];

QString conditionLabel(StatusCondition condition);
QStringList presetLabels(StatusCondition condition);
QStringList warnPresetLabels(StatusCondition condition);
void defaultValue(StatusCondition condition, double &warn, double &fail);
QString valueText(StatusCondition condition, double value);
bool parseValue(StatusCondition condition, const QString &text, double &value);
int rangeIndexForSpeed(const QString &speedLabel);

QString summaryHtml(const QVector<StatusRule> &rules);
QString summaryText(const QVector<StatusRule> &rules);
QString summaryTableHtml(const QVector<StatusRule> &rules);

QJsonArray toJson(const QVector<StatusRule> &rules);
QVector<StatusRule> fromJson(const QJsonArray &rules);
QVector<StatusRule> defaultRules();
QVector<StatusRule> legacyRules(int warnIndex, int failIndex);

} // namespace StatusRules
