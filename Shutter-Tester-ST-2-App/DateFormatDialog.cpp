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
#include "DateFormatDialog.h"
#include "AppDateTime.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLocale>
#include <QSettings>
#include <QVBoxLayout>

DateFormatDialog::DateFormatDialog(QWidget *parent)
    : QDialog(parent)
    , m_sample(QDateTime::currentDateTime())
{
    setWindowTitle("Date Format");

    auto *mainLayout = new QVBoxLayout(this);

    auto *hintLabel = new QLabel(
        "The selected format is used in reports, CSV exports and generated file names.", this);
    hintLabel->setWordWrap(true);
    mainLayout->addWidget(hintLabel);

    auto *formLayout = new QFormLayout;
    m_dateCombo = new QComboBox(this);
    m_timeCombo = new QComboBox(this);
    formLayout->addRow("Date format:", m_dateCombo);
    formLayout->addRow("Time format:", m_timeCombo);
    mainLayout->addLayout(formLayout);

    auto *previewGroup = new QGroupBox("Preview", this);
    auto *previewLayout = new QVBoxLayout(previewGroup);
    m_previewLabel = new QLabel(previewGroup);
    m_previewLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont previewFont = m_previewLabel->font();
    previewFont.setPointSize(previewFont.pointSize() + 2);
    m_previewLabel->setFont(previewFont);
    previewLayout->addWidget(m_previewLabel);
    mainLayout->addWidget(previewGroup);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &DateFormatDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &DateFormatDialog::reject);
    mainLayout->addWidget(buttons);

    populateCombos();
    loadSettings();

    connect(m_dateCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DateFormatDialog::updatePreview);
    connect(m_timeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &DateFormatDialog::updatePreview);

    updatePreview();
}

void DateFormatDialog::populateCombos()
{
    const QLocale systemLocale = QLocale::system();

    m_dateCombo->addItem(QString("System default (%1)")
                             .arg(systemLocale.dateFormat(QLocale::ShortFormat)),
                         QString::fromLatin1(AppDateTime::kSystemFormat));
    m_dateCombo->addItem("ISO 8601 (yyyy-MM-dd)", "yyyy-MM-dd");
    m_dateCombo->addItem("European (dd.MM.yyyy)", "dd.MM.yyyy");
    m_dateCombo->addItem("US (MM/dd/yyyy)", "MM/dd/yyyy");
    m_dateCombo->addItem("Long (dd MMMM yyyy)", "dd MMMM yyyy");

    m_timeCombo->addItem(QString("System default (%1)")
                             .arg(systemLocale.timeFormat(QLocale::ShortFormat)),
                         QString::fromLatin1(AppDateTime::kSystemFormat));
    m_timeCombo->addItem("24-hour (HH:mm)", "HH:mm");
    m_timeCombo->addItem("24-hour with seconds (HH:mm:ss)", "HH:mm:ss");
    m_timeCombo->addItem("12-hour (hh:mm AP)", "hh:mm AP");
    m_timeCombo->addItem("12-hour with seconds (hh:mm:ss AP)", "hh:mm:ss AP");
}

void DateFormatDialog::loadSettings()
{
    QSettings settings;
    selectPattern(m_dateCombo,
                  settings.value(AppDateTime::kDateFormatKey,
                                 QString::fromLatin1(AppDateTime::kSystemFormat)).toString());
    selectPattern(m_timeCombo,
                  settings.value(AppDateTime::kTimeFormatKey,
                                 QString::fromLatin1(AppDateTime::kSystemFormat)).toString());
}

void DateFormatDialog::selectPattern(QComboBox *combo, const QString &pattern)
{
    const int index = combo->findData(pattern);
    combo->setCurrentIndex(index >= 0 ? index : 0);
}

void DateFormatDialog::updatePreview()
{
    const QString formatted =
        AppDateTime::formatDate(m_sample.date(), m_dateCombo->currentData().toString())
        + ' '
        + AppDateTime::formatTime(m_sample.time(), m_timeCombo->currentData().toString());
    m_previewLabel->setText(formatted);
}

void DateFormatDialog::accept()
{
    QSettings settings;
    settings.setValue(AppDateTime::kDateFormatKey, m_dateCombo->currentData().toString());
    settings.setValue(AppDateTime::kTimeFormatKey, m_timeCombo->currentData().toString());
    QDialog::accept();
}
