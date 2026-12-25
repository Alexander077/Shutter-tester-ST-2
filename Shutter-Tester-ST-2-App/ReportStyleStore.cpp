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
#include "ReportStyleStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

namespace {

const char kDefaultConfigFileName[] = "default_report_style_config.json";
const char kUserConfigFileName[] = "report_style_configs.json";

QString profileName(const QJsonValue &value)
{
    return value.toObject().value("reportStyleName").toString();
}

} // namespace

namespace ReportStyleStore {

QString defaultConfigPath()
{
    return QCoreApplication::applicationDirPath() + QDir::separator() + kDefaultConfigFileName;
}

QString userConfigPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)
           + QDir::separator() + kUserConfigFileName;
}

QJsonArray loadDefaultProfiles()
{
    QFile file(defaultConfigPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    return doc.isArray() ? doc.array() : QJsonArray();
}

QJsonArray loadUserProfiles(bool *exists, bool *invalid)
{
    if (exists)
        *exists = false;
    if (invalid)
        *invalid = false;

    QFile file(userConfigPath());
    if (!file.exists())
        return {};

    if (exists)
        *exists = true;

    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (invalid)
            *invalid = true;
        return {};
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray()) {
        if (invalid)
            *invalid = true;
        return {};
    }
    return doc.array();
}

QJsonArray loadMergedProfiles(bool *userFileInvalid)
{
    const QJsonArray defaults = loadDefaultProfiles();
    const QJsonArray user = loadUserProfiles(nullptr, userFileInvalid);

    QSet<QString> defaultNames;
    for (const QJsonValue &value : defaults)
        defaultNames.insert(profileName(value));

    QJsonArray merged = defaults;
    for (const QJsonValue &value : user) {
        if (!defaultNames.contains(profileName(value)))
            merged.append(value);
    }
    return merged;
}

QStringList defaultProfileNames()
{
    QStringList names;
    const QJsonArray defaults = loadDefaultProfiles();
    for (const QJsonValue &value : defaults) {
        const QString name = profileName(value);
        if (!name.isEmpty())
            names.append(name);
    }
    return names;
}

bool saveUserProfiles(const QJsonArray &profiles, QString *errorPath)
{
    const QStringList defaults = defaultProfileNames();
    QJsonArray userProfiles;
    for (const QJsonValue &value : profiles) {
        if (!defaults.contains(profileName(value)))
            userProfiles.append(value);
    }

    const QString path = userConfigPath();
    QDir().mkpath(QFileInfo(path).absolutePath());

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (errorPath)
            *errorPath = path;
        return false;
    }

    const QByteArray data = QJsonDocument(userProfiles).toJson(QJsonDocument::Indented);
    if (file.write(data) != data.size() || !file.commit()) {
        if (errorPath)
            *errorPath = path;
        return false;
    }
    return true;
}

} // namespace ReportStyleStore
