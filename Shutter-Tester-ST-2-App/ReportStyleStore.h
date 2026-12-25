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

// Storage for report style profiles. The file next to the executable ships
// the default profile(s) and is replaced on every application update; user
// profiles live in the per-user settings directory and are merged with the
// defaults on load, so updates never overwrite them.
namespace ReportStyleStore {

// <application dir>/default_report_style_config.json - shipped default profiles.
QString defaultConfigPath();

// <AppData>/report_style_configs.json - profiles created by the user.
QString userConfigPath();

QJsonArray loadDefaultProfiles();
QJsonArray loadUserProfiles(bool *exists = nullptr, bool *invalid = nullptr);

// Defaults followed by user profiles. A user profile whose name collides
// with a default one is ignored. userFileInvalid is set when the user file
// exists but cannot be parsed.
QJsonArray loadMergedProfiles(bool *userFileInvalid = nullptr);

QStringList defaultProfileNames();

// Writes only profiles that are not shipped defaults; creates the settings
// directory when needed. errorPath receives the file path on failure.
bool saveUserProfiles(const QJsonArray &profiles, QString *errorPath = nullptr);

} // namespace ReportStyleStore
