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
#include <QVector>

#include "StatusRules.h"

class QComboBox;
class QLabel;

// Edits the PASS/WARN/FAIL rules for the four speed ranges.
class WarnFailSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit WarnFailSettingsDialog(const QVector<StatusRule> &rules, QWidget *parent = nullptr);

    QVector<StatusRule> rules() const;

public slots:
    void accept() override;

private:
    struct Block {
        QComboBox *conditionCombo = nullptr;
        QLabel *warnLabel = nullptr;
        QComboBox *warnCombo = nullptr;
        QLabel *failLabel = nullptr;
        QComboBox *failCombo = nullptr;
    };

    void fillBlock(int index, StatusCondition condition, double warn, double fail);
    void onConditionChanged(int index);
    StatusCondition blockCondition(int index) const;

    QVector<Block> m_blocks;
    QVector<StatusRule> m_rules;
};
