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

#include <QDialog>
#include <QDateTime>

class QComboBox;
class QLabel;

class DateFormatDialog : public QDialog
{
    Q_OBJECT

public:
    explicit DateFormatDialog(QWidget *parent = nullptr);

public slots:
    void accept() override;

private:
    void populateCombos();
    void loadSettings();
    void selectPattern(QComboBox *combo, const QString &pattern);
    void updatePreview();

    QComboBox *m_dateCombo = nullptr;
    QComboBox *m_timeCombo = nullptr;
    QLabel *m_previewLabel = nullptr;
    QDateTime m_sample;
};
