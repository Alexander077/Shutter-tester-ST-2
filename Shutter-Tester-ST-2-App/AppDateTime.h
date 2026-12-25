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
#include <QDate>
#include <QTime>
#include <QDateTime>

// Single source of truth for date/time formatting.
// Patterns are stored in QSettings; "system" follows the OS locale dynamically.
namespace AppDateTime {

inline constexpr char kDateFormatKey[] = "dateFormat";
inline constexpr char kTimeFormatKey[] = "timeFormat";
inline constexpr char kSystemFormat[] = "system";

// Resolves a stored pattern, substituting the OS short format for "system".
QString resolveDateFormat(const QString &storedPattern);
QString resolveTimeFormat(const QString &storedPattern);

// Formatting with explicitly supplied stored patterns.
QString formatDate(const QDate &date, const QString &storedDatePattern);
QString formatTime(const QTime &time, const QString &storedTimePattern);
QString formatDateTime(const QDateTime &dateTime,
                       const QString &storedDatePattern,
                       const QString &storedTimePattern);

// Formatting with the patterns currently saved in QSettings.
QString formatDate(const QDate &date);
QString formatTime(const QTime &time);
QString formatDateTime(const QDateTime &dateTime);
QString formatCurrentDateTime();

// Filesystem-safe "<date>_<time>" part for generated file names.
QString fileTimestamp(const QDateTime &dateTime = QDateTime::currentDateTime());

} // namespace AppDateTime
