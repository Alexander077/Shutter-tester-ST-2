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
#include "WarnFailSettingsDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <cmath>

namespace {

void setComboValue(QComboBox *combo, StatusCondition condition, double value)
{
    for (int i = 0; i < combo->count(); ++i) {
        double presetValue = 0.0;
        if (StatusRules::parseValue(condition, combo->itemText(i), presetValue)
            && std::abs(presetValue - value) < 1e-9) {
            combo->setCurrentIndex(i);
            return;
        }
    }
    combo->setEditText(StatusRules::valueText(condition, value));
}

void setComboInvalid(QComboBox *combo, bool invalid)
{
    combo->setStyleSheet(invalid ? QStringLiteral("QComboBox { border: 1px solid #c62828; }")
                                 : QString());
}

} // namespace

WarnFailSettingsDialog::WarnFailSettingsDialog(const QVector<StatusRule> &rules, QWidget *parent)
    : QDialog(parent)
    , m_rules(rules)
{
    setWindowTitle("WARN/FAIL conditions");
    setMinimumWidth(440);

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QLabel *hint = new QLabel(
        "PASS/WARN/FAIL rules per speed range. Values can be typed; "
        "WARN must be less than FAIL.", this);
    hint->setWordWrap(true);
    mainLayout->addWidget(hint);

    m_blocks.reserve(StatusRules::kRangeCount);
    for (int i = 0; i < StatusRules::kRangeCount; ++i) {
        QGroupBox *group = new QGroupBox(QString::fromUtf8(StatusRules::kRangeTitles[i]), this);
        QGridLayout *grid = new QGridLayout(group);
        grid->setContentsMargins(6, 8, 6, 6);
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(3);

        QLabel *conditionLabel = new QLabel("Warn/Fail status condition:", group);
        conditionLabel->setWordWrap(true);

        Block block;
        block.conditionCombo = new QComboBox(group);
        block.conditionCombo->addItems({"Dev.", "CV (%)", "CV (EV)", "Spread (EV)"});

        block.warnLabel = new QLabel(group);
        block.warnLabel->setWordWrap(true);
        block.warnCombo = new QComboBox(group);
        block.warnCombo->setEditable(true);
        block.warnCombo->setInsertPolicy(QComboBox::NoInsert);
        block.warnCombo->lineEdit()->setPlaceholderText("Value");

        block.failLabel = new QLabel(group);
        block.failLabel->setWordWrap(true);
        block.failCombo = new QComboBox(group);
        block.failCombo->setEditable(true);
        block.failCombo->setInsertPolicy(QComboBox::NoInsert);
        block.failCombo->lineEdit()->setPlaceholderText("Value");

        grid->addWidget(conditionLabel, 0, 0);
        grid->addWidget(block.conditionCombo, 0, 1);
        grid->addWidget(block.warnLabel, 1, 0);
        grid->addWidget(block.warnCombo, 1, 1);
        grid->addWidget(block.failLabel, 2, 0);
        grid->addWidget(block.failCombo, 2, 1);
        grid->setColumnStretch(1, 1);

        mainLayout->addWidget(group);
        m_blocks.append(block);

        connect(block.conditionCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this, i](int) { onConditionChanged(i); });

        const StatusRule rule = (i < m_rules.size()) ? m_rules[i] : StatusRule();
        fillBlock(i, rule.condition, rule.warn, rule.fail);
    }

    mainLayout->addStretch();

    QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &WarnFailSettingsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    mainLayout->addWidget(buttonBox);
}

QVector<StatusRule> WarnFailSettingsDialog::rules() const
{
    return m_rules;
}

StatusCondition WarnFailSettingsDialog::blockCondition(int index) const
{
    return static_cast<StatusCondition>(m_blocks[index].conditionCombo->currentIndex());
}

void WarnFailSettingsDialog::fillBlock(int index, StatusCondition condition, double warn, double fail)
{
    Block &block = m_blocks[index];
    QSignalBlocker conditionBlocker(block.conditionCombo);
    QSignalBlocker warnBlocker(block.warnCombo);
    QSignalBlocker failBlocker(block.failCombo);

    block.conditionCombo->setCurrentIndex(static_cast<int>(condition));

    block.warnCombo->clear();
    block.warnCombo->addItems(StatusRules::warnPresetLabels(condition));
    block.failCombo->clear();
    block.failCombo->addItems(StatusRules::presetLabels(condition));

    const QString conditionText = StatusRules::conditionLabel(condition);
    block.warnLabel->setText(conditionText + " WARN");
    block.failLabel->setText(conditionText + " FAIL");

    setComboValue(block.warnCombo, condition, warn);
    setComboValue(block.failCombo, condition, fail);
    setComboInvalid(block.warnCombo, false);
    setComboInvalid(block.failCombo, false);
}

void WarnFailSettingsDialog::onConditionChanged(int index)
{
    if (index < 0 || index >= m_blocks.size())
        return;

    const StatusCondition condition = blockCondition(index);
    double warn = 0.0;
    double fail = 0.0;
    StatusRules::defaultValue(condition, warn, fail);
    fillBlock(index, condition, warn, fail);
}

void WarnFailSettingsDialog::accept()
{
    QVector<StatusRule> result;
    result.reserve(m_blocks.size());

    bool hadError = false;
    bool hadCorrection = false;

    for (int i = 0; i < m_blocks.size(); ++i) {
        Block &block = m_blocks[i];
        const StatusCondition condition = blockCondition(i);
        const QString unitHint = (condition == StatusCondition::CvPercent)
            ? QStringLiteral("\"8 %\"") : QStringLiteral("\"0.3 EV\"");

        double warn = 0.0;
        double fail = 0.0;
        if (!StatusRules::parseValue(condition, block.warnCombo->currentText(), warn)) {
            setComboInvalid(block.warnCombo, true);
            QMessageBox::warning(this, "Invalid WARN Value",
                                 QString("WARN must be a positive number with an optional unit, e.g. %1.\n"
                                         "Fix the value to save the conditions.").arg(unitHint));
            block.warnCombo->setFocus();
            hadError = true;
            break;
        }
        setComboInvalid(block.warnCombo, false);

        if (!StatusRules::parseValue(condition, block.failCombo->currentText(), fail)) {
            setComboInvalid(block.failCombo, true);
            QMessageBox::warning(this, "Invalid FAIL Value",
                                 QString("FAIL must be a positive number with an optional unit, e.g. %1.\n"
                                         "Fix the value to save the conditions.").arg(unitHint));
            block.failCombo->setFocus();
            hadError = true;
            break;
        }
        setComboInvalid(block.failCombo, false);

        if (warn >= fail) {
            const QStringList warnPresets = StatusRules::warnPresetLabels(condition);
            const QStringList allPresets = StatusRules::presetLabels(condition);
            bool adjusted = false;

            // Prefer lowering WARN to the largest preset below FAIL.
            for (int p = warnPresets.size() - 1; p >= 0; --p) {
                double presetValue = 0.0;
                if (StatusRules::parseValue(condition, warnPresets[p], presetValue) && presetValue < fail) {
                    warn = presetValue;
                    setComboValue(block.warnCombo, condition, warn);
                    adjusted = true;
                    QMessageBox::warning(this, "Invalid Thresholds",
                                         QString("WARN must be less than FAIL.\nWARN has been set to %1.")
                                             .arg(StatusRules::valueText(condition, warn)));
                    break;
                }
            }

            if (!adjusted) {
                // FAIL is below every WARN preset - raise FAIL above WARN instead.
                for (const QString &presetText : allPresets) {
                    double presetValue = 0.0;
                    if (StatusRules::parseValue(condition, presetText, presetValue) && presetValue > warn) {
                        fail = presetValue;
                        setComboValue(block.failCombo, condition, fail);
                        QMessageBox::warning(this, "Invalid Thresholds",
                                             QString("WARN must be less than FAIL.\nFAIL has been set to %1.")
                                                 .arg(StatusRules::valueText(condition, fail)));
                        break;
                    }
                }
            }

            hadCorrection = true;
        }

        StatusRule rule;
        rule.condition = condition;
        rule.warn = warn;
        rule.fail = fail;
        result.append(rule);
    }

    if (hadError)
        return;
    if (hadCorrection) {
        // Keep the dialog open so the corrected values stay visible.
        return;
    }

    m_rules = result;
    QDialog::accept();
}
