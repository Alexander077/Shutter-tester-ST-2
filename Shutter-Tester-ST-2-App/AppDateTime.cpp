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
#include "AppDateTime.h"

#include <QLocale>
#include <QSettings>

namespace {

QString storedPattern(const char *key)
{
    const QString value = QSettings().value(key, QString::fromLatin1(AppDateTime::kSystemFormat)).toString();
    return value.isEmpty() ? QString::fromLatin1(AppDateTime::kSystemFormat) : value;
}

QString sanitizeFilePart(const QString &text)
{
    QString result;
    result.reserve(text.size());
    for (const QChar ch : text) {
        if (ch.isLetterOrNumber() || ch == '.' || ch == '-' || ch == '_')
            result.append(ch);
        else
            result.append('-');
    }
    return result;
}

} // namespace

QString AppDateTime::resolveDateFormat(const QString &storedPattern)
{
    if (storedPattern.isEmpty() || storedPattern == QLatin1String(kSystemFormat))
        return QLocale::system().dateFormat(QLocale::ShortFormat);
    return storedPattern;
}

QString AppDateTime::resolveTimeFormat(const QString &storedPattern)
{
    if (storedPattern.isEmpty() || storedPattern == QLatin1String(kSystemFormat))
        return QLocale::system().timeFormat(QLocale::ShortFormat);
    return storedPattern;
}

QString AppDateTime::formatDate(const QDate &date, const QString &storedDatePattern)
{
    return QLocale::system().toString(date, resolveDateFormat(storedDatePattern));
}

QString AppDateTime::formatTime(const QTime &time, const QString &storedTimePattern)
{
    return QLocale::system().toString(time, resolveTimeFormat(storedTimePattern));
}

QString AppDateTime::formatDateTime(const QDateTime &dateTime,
                                    const QString &storedDatePattern,
                                    const QString &storedTimePattern)
{
    return formatDate(dateTime.date(), storedDatePattern) + ' '
        + formatTime(dateTime.time(), storedTimePattern);
}

QString AppDateTime::formatDate(const QDate &date)
{
    return formatDate(date, storedPattern(kDateFormatKey));
}

QString AppDateTime::formatTime(const QTime &time)
{
    return formatTime(time, storedPattern(kTimeFormatKey));
}

QString AppDateTime::formatDateTime(const QDateTime &dateTime)
{
    return formatDateTime(dateTime, storedPattern(kDateFormatKey), storedPattern(kTimeFormatKey));
}

QString AppDateTime::formatCurrentDateTime()
{
    return formatDateTime(QDateTime::currentDateTime());
}

QString AppDateTime::fileTimestamp(const QDateTime &dateTime)
{
    return sanitizeFilePart(formatDate(dateTime.date())) + '_'
        + sanitizeFilePart(formatTime(dateTime.time()));
}
