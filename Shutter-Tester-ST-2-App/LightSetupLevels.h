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

class QLabel;
class QProgressBar;

// Shared presentation of the device light setup data (LIGHT_STATUS_* /
// LIGHT_QUALITY_*). Used by the main window panel and the measurement
// error dialog so both look identical.
namespace LightSetupLevels {

void applySensorBar(QProgressBar *bar, int level, const QString &status);
void applyQualityLabel(QLabel *label, const QString &quality);

} // namespace LightSetupLevels
