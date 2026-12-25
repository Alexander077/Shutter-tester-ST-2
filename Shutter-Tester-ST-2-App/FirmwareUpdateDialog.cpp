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
#include "FirmwareUpdateDialog.h"
#include "SerialController.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QDir>

FirmwareUpdateDialog::FirmwareUpdateDialog(SerialController *controller, QWidget *parent)
    : QDialog(parent)
    , m_controller(controller)
{
    setWindowTitle("Firmware Update");

    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    // File selection row
    QHBoxLayout *fileLayout = new QHBoxLayout();
    m_filePathEdit = new QLineEdit(this);
    m_filePathEdit->setPlaceholderText("Select firmware .bin file...");
    m_filePathEdit->setToolTip("Path to the firmware .bin file to upload");
    m_filePathEdit->setReadOnly(true);

    m_browseButton = new QPushButton("Browse...", this);
    m_browseButton->setToolTip("Choose a firmware .bin file");
    connect(m_browseButton, &QPushButton::clicked, this, &FirmwareUpdateDialog::onBrowseClicked);

    fileLayout->addWidget(m_filePathEdit, 1);
    fileLayout->addWidget(m_browseButton);
    mainLayout->addLayout(fileLayout);

    // Progress
    m_progressBar = new QProgressBar(this);
    m_progressBar->setRange(0, 100);
    m_progressBar->setValue(0);
    m_progressBar->setTextVisible(true);
    m_progressBar->setToolTip("Firmware upload progress");
    mainLayout->addWidget(m_progressBar);

    // Status label
    m_statusLabel = new QLabel("Ready", this);
    m_statusLabel->setWordWrap(true);
    mainLayout->addWidget(m_statusLabel);

    // Buttons
    QHBoxLayout *btnLayout = new QHBoxLayout();
    btnLayout->addStretch();

    m_updateButton = new QPushButton("Update Firmware", this);
    m_updateButton->setToolTip("Upload the selected firmware to the connected device");
    connect(m_updateButton, &QPushButton::clicked, this, &FirmwareUpdateDialog::onUpdateClicked);
    btnLayout->addWidget(m_updateButton);

    m_closeButton = new QPushButton("Close", this);
    m_closeButton->setToolTip("Close this dialog");
    connect(m_closeButton, &QPushButton::clicked, this, &FirmwareUpdateDialog::reject);
    btnLayout->addWidget(m_closeButton);

    mainLayout->addLayout(btnLayout);

    // Controller connections
    if (m_controller) {
        connect(m_controller, &SerialController::firmwareUpdateProgress, this, &FirmwareUpdateDialog::onProgress);
        connect(m_controller, &SerialController::firmwareUpdateStatus, this, &FirmwareUpdateDialog::onStatus);
        connect(m_controller, &SerialController::firmwareUpdateFinished, this, &FirmwareUpdateDialog::onFinished);
        connect(m_controller, &SerialController::isConnectedChanged, this, &FirmwareUpdateDialog::onConnectedChanged);
        connect(m_controller, &SerialController::errorOccurred, this, &FirmwareUpdateDialog::onErrorOccurred);
    }

    onConnectedChanged();

    // Make the dialog non-resizable with a fixed width
    // Note: QLayout::SetFixedSize overrides setFixedWidth, so we use
    // adjustSize() to compute the natural height, then fix both dimensions.
    adjustSize();
    setFixedSize(450, height());
}

FirmwareUpdateDialog::~FirmwareUpdateDialog() = default;

void FirmwareUpdateDialog::onBrowseClicked()
{
    // Determine the starting directory: use the last used dir from settings,
    // or default to the user's Documents location.
    QSettings settings;
    QString lastDir = settings.value("lastFirmwareDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists()) {
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }

    QString filePath = QFileDialog::getOpenFileName(
        this, "Select Firmware File", lastDir, "Firmware Files (*.bin)");

    if (!filePath.isEmpty()) {
        m_filePathEdit->setText(filePath);

        // Remember the directory for next time
        QFileInfo fi(filePath);
        settings.setValue("lastFirmwareDir", fi.absolutePath());
    }
    onConnectedChanged();
}

void FirmwareUpdateDialog::onUpdateClicked()
{
    if (m_updating) {
        if (!confirmStopUpdate())
            return;

        m_updateButton->setEnabled(false);
        m_cancelRequested = true;
        m_statusLabel->setText("Cancelling...");
        m_controller->cancelFirmwareUpdate();
        return;
    }

    QString filePath = m_filePathEdit->text();
    if (filePath.isEmpty()) {
        QMessageBox::warning(this, "Error", "Please select a firmware file.");
        return;
    }

    if (!m_controller || !m_controller->isConnected()) {
        QMessageBox::warning(this, "Error", "Device not connected.");
        return;
    }

    m_updating = true;
    m_cancelRequested = false;
    m_updateButton->setText("Cancel Update");
    m_updateButton->setEnabled(true);
    m_browseButton->setEnabled(false);
    m_closeButton->setEnabled(false);
    m_progressBar->setValue(0);
    m_statusLabel->setText("Starting...");

    m_controller->startFirmwareUpdate(filePath);
}

void FirmwareUpdateDialog::onProgress(qint64 bytesReceived, qint64 bytesTotal)
{
    if (bytesTotal > 0) {
        int percent = static_cast<int>((bytesReceived * 100) / bytesTotal);
        m_progressBar->setValue(percent);
    }
}

void FirmwareUpdateDialog::onStatus(const QString &status)
{
    m_statusLabel->setText(status);
}

void FirmwareUpdateDialog::onFinished(bool success, const QString &message)
{
    const bool cancelledByUser = m_cancelRequested;
    m_cancelRequested = false;
    m_updating = false;
    m_updateButton->setText("Update Firmware");
    m_updateButton->setEnabled(true);
    m_browseButton->setEnabled(true);
    m_closeButton->setEnabled(true);

    if (success) {
        QMessageBox::information(this, "Firmware Update", message);
    } else if (!cancelledByUser) {
        QMessageBox::critical(this, "Firmware Update Failed", message);
    }

    m_statusLabel->setText("Ready");

    if (m_closeAfterCancel) {
        m_closeAfterCancel = false;
        QDialog::reject();
        return;
    }

    onConnectedChanged();
}

void FirmwareUpdateDialog::onConnectedChanged()
{
    if (m_updating) {
        m_updateButton->setEnabled(true);
        return;
    }

    bool canUpdate = m_controller && m_controller->isConnected() && !m_filePathEdit->text().isEmpty();
    m_updateButton->setEnabled(canUpdate);
}

void FirmwareUpdateDialog::onErrorOccurred(const QString &message)
{
    if (m_updating) {
        m_updating = false;
        m_updateButton->setText("Update Firmware");
        m_browseButton->setEnabled(true);
        m_closeButton->setEnabled(true);
        onConnectedChanged();
    }
    m_statusLabel->setText("Ready");
    QMessageBox::warning(this, "Firmware Update", message);
}

void FirmwareUpdateDialog::reject()
{
    if (m_updating) {
        if (!confirmStopUpdate())
            return;

        m_closeAfterCancel = true;
        m_cancelRequested = true;
        m_updateButton->setEnabled(false);
        m_statusLabel->setText("Cancelling...");
        m_controller->cancelFirmwareUpdate();
        return;
    }

    QDialog::reject();
}

bool FirmwareUpdateDialog::confirmStopUpdate()
{
    const QMessageBox::StandardButton reply = QMessageBox::question(
        this, "Stop Firmware Update",
        "A firmware update is in progress. Stop the update?",
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    return reply == QMessageBox::Yes;
}
