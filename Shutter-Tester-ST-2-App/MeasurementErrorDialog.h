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

class SerialController;
class QGroupBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QJsonObject;

// Shown when a measurement run fails. Lets the user retry the speed, skip it
// in the automatic session, stop measuring, or check/adjust the light
// without leaving the dialog (the Light Setup area is embedded below).
class MeasurementErrorDialog : public QDialog
{
    Q_OBJECT

public:
    enum class Action {
        Retry,
        SkipSpeed,
        StopSession
    };

    MeasurementErrorDialog(SerialController *controller,
                           const QString &message,
                           bool sessionActive,
                           QWidget *parent = nullptr);

    Action action() const { return m_action; }

protected:
    void reject() override;

private:
    void onLightSetupToggled(bool checked);
    void applyLightSetupData(const QJsonObject &data);
    void updateConnectionState();
    void stopLightSetupStream();
    void finish(Action action);

    SerialController *m_controller = nullptr;
    QLabel *m_messageLabel = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_skipButton = nullptr;
    QPushButton *m_stopButton = nullptr;
    QPushButton *m_lightSetupButton = nullptr;
    QGroupBox *m_lightSetupGroup = nullptr;
    QLabel *m_qualityLabel = nullptr;
    QProgressBar *m_sensor1Bar = nullptr;
    QProgressBar *m_sensor2Bar = nullptr;
    bool m_lightSetupStreaming = false;
    Action m_action = Action::StopSession;
};
