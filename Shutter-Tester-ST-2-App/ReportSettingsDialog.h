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
#include <QJsonArray>
#include <QJsonObject>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QMap>
#include <QEvent>
#include <QTextBrowser>
#include <QScrollArea>

class QGridLayout;

class ReportSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit ReportSettingsDialog(QWidget *parent = nullptr);
    ~ReportSettingsDialog();

public slots:
    void accept() override;
    void reject() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    void onProfileComboChanged(int index);
    void onAddProfileClicked();
    void onDeleteProfileClicked();
    void onRenameProfileClicked();
    void onExportStyleClicked();
    void onImportStyleClicked();
    void onLoadImageClicked();
    void onColorButtonClicked();
    void onGlobalFontScaleChanged(int value);
    void onRegionFontScaleChanged(const QString &key, int value);
    void onPaddingChanged(int value);
    void onFontFamilyComboChanged(int index);
    void onResetColorClicked();
    void onChartColorButtonClicked();
    void onChartColorResetClicked();
    void onChartSizeChanged(const QString &key, double value);
    void onChartsPerRowChanged(int value);

private:
    // Choice the user makes when closing the dialog with unsaved changes.
    enum UnsavedChoice { ChoiceSave, ChoiceDiscard, ChoiceKeepEditing };

    void loadConfigs();
    void saveConfigs();
    bool writeConfigsToDisk();
    void discardChangesAndClose();
    UnsavedChoice promptUnsavedChanges() const;
    void populateProfileCombo();
    void loadProfileToControls(int index);
    void clearControls();
    void setControlsEnabled(bool enabled);
    bool isCurrentProfileDefault() const;
    int ensureEditableProfile();
    QString generateUnnamedProfileName() const;
    void updateProfileControlsState();
    bool promptProfileName(const QString &title, const QString &initialName, QString &outName);
    void updatePreview();
    void updatePreviewWithLiveColors();
    QString applyStyleToTemplate(const QJsonObject &style);
    QString loadTemplateForPreview();
    QWidget *makeColorButtonWithReset(const QString &key, QPushButton *&colorBtnOut, QPushButton *&resetBtnOut);
    void updateColorButtonColor(QPushButton *btn, const QString &color, bool capWidth = true);
    void updateImagePreview(const QString &base64);
    void updateColorFromProfile(const QString &key, const QString &color);
    void saveColorToProfile(const QString &key, const QString &color);
    void rememberCurrentProfile();
    void setPreviewHtmlPreservingScroll(const QString &html);
    void updateChartPreview();
    void buildChartGrid();
    void loadChartSettingsToControls(const QJsonObject &profile);
    void clearChartSettingsControls();
    void saveChartSettingToProfile(const QString &key, const QJsonValue &value);
    void setChartControlsEnabled(bool enabled);

    QJsonArray m_configs;
    int m_currentIndex;

    // Snapshot of the configs taken when the dialog opens. Used to discard all
    // in-memory changes (including created/deleted profiles) when the user
    // cancels or closes the dialog without pressing OK.
    QJsonArray m_configsSnapshot;
    // True when the in-memory configs differ from what is stored on disk.
    bool m_dirty = false;
    QString m_configLoadWarning;
    // Value of the "lastReportStyleProfile" preference before the dialog opened,
    // so it can be restored on cancel.
    QVariant m_originalLastProfile;

    // UI elements
    QComboBox *m_profileCombo;
    QPushButton *m_addProfileBtn;
    QPushButton *m_renameProfileBtn;
    QPushButton *m_deleteProfileBtn;
    QPushButton *m_exportStyleBtn;
    QPushButton *m_importStyleBtn;
    QLabel *m_warningLabel;
    QLabel *m_imagePreview;
    QPushButton *m_loadImageBtn;
    QComboBox *m_fontFamilyCombo;
    QSpinBox *m_globalScaleSpin;
    QMap<QString, QSpinBox *> m_regionScaleSpins;
    QSpinBox *m_paddingSpin;
    QTextBrowser *m_previewBrowser;

    // Measurement chart settings (stored per profile in the nested "chart" object)
    QMap<QString, QPushButton *> m_chartColorButtons;
    QMap<QString, QPushButton *> m_chartResetButtons;
    QMap<QString, QString> m_chartColors;
    QMap<QString, QString> m_chartPrevColors;
    QMap<QString, QDoubleSpinBox *> m_chartSizeSpins;
    QSpinBox *m_chartsPerRowSpin = nullptr;

    // Chart preview grid shown below the report preview
    QWidget *m_chartPreviewHost = nullptr;
    QGridLayout *m_chartPreviewLayout = nullptr;

    // Individual color buttons
    QPushButton *m_colorBtnPrimaryFont;
    QPushButton *m_colorBtnSecondaryFont;
    QPushButton *m_colorBtnInstrumentIdLabel;
    QPushButton *m_colorBtnInstrumentIdValue;
    QPushButton *m_colorBtnInstrumentIdDivider;
    QPushButton *m_colorBtnValues1;
    QPushButton *m_colorBtnTableBg;
    QPushButton *m_colorBtnCurtainsBg;

    // Reset buttons for each color
    QPushButton *m_resetBtnPrimaryFont;
    QPushButton *m_resetBtnSecondaryFont;
    QPushButton *m_resetBtnInstrumentIdLabel;
    QPushButton *m_resetBtnInstrumentIdValue;
    QPushButton *m_resetBtnInstrumentIdDivider;
    QPushButton *m_resetBtnValues1;
    QPushButton *m_resetBtnTableBg;
    QPushButton *m_resetBtnCurtainsBg;

    // Current color values
    QString m_colorPrimaryFont;
    QString m_colorSecondaryFont;
    QString m_colorInstrumentIdLabel;
    QString m_colorInstrumentIdValue;
    QString m_colorInstrumentIdDivider;
    QString m_colorValues1;
    QString m_colorTableBg;
    QString m_colorCurtainsBg;

    // Previous (saved) color values for reset
    QString m_prevColorPrimaryFont;
    QString m_prevColorSecondaryFont;
    QString m_prevColorInstrumentIdLabel;
    QString m_prevColorInstrumentIdValue;
    QString m_prevColorInstrumentIdDivider;
    QString m_prevColorValues1;
    QString m_prevColorTableBg;
    QString m_prevColorCurtainsBg;

    QString m_currentImageBase64;
    QString m_currentFontFamily;
    int m_currentPadding;
};