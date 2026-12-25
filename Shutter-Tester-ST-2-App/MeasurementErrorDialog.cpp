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
#include "MeasurementErrorDialog.h"
#include "LightSetupLevels.h"
#include "SerialController.h"

#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

MeasurementErrorDialog::MeasurementErrorDialog(SerialController *controller,
                                               const QString &message,
                                               bool sessionActive,
                                               QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
{
    setWindowTitle("Measurement Error");
    setMinimumWidth(420);

    auto *layout = new QVBoxLayout(this);

    m_messageLabel = new QLabel(message, this);
    m_messageLabel->setWordWrap(true);
    layout->addWidget(m_messageLabel);

    auto *buttonLayout = new QHBoxLayout();

    m_lightSetupButton = new QPushButton("Open Light Setup", this);
    m_lightSetupButton->setCheckable(true);
    m_lightSetupButton->setToolTip("Show live light levels below and adjust the light without closing this window");
    buttonLayout->addWidget(m_lightSetupButton);

    buttonLayout->addStretch(1);

    m_skipButton = new QPushButton("Skip Speed", this);
    m_skipButton->setToolTip(sessionActive
                                 ? "Keep the collected runs and continue the session with the next speed"
                                 : "Available only while an automatic measurement session is running");
    m_skipButton->setEnabled(sessionActive);
    buttonLayout->addWidget(m_skipButton);

    m_stopButton = new QPushButton(sessionActive ? "Stop Session" : "Stop Measurements", this);
    m_stopButton->setToolTip("Keep the collected runs and stop measuring");
    buttonLayout->addWidget(m_stopButton);

    m_retryButton = new QPushButton("Retry", this);
    m_retryButton->setDefault(true);
    m_retryButton->setToolTip("Measure the remaining runs of this speed");
    buttonLayout->addWidget(m_retryButton);

    layout->addLayout(buttonLayout);

    m_lightSetupGroup = new QGroupBox("Light Setup", this);
    auto *lightLayout = new QVBoxLayout(m_lightSetupGroup);

    auto *qualityTitle = new QLabel("Light Quality", m_lightSetupGroup);
    QFont titleFont = qualityTitle->font();
    titleFont.setPointSize(9);
    qualityTitle->setFont(titleFont);
    lightLayout->addWidget(qualityTitle);

    m_qualityLabel = new QLabel("Waiting for data...", m_lightSetupGroup);
    m_qualityLabel->setAlignment(Qt::AlignCenter);
    m_qualityLabel->setStyleSheet("font-size: 10px; padding: 2px 4px; border-radius: 2px;");
    lightLayout->addWidget(m_qualityLabel);

    auto makeBar = [this](const QString &tooltip) {
        auto *bar = new QProgressBar(this);
        bar->setRange(0, 100);
        bar->setValue(0);
        bar->setTextVisible(true);
        bar->setMinimumHeight(18);
        bar->setMaximumHeight(18);
        bar->setFormat("%p% — Waiting...");
        bar->setToolTip(tooltip);
        bar->setStyleSheet(
            "QProgressBar { border: 1px solid #ccc; border-radius: 3px; text-align: center; "
            "font-size: 9px; font-weight: bold; color: #000000; "
            "background-color: #f0f0f0; }"
            "QProgressBar::chunk { background-color: #9E9E9E; border-radius: 2px; }");
        return bar;
    };

    auto *sensor1Title = new QLabel("Sensor 1", m_lightSetupGroup);
    sensor1Title->setFont(titleFont);
    lightLayout->addWidget(sensor1Title);
    m_sensor1Bar = makeBar("Real-time light level on sensor 1");
    lightLayout->addWidget(m_sensor1Bar);

    auto *sensor2Title = new QLabel("Sensor 2", m_lightSetupGroup);
    sensor2Title->setFont(titleFont);
    lightLayout->addWidget(sensor2Title);
    m_sensor2Bar = makeBar("Real-time light level on sensor 2");
    lightLayout->addWidget(m_sensor2Bar);

    m_lightSetupGroup->hide();
    layout->addWidget(m_lightSetupGroup);

    // Keep the dialog non-resizable: its size follows the layout as the
    // embedded Light Setup area is shown or hidden.
    layout->setSizeConstraint(QLayout::SetFixedSize);

    connect(m_lightSetupButton, &QPushButton::toggled, this, &MeasurementErrorDialog::onLightSetupToggled);
    connect(m_retryButton, &QPushButton::clicked, this, [this]() { finish(Action::Retry); });
    connect(m_skipButton, &QPushButton::clicked, this, [this]() { finish(Action::SkipSpeed); });
    connect(m_stopButton, &QPushButton::clicked, this, [this]() { finish(Action::StopSession); });

    if (m_controller) {
        connect(m_controller, &SerialController::lightSetupDataReceived,
                this, &MeasurementErrorDialog::applyLightSetupData);
        connect(m_controller, &SerialController::isConnectedChanged,
                this, &MeasurementErrorDialog::updateConnectionState);
    }

    updateConnectionState();
}

void MeasurementErrorDialog::onLightSetupToggled(bool checked)
{
    m_lightSetupButton->setText(checked ? "Close Light Setup" : "Open Light Setup");
    m_lightSetupGroup->setVisible(checked);

    if (checked) {
        m_qualityLabel->setText("Waiting for data...");
        m_qualityLabel->setStyleSheet("font-size: 10px; padding: 2px 4px; border-radius: 2px;");
        m_sensor1Bar->setValue(0);
        m_sensor1Bar->setFormat("%p% — Waiting...");
        m_sensor2Bar->setValue(0);
        m_sensor2Bar->setFormat("%p% — Waiting...");
        if (m_controller && m_controller->isConnected()) {
            m_controller->requestLightSetup();
            m_lightSetupStreaming = true;
        }
    } else {
        stopLightSetupStream();
    }
}

void MeasurementErrorDialog::applyLightSetupData(const QJsonObject &data)
{
    LightSetupLevels::applySensorBar(m_sensor1Bar,
                                     data["sensor1Level"].toInt(0),
                                     data["sensor1Status"].toString("LIGHT_STATUS_UNKNOWN"));
    LightSetupLevels::applySensorBar(m_sensor2Bar,
                                     data["sensor2Level"].toInt(0),
                                     data["sensor2Status"].toString("LIGHT_STATUS_UNKNOWN"));
    LightSetupLevels::applyQualityLabel(m_qualityLabel,
                                        data["lightQuality"].toString("LIGHT_QUALITY_UNKNOWN"));
}

void MeasurementErrorDialog::updateConnectionState()
{
    const bool connected = m_controller && m_controller->isConnected();
    m_retryButton->setEnabled(connected);
    m_lightSetupButton->setEnabled(connected);

    if (!connected) {
        m_lightSetupStreaming = false;
        if (m_lightSetupButton->isChecked()) {
            m_lightSetupButton->setChecked(false);
            m_lightSetupGroup->hide();
        }
    }
}

void MeasurementErrorDialog::stopLightSetupStream()
{
    if (!m_lightSetupStreaming)
        return;

    m_lightSetupStreaming = false;
    if (m_controller && m_controller->isConnected())
        m_controller->abortOperation();
}

void MeasurementErrorDialog::finish(Action action)
{
    m_action = action;
    stopLightSetupStream();
    accept();
}

void MeasurementErrorDialog::reject()
{
    // Closing the dialog with Esc or the window button stops the session
    m_action = Action::StopSession;
    stopLightSetupStream();
    accept();
}
