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
#include "LightSetupLevels.h"

#include <QLabel>
#include <QProgressBar>

namespace {

QString sensorStatusKeyword(const QString &status)
{
    if (status == "LIGHT_STATUS_OK")
        return QStringLiteral("OK");
    if (status == "LIGHT_STATUS_TOO_DIM")
        return QStringLiteral("Too dim");
    if (status == "LIGHT_STATUS_TOO_BRIGHT")
        return QStringLiteral("Too bright");
    return QStringLiteral("Unknown");
}

QString sensorStatusColor(const QString &status)
{
    if (status == "LIGHT_STATUS_OK")
        return QStringLiteral("#4CAF50");
    if (status == "LIGHT_STATUS_TOO_DIM")
        return QStringLiteral("#FF9800");
    if (status == "LIGHT_STATUS_TOO_BRIGHT")
        return QStringLiteral("#F44336");
    return QStringLiteral("#9E9E9E");
}

} // namespace

namespace LightSetupLevels {

void applySensorBar(QProgressBar *bar, int level, const QString &status)
{
    if (!bar)
        return;

    bar->setValue(qBound(0, level, 100));
    bar->setFormat(QString("%p% — %1").arg(sensorStatusKeyword(status)));
    bar->setStyleSheet(
        QString("QProgressBar { border: 1px solid #ccc; border-radius: 3px; text-align: center; "
                "font-size: 9px; font-weight: bold; color: #000000; "
                "background-color: #f0f0f0; }"
                "QProgressBar::chunk { background-color: %1; border-radius: 2px; }")
            .arg(sensorStatusColor(status)));
}

void applyQualityLabel(QLabel *label, const QString &quality)
{
    if (!label)
        return;

    if (quality == "LIGHT_QUALITY_OK") {
        label->setText("OK");
        label->setStyleSheet("font-weight: bold; font-size: 12px; padding: 4px 8px; "
                             "border-radius: 2px; background-color: #4CAF50; color: white;");
    } else if (quality == "LIGHT_QUALITY_BAD") {
        label->setText("BAD");
        label->setStyleSheet("font-weight: bold; font-size: 12px; padding: 4px 8px; "
                             "border-radius: 2px; background-color: #F44336; color: white;");
    } else {
        label->setText("UNKNOWN");
        label->setStyleSheet("font-weight: bold; font-size: 12px; padding: 4px 8px; "
                             "border-radius: 2px; background-color: #FF9800; color: white;");
    }
}

} // namespace LightSetupLevels
