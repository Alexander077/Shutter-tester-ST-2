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

#include "ReportSettingsDialog.h"
#include "AppDateTime.h"
#include "ReportChartStyle.h"
#include "ReportStyleStore.h"
#include <QtCharts/QChartView>
#include <QtCharts/QChart>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QSplitter>
#include <QScrollArea>
#include <QMessageBox>
#include <QFileDialog>
#include <QFile>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QRegularExpression>
#include <QPixmap>
#include <QBuffer>
#include <QByteArray>
#include <QColorDialog>
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QStandardPaths>
#include <QFileInfo>
#include <QSizePolicy>
#include <QFrame>
#include <QPainter>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QSignalBlocker>
#include <QSet>
#include <QPair>
#include <QVector>
#include <QEvent>
#include <QAbstractSpinBox>
#include <QScrollBar>
#include <QTimer>

namespace {

// Formats a scaled font size (in points) as a CSS length.
// The final size is basePt multiplied by the global scale and the region scale (both in %).
QString scaledFontPt(double basePt, int globalScalePct, int regionScalePct)
{
    double value = basePt * (globalScalePct / 100.0) * (regionScalePct / 100.0);
    if (value < 0.1)
        value = 0.1;

    QString text = QString::number(value, 'f', 2);
    while (text.endsWith('0'))
        text.chop(1);
    if (text.endsWith('.'))
        text.chop(1);
    return text + "pt";
}

// Reads a font scale percentage from the report style, defaulting to 100% when absent or invalid.
int scalePercent(const QJsonObject &style, const QString &key)
{
    if (!style.contains(key))
        return 100;
    const int value = style.value(key).toInt(100);
    return value > 0 ? value : 100;
}

// Default measurement chart settings, matching the previous hard-coded chart look.
// Used for profiles that predate the "chart" object and for brand-new configs.
QJsonObject defaultChartSettings()
{
    QJsonObject chart;
    chart["TITLE_FONT_COLOR"] = "#1a1a1e";
    chart["TITLE_FONT_SIZE"] = 7.5;
    chart["AXIS_TITLE_FONT_COLOR"] = "#1a1a1e";
    chart["AXIS_TITLE_FONT_SIZE"] = 7.0;
    chart["AXIS_LABEL_FONT_COLOR"] = "#1a1a1e";
    chart["AXIS_LABEL_FONT_SIZE"] = 7.0;
    chart["AXIS_LINE_COLOR"] = "#777770";
    chart["BACKGROUND_COLOR"] = "#faf8f4";
    chart["POINT_LABEL_FONT_COLOR"] = "#1a1a1e";
    chart["POINT_LABEL_FONT_SIZE"] = 7.0;
    chart["POINT_COLOR"] = "#c8a96e";
    chart["POINT_SIZE"] = 5.0;
    chart["LINE_COLOR"] = "#c8a96e";
    chart["LINE_WIDTH"] = 1.6;
    chart["CHARTS_PER_ROW"] = 2;
    return chart;
}

QJsonObject defaultReportProfile()
{
    QJsonObject profile;
    profile["reportStyleName"] = "Default Report Style";
    profile["HEADER_IMAGE_BASE64"] = "";
    profile["GLOBAL_FONT_SCALE"] = 100;
    profile["HEADER_FONT_SCALE"] = 100;
    profile["INSTRUMENT_ID_FONT_SCALE"] = 100;
    profile["SHUTTER_SPEEDS_FONT_SCALE"] = 100;
    profile["CURTAIN_TABLE_FONT_SCALE"] = 100;
    profile["STATUS_BLOCK_FONT_SCALE"] = 100;
    profile["REMARKS_FONT_SCALE"] = 100;
    profile["FOOTER_FONT_SCALE"] = 100;
    profile["TABLE_CELL_PADDING"] = "5px";

    QJsonObject colors;
    colors["PRIMARY_FONT_COLOR"] = "#f0ead8";
    colors["SECONDARY_FONT_COLOR"] = "#c8a96e";
    colors["INSTRUMENT_ID_LABEL_FONT_COLOR"] = "#777770";
    colors["INSTRUMENT_ID_VALUE_FONT_COLOR"] = "#1a1a1e";
    colors["INSTRUMENT_ID_DIVIDER_FONT_COLOR"] = "#2c2518";
    colors["FONT_FAMILY"] = "Arial";
    colors["VALUES_1_FONT_COLOR"] = "#1a1a1e";
    colors["TABLE_BG_COLOR"] = "#faf8f4";
    colors["CURTAINS_DATA_TABLE_BG_COLOR"] = "#faf8f4";
    profile["colors"] = colors;
    profile["chart"] = defaultChartSettings();

    return profile;
}

} // namespace

ReportSettingsDialog::ReportSettingsDialog(QWidget *parent)
    : QDialog(parent)
    , m_currentIndex(0)
    , m_currentPadding(5)
{
    setWindowTitle(tr("Report Style"));
    setMinimumSize(1100, 650);

    // Give the dialog the same native title-bar buttons as the main window
    // (minimize / maximize / close). The context-help "?" is dropped for a clean
    // look. Must be set before the dialog is shown; maximizing uses showMaximized
    // (the title bar and the OK/Cancel buttons stay visible).
    setWindowFlags((windowFlags() & ~Qt::WindowContextHelpButtonHint)
                   | Qt::WindowMinMaxButtonsHint);

    loadConfigs();

    // Snapshot the configs and the "last selected profile" preference taken at
    // open time. They allow the dialog to discard every change (including
    // created/deleted profiles) when the user cancels or closes the window.
    m_configsSnapshot = m_configs;
    m_originalLastProfile = QSettings().value("lastReportStyleProfile");

    // Main vertical layout: splitter (settings + preview) on top, buttons below
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    mainLayout->addWidget(splitter);

    // ===== LEFT PANEL: Profile settings =====
    QWidget *leftWidget = new QWidget(this);
    leftWidget->setMinimumWidth(420);
    leftWidget->setMaximumWidth(540);
    QVBoxLayout *leftLayout = new QVBoxLayout(leftWidget);
    leftLayout->setContentsMargins(8, 8, 8, 8);

    // Warning label for default profile
    m_warningLabel = new QLabel(
        tr("Editing the default profile automatically creates your own copy."), this);
    m_warningLabel->setStyleSheet("color: #e6c200; font-weight: bold; padding: 6px; "
                                  "background-color: #3a3a1a; border-radius: 3px;");
    m_warningLabel->setWordWrap(true);
    m_warningLabel->hide();
    leftLayout->addWidget(m_warningLabel);

    // Profile selector row: combo + add + rename + delete
    QHBoxLayout *profileRow = new QHBoxLayout();
    leftLayout->addLayout(profileRow);

    profileRow->addWidget(new QLabel(tr("Profile:"), this));

    m_profileCombo = new QComboBox(this);
    m_profileCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_profileCombo->setToolTip(tr("Select the report style profile to view or edit"));
    m_profileCombo->installEventFilter(this);
    profileRow->addWidget(m_profileCombo);

    m_addProfileBtn = new QPushButton(QIcon(":/assets/add-document.png"), "", this);
    m_addProfileBtn->setToolTip(tr("Create new profile"));
    m_addProfileBtn->setFixedSize(28, 28);
    profileRow->addWidget(m_addProfileBtn);

    m_renameProfileBtn = new QPushButton(QIcon(":/assets/document-gear.png"), "", this);
    m_renameProfileBtn->setToolTip(tr("Rename selected profile"));
    m_renameProfileBtn->setFixedSize(28, 28);
    profileRow->addWidget(m_renameProfileBtn);

    m_deleteProfileBtn = new QPushButton(QIcon(":/assets/cross.png"), "", this);
    m_deleteProfileBtn->setToolTip(tr("Delete profile"));
    m_deleteProfileBtn->setFixedSize(28, 28);
    profileRow->addWidget(m_deleteProfileBtn);

    m_exportStyleBtn = new QPushButton(QIcon(":/assets/disk.png"), "", this);
    m_exportStyleBtn->setToolTip(tr("Export all report styles to a file"));
    m_exportStyleBtn->setFixedSize(28, 28);
    profileRow->addWidget(m_exportStyleBtn);

    m_importStyleBtn = new QPushButton(QIcon(":/assets/folder-open.png"), "", this);
    m_importStyleBtn->setToolTip(tr("Import report styles from a file"));
    m_importStyleBtn->setFixedSize(28, 28);
    profileRow->addWidget(m_importStyleBtn);

    // Scroll area for settings controls
    QScrollArea *scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    QWidget *settingsWidget = new QWidget(scrollArea);
    QVBoxLayout *settingsLayout = new QVBoxLayout(settingsWidget);
    settingsLayout->setContentsMargins(0, 4, 0, 4);

    // --- Image section ---
    QGroupBox *imageGroup = new QGroupBox(tr("Header Image"), settingsWidget);
    QVBoxLayout *imageLayout = new QVBoxLayout(imageGroup);

    QHBoxLayout *imageRow = new QHBoxLayout();
    m_imagePreview = new QLabel(imageGroup);
    m_imagePreview->setFixedSize(64, 64);
    m_imagePreview->setAlignment(Qt::AlignCenter);
    m_imagePreview->setStyleSheet("border: 1px solid #555; background-color: #2a2a2a;");
    imageRow->addWidget(m_imagePreview);

    m_loadImageBtn = new QPushButton(tr("Load Image..."), imageGroup);
    m_loadImageBtn->setToolTip(tr("Select a logo image shown in the report header"));
    imageRow->addWidget(m_loadImageBtn);
    imageRow->addStretch();
    imageLayout->addLayout(imageRow);

    settingsLayout->addWidget(imageGroup);

    // --- Colors section ---
    QGroupBox *colorsGroup = new QGroupBox(tr("Colors"), settingsWidget);
    QGridLayout *colorsLayout = new QGridLayout(colorsGroup);
    colorsLayout->setColumnStretch(1, 1);

    // Create color buttons with reset buttons
    colorsLayout->addWidget(new QLabel(tr("Primary Font Color:"), colorsGroup), 0, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("PRIMARY_FONT_COLOR", m_colorBtnPrimaryFont, m_resetBtnPrimaryFont), 0, 1);

    colorsLayout->addWidget(new QLabel(tr("Secondary Font Color:"), colorsGroup), 1, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("SECONDARY_FONT_COLOR", m_colorBtnSecondaryFont, m_resetBtnSecondaryFont), 1, 1);

    colorsLayout->addWidget(new QLabel(tr("Instrument ID Label Font Color:"), colorsGroup), 2, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("INSTRUMENT_ID_LABEL_FONT_COLOR", m_colorBtnInstrumentIdLabel, m_resetBtnInstrumentIdLabel), 2, 1);

    colorsLayout->addWidget(new QLabel(tr("Instrument ID Value Font Color:"), colorsGroup), 3, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("INSTRUMENT_ID_VALUE_FONT_COLOR", m_colorBtnInstrumentIdValue, m_resetBtnInstrumentIdValue), 3, 1);

    colorsLayout->addWidget(new QLabel(tr("Instrument ID Divider Font Color:"), colorsGroup), 4, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("INSTRUMENT_ID_DIVIDER_FONT_COLOR", m_colorBtnInstrumentIdDivider, m_resetBtnInstrumentIdDivider), 4, 1);

    colorsLayout->addWidget(new QLabel(tr("Values Font Color:"), colorsGroup), 5, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("VALUES_1_FONT_COLOR", m_colorBtnValues1, m_resetBtnValues1), 5, 1);

    colorsLayout->addWidget(new QLabel(tr("Table Background Color:"), colorsGroup), 6, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("TABLE_BG_COLOR", m_colorBtnTableBg, m_resetBtnTableBg), 6, 1);

    colorsLayout->addWidget(new QLabel(tr("Curtains Data Table Background:"), colorsGroup), 7, 0);
    colorsLayout->addWidget(makeColorButtonWithReset("CURTAINS_DATA_TABLE_BG_COLOR", m_colorBtnCurtainsBg, m_resetBtnCurtainsBg), 7, 1);

    settingsLayout->addWidget(colorsGroup);

    // --- Font & Padding section ---
    QGroupBox *fontGroup = new QGroupBox(tr("Font and Padding"), settingsWidget);
    QGridLayout *fontLayout = new QGridLayout(fontGroup);
    fontLayout->setColumnStretch(1, 1);

    fontLayout->addWidget(new QLabel(tr("Font Family:"), fontGroup), 0, 0);
    m_fontFamilyCombo = new QComboBox(fontGroup);
    m_fontFamilyCombo->setToolTip(tr("Font family used for text in the report"));
    // Populate with PDF-safe fonts
    QStringList pdfFonts = {
        "Arial",
        "Helvetica",
        "Times New Roman",
        "Times",
        "Courier New",
        "Courier",
        "Verdana",
        "Georgia",
        "Trebuchet MS",
        "Tahoma",
        "Segoe UI",
        "Calibri",
        "Cambria",
        "Impact",
        "Comic Sans MS",
        "Palatino Linotype",
        "Garamond",
        "Bookman Old Style",
        "Lucida Console",
        "Lucida Sans Unicode"
    };
    m_fontFamilyCombo->addItems(pdfFonts);
    m_fontFamilyCombo->setEditable(false);
    m_fontFamilyCombo->installEventFilter(this);
    fontLayout->addWidget(m_fontFamilyCombo, 0, 1);

    fontLayout->addWidget(new QLabel(tr("Table Cell Padding (px):"), fontGroup), 1, 0);
    m_paddingSpin = new QSpinBox(fontGroup);
    m_paddingSpin->setRange(0, 50);
    m_paddingSpin->setSingleStep(1);
    m_paddingSpin->setToolTip(tr("Inner padding of report table cells, in pixels"));
    m_paddingSpin->installEventFilter(this);
    fontLayout->addWidget(m_paddingSpin, 1, 1);

    // Text scaling fields (percentages) live in the same group
    fontLayout->addWidget(new QLabel(tr("Global Font Scale (%):"), fontGroup), 2, 0);
    m_globalScaleSpin = new QSpinBox(fontGroup);
    m_globalScaleSpin->setRange(25, 400);
    m_globalScaleSpin->setSingleStep(5);
    m_globalScaleSpin->setSuffix(" %");
    m_globalScaleSpin->setValue(100);
    m_globalScaleSpin->setToolTip(tr("Global text scale for the whole report, relative to the default sizes"));
    m_globalScaleSpin->installEventFilter(this);
    fontLayout->addWidget(m_globalScaleSpin, 2, 1);

    const QVector<QPair<QString, QString>> regionScaleFields = {
        { tr("Header Font Scale (%):"),         QStringLiteral("HEADER_FONT_SCALE") },
        { tr("Instrument Id Font Scale (%):"),  QStringLiteral("INSTRUMENT_ID_FONT_SCALE") },
        { tr("Shutter Speeds Font Scale (%):"), QStringLiteral("SHUTTER_SPEEDS_FONT_SCALE") },
        { tr("Curtain Table Font Scale (%):"),  QStringLiteral("CURTAIN_TABLE_FONT_SCALE") },
        { tr("Status Block Font Scale (%):"),   QStringLiteral("STATUS_BLOCK_FONT_SCALE") },
        { tr("Remarks Font Scale (%):"),        QStringLiteral("REMARKS_FONT_SCALE") },
        { tr("Footer Font Scale (%):"),         QStringLiteral("FOOTER_FONT_SCALE") },
    };

    int scaleRow = 3;
    for (const QPair<QString, QString> &field : regionScaleFields) {
        fontLayout->addWidget(new QLabel(field.first, fontGroup), scaleRow, 0);

        QSpinBox *spin = new QSpinBox(fontGroup);
        spin->setRange(25, 400);
        spin->setSingleStep(5);
        spin->setSuffix(" %");
        spin->setValue(100);
        spin->setToolTip(tr("Scale for this report section, relative to the global font scale"));
        spin->installEventFilter(this);
        fontLayout->addWidget(spin, scaleRow, 1);

        m_regionScaleSpins.insert(field.second, spin);
        connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this,
                [this, key = field.second](int value) { onRegionFontScaleChanged(key, value); });
        ++scaleRow;
    }

    settingsLayout->addWidget(fontGroup);

    // --- Measurement charts section ---
    QGroupBox *chartsGroup = new QGroupBox(tr("Measurement Charts"), settingsWidget);
    QGridLayout *chartsLayout = new QGridLayout(chartsGroup);
    chartsLayout->setColumnStretch(1, 1);

    // Builds a color button + reset button registered under a chart style key.
    auto makeChartColorRow = [this](const QString &key) -> QWidget * {
        QWidget *container = new QWidget(this);
        QHBoxLayout *layout = new QHBoxLayout(container);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);

        QPushButton *colorBtn = new QPushButton(container);
        colorBtn->setMinimumHeight(28);
        colorBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        colorBtn->setCursor(Qt::PointingHandCursor);
        colorBtn->setToolTip(tr("Select the chart color"));
        connect(colorBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onChartColorButtonClicked);
        // The swatch stretches to the left edge (lining up with the spin boxes),
        // while the reset button stays pinned to the right edge.
        layout->addWidget(colorBtn, 1);

        QPushButton *resetBtn = new QPushButton(QIcon(":/assets/refresh.png"), "", container);
        resetBtn->setFixedSize(28, 28);
        resetBtn->setToolTip(tr("Reset to previous value"));
        resetBtn->setStyleSheet("QPushButton { font-size: 14px; padding: 0; }");
        resetBtn->setCursor(Qt::PointingHandCursor);
        connect(resetBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onChartColorResetClicked);
        layout->addWidget(resetBtn);

        m_chartColorButtons.insert(key, colorBtn);
        m_chartResetButtons.insert(key, resetBtn);
        return container;
    };

    // Builds a size/width spin box registered under a chart style key.
    auto makeChartSizeSpin = [this](const QString &key, double minVal, double maxVal,
                                    double defVal, const QString &tooltip) -> QDoubleSpinBox * {
        QDoubleSpinBox *spin = new QDoubleSpinBox(this);
        spin->setRange(minVal, maxVal);
        spin->setSingleStep(0.5);
        spin->setDecimals(2);
        spin->setValue(defVal);
        spin->setToolTip(tooltip);
        spin->installEventFilter(this);
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this, key](double value) { onChartSizeChanged(key, value); });
        m_chartSizeSpins.insert(key, spin);
        return spin;
    };

    int chartRow = 0;
    chartsLayout->addWidget(new QLabel(tr("Charts per row:"), chartsGroup), chartRow, 0);
    m_chartsPerRowSpin = new QSpinBox(chartsGroup);
    m_chartsPerRowSpin->setRange(1, 4);
    m_chartsPerRowSpin->setValue(2);
    m_chartsPerRowSpin->setToolTip(tr("How many charts are placed side by side in the report"));
    m_chartsPerRowSpin->installEventFilter(this);
    chartsLayout->addWidget(m_chartsPerRowSpin, chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Title Font Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("TITLE_FONT_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Title Font Size (pt):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("TITLE_FONT_SIZE", 4.0, 40.0, 7.5,
                                              tr("Chart title font size in points")), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Axis Title Font Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("AXIS_TITLE_FONT_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Axis Title Font Size (pt):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("AXIS_TITLE_FONT_SIZE", 4.0, 40.0, 7.0,
                                              tr("Axis title font size in points")), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Axis Label Font Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("AXIS_LABEL_FONT_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Axis Label Font Size (pt):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("AXIS_LABEL_FONT_SIZE", 4.0, 40.0, 7.0,
                                              tr("Axis value label font size in points")), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Axis Line Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("AXIS_LINE_COLOR"), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Chart Background Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("BACKGROUND_COLOR"), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Value Label Font Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("POINT_LABEL_FONT_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Value Label Font Size (pt):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("POINT_LABEL_FONT_SIZE", 4.0, 40.0, 7.0,
                                              tr("Data point label font size in points")), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Point Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("POINT_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Point Size (px):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("POINT_SIZE", 0.0, 30.0, 5.0,
                                              tr("Data point marker size in pixels")), chartRow, 1);
    ++chartRow;

    chartsLayout->addWidget(new QLabel(tr("Line Color:"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartColorRow("LINE_COLOR"), chartRow, 1);
    ++chartRow;
    chartsLayout->addWidget(new QLabel(tr("Line Width (px):"), chartsGroup), chartRow, 0);
    chartsLayout->addWidget(makeChartSizeSpin("LINE_WIDTH", 0.0, 10.0, 1.6,
                                              tr("Data line thickness in pixels")), chartRow, 1);
    ++chartRow;

    settingsLayout->addWidget(chartsGroup);
    settingsLayout->addStretch();

    scrollArea->setWidget(settingsWidget);
    leftLayout->addWidget(scrollArea, 1);

    splitter->addWidget(leftWidget);

    // ===== RIGHT PANEL: Report preview (top) + chart preview (bottom) =====
    QWidget *rightWidget = new QWidget(this);
    QVBoxLayout *rightLayout = new QVBoxLayout(rightWidget);
    rightLayout->setContentsMargins(8, 8, 8, 8);

    QSplitter *previewSplitter = new QSplitter(Qt::Vertical, rightWidget);

    // Report preview
    QWidget *reportPreviewWidget = new QWidget(previewSplitter);
    QVBoxLayout *reportPreviewLayout = new QVBoxLayout(reportPreviewWidget);
    reportPreviewLayout->setContentsMargins(0, 0, 0, 0);

    QLabel *previewTitle = new QLabel(tr("Report Preview"), reportPreviewWidget);
    previewTitle->setStyleSheet("font-weight: bold; font-size: 13px; margin-bottom: 4px;");
    reportPreviewLayout->addWidget(previewTitle);

    m_previewBrowser = new QTextBrowser(reportPreviewWidget);
    m_previewBrowser->setOpenExternalLinks(false);
    reportPreviewLayout->addWidget(m_previewBrowser, 1);

    // Chart preview
    QWidget *chartPreviewWidget = new QWidget(previewSplitter);
    QVBoxLayout *chartPreviewLayout = new QVBoxLayout(chartPreviewWidget);
    chartPreviewLayout->setContentsMargins(0, 0, 0, 0);

    QLabel *chartPreviewTitle = new QLabel(tr("Chart Preview"), chartPreviewWidget);
    chartPreviewTitle->setStyleSheet("font-weight: bold; font-size: 13px; margin-bottom: 4px;");
    chartPreviewLayout->addWidget(chartPreviewTitle);

    QScrollArea *chartPreviewScroll = new QScrollArea(chartPreviewWidget);
    chartPreviewScroll->setWidgetResizable(true);
    chartPreviewScroll->setFrameShape(QFrame::NoFrame);
    m_chartPreviewHost = new QWidget(chartPreviewScroll);
    m_chartPreviewLayout = new QGridLayout(m_chartPreviewHost);
    m_chartPreviewLayout->setContentsMargins(4, 4, 4, 4);
    m_chartPreviewLayout->setSpacing(6);
    chartPreviewScroll->setWidget(m_chartPreviewHost);
    chartPreviewLayout->addWidget(chartPreviewScroll, 1);

    previewSplitter->addWidget(reportPreviewWidget);
    previewSplitter->addWidget(chartPreviewWidget);
    previewSplitter->setSizes({380, 260});

    rightLayout->addWidget(previewSplitter, 1);

    splitter->addWidget(rightWidget);
    splitter->setSizes({460, 640});

    // ===== Bottom buttons: OK applies changes, Cancel discards them =====
    QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    mainLayout->addWidget(buttonBox);
    // OK persists the in-memory configs to disk; Cancel closes without saving.
    connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &ReportSettingsDialog::discardChangesAndClose);

    // ===== Connections =====
    connect(m_profileCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ReportSettingsDialog::onProfileComboChanged);
    connect(m_addProfileBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onAddProfileClicked);
    connect(m_renameProfileBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onRenameProfileClicked);
    connect(m_deleteProfileBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onDeleteProfileClicked);
    connect(m_exportStyleBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onExportStyleClicked);
    connect(m_importStyleBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onImportStyleClicked);
    connect(m_loadImageBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onLoadImageClicked);
    connect(m_fontFamilyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ReportSettingsDialog::onFontFamilyComboChanged);
    connect(m_globalScaleSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ReportSettingsDialog::onGlobalFontScaleChanged);
    connect(m_paddingSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ReportSettingsDialog::onPaddingChanged);
    connect(m_chartsPerRowSpin, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &ReportSettingsDialog::onChartsPerRowChanged);

    // Populate combo and load the last profile the user selected, if still available
    populateProfileCombo();
    int initialIndex = 0;
    if (m_configs.size() > 0) {
        const QString lastProfile = QSettings().value("lastReportStyleProfile").toString();
        if (!lastProfile.isEmpty()) {
            const int lastIndex = m_profileCombo->findText(lastProfile);
            if (lastIndex >= 0) {
                initialIndex = lastIndex;
            }
        }
        m_profileCombo->setCurrentIndex(initialIndex);
        onProfileComboChanged(initialIndex);
    }

    if (!m_configLoadWarning.isEmpty()) {
        QMessageBox::warning(this, tr("Report Style"), m_configLoadWarning);
        m_configLoadWarning.clear();
    }
}

ReportSettingsDialog::~ReportSettingsDialog()
{
}

bool ReportSettingsDialog::eventFilter(QObject *watched, QEvent *event)
{
    // Prevent the mouse wheel from accidentally changing values in spin boxes
    // and drop-downs: the user must focus the field and pick a value explicitly.
    if (event->type() == QEvent::Wheel
        && (qobject_cast<QAbstractSpinBox *>(watched) || qobject_cast<QComboBox *>(watched))) {
        event->ignore();
        return true;
    }
    return QDialog::eventFilter(watched, event);
}

void ReportSettingsDialog::loadConfigs()
{
    bool userFileInvalid = false;
    m_configs = ReportStyleStore::loadMergedProfiles(&userFileInvalid);

    if (userFileInvalid) {
        // Keep the dialog usable and let OK overwrite the broken user file.
        m_dirty = true;
        m_configLoadWarning = tr("The user report style file is invalid. Custom profiles could not be loaded.");
    }

    if (m_configs.isEmpty())
        m_configs.append(defaultReportProfile());
}

void ReportSettingsDialog::saveConfigs()
{
    // Changes are kept in memory only and written to disk when the user presses
    // OK (see accept()). This lets Cancel discard all pending edits.
    m_dirty = true;
}

bool ReportSettingsDialog::writeConfigsToDisk()
{
    // User profiles only: the default profile ships with the application and
    // must never be written to the user settings file.
    QString errorPath;
    if (!ReportStyleStore::saveUserProfiles(m_configs, &errorPath)) {
        QMessageBox::warning(this, tr("Error"), tr("Cannot save report style configs:\n%1").arg(errorPath));
        return false;
    }

    return true;
}

void ReportSettingsDialog::accept()
{
    // OK: persist every changed, created and deleted profile in one go.
    if (m_dirty) {
        if (!writeConfigsToDisk())
            return;
        m_dirty = false;
    }
    QDialog::accept();
}

void ReportSettingsDialog::reject()
{
    // Closing via the window (X) or the Esc key: if there are unsaved changes,
    // offer to save, discard or keep editing first.
    if (m_dirty) {
        switch (promptUnsavedChanges()) {
        case ChoiceSave:
            accept(); // Persist to disk and close.
            return;
        case ChoiceKeepEditing:
            return;   // Stay open.
        case ChoiceDiscard:
            break;    // Fall through to discard and close.
        }
    }

    discardChangesAndClose();
}

void ReportSettingsDialog::discardChangesAndClose()
{
    // Nothing was written to disk while editing, so the on-disk file is still
    // intact: created profiles are not saved, deleted ones stay, edited ones
    // revert. Restore the in-memory state and the "last selected profile"
    // preference captured when the dialog was opened.
    m_configs = m_configsSnapshot;
    m_dirty = false;

    QSettings settings;
    if (m_originalLastProfile.isValid())
        settings.setValue("lastReportStyleProfile", m_originalLastProfile);
    else
        settings.remove("lastReportStyleProfile");

    QDialog::reject();
}

ReportSettingsDialog::UnsavedChoice ReportSettingsDialog::promptUnsavedChanges() const
{
    QMessageBox box(const_cast<ReportSettingsDialog *>(this));
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(tr("Unsaved Changes"));
    box.setText(tr("You have unsaved changes to the report styles."));
    box.setInformativeText(tr("Save them before closing?"));
    QPushButton *saveBtn = box.addButton(tr("Save"), QMessageBox::AcceptRole);
    QPushButton *discardBtn = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    box.addButton(tr("Keep editing"), QMessageBox::RejectRole);
    box.setDefaultButton(saveBtn);
    box.exec();

    QAbstractButton *clicked = box.clickedButton();
    if (clicked == saveBtn)
        return ChoiceSave;
    if (clicked == discardBtn)
        return ChoiceDiscard;
    return ChoiceKeepEditing;
}

void ReportSettingsDialog::populateProfileCombo()
{
    m_profileCombo->blockSignals(true);
    m_profileCombo->clear();
    for (int i = 0; i < m_configs.size(); ++i) {
        QJsonObject obj = m_configs[i].toObject();
        m_profileCombo->addItem(obj["reportStyleName"].toString());
    }
    m_profileCombo->blockSignals(false);
}

void ReportSettingsDialog::updateColorFromProfile(const QString &key, const QString &color)
{
    if (key == "PRIMARY_FONT_COLOR") { m_colorPrimaryFont = color; m_prevColorPrimaryFont = color; updateColorButtonColor(m_colorBtnPrimaryFont, color); }
    else if (key == "SECONDARY_FONT_COLOR") { m_colorSecondaryFont = color; m_prevColorSecondaryFont = color; updateColorButtonColor(m_colorBtnSecondaryFont, color); }
    else if (key == "INSTRUMENT_ID_LABEL_FONT_COLOR") { m_colorInstrumentIdLabel = color; m_prevColorInstrumentIdLabel = color; updateColorButtonColor(m_colorBtnInstrumentIdLabel, color); }
    else if (key == "INSTRUMENT_ID_VALUE_FONT_COLOR") { m_colorInstrumentIdValue = color; m_prevColorInstrumentIdValue = color; updateColorButtonColor(m_colorBtnInstrumentIdValue, color); }
    else if (key == "INSTRUMENT_ID_DIVIDER_FONT_COLOR") { m_colorInstrumentIdDivider = color; m_prevColorInstrumentIdDivider = color; updateColorButtonColor(m_colorBtnInstrumentIdDivider, color); }
    else if (key == "VALUES_1_FONT_COLOR") { m_colorValues1 = color; m_prevColorValues1 = color; updateColorButtonColor(m_colorBtnValues1, color); }
    else if (key == "TABLE_BG_COLOR") { m_colorTableBg = color; m_prevColorTableBg = color; updateColorButtonColor(m_colorBtnTableBg, color); }
    else if (key == "CURTAINS_DATA_TABLE_BG_COLOR") { m_colorCurtainsBg = color; m_prevColorCurtainsBg = color; updateColorButtonColor(m_colorBtnCurtainsBg, color); }
}

void ReportSettingsDialog::saveColorToProfile(const QString &key, const QString &color)
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size()) return;

    // When the default profile is selected and the value did not actually change,
    // do nothing (never materialize a profile for a no-op edit such as Reset).
    if (isCurrentProfileDefault()) {
        QJsonObject defColors = m_configs[m_currentIndex].toObject()["colors"].toObject();
        if (defColors[key].toString() == color)
            return;
    }

    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    QJsonObject profile = m_configs[m_currentIndex].toObject();
    QJsonObject colors = profile["colors"].toObject();
    colors[key] = color;
    profile["colors"] = colors;
    m_configs[m_currentIndex] = profile;
    saveConfigs();
}

void ReportSettingsDialog::loadProfileToControls(int index)
{
    if (index < 0 || index >= m_configs.size()) {
        clearControls();
        return;
    }

    QJsonObject profile = m_configs[index].toObject();

    // Image
    m_currentImageBase64 = profile["HEADER_IMAGE_BASE64"].toString();
    updateImagePreview(m_currentImageBase64);

    // Text scaling (percentages)
    m_globalScaleSpin->blockSignals(true);
    m_globalScaleSpin->setValue(qBound(25, profile["GLOBAL_FONT_SCALE"].toInt(100), 400));
    m_globalScaleSpin->blockSignals(false);

    for (auto it = m_regionScaleSpins.begin(); it != m_regionScaleSpins.end(); ++it) {
        QSpinBox *spin = it.value();
        spin->blockSignals(true);
        spin->setValue(qBound(25, profile[it.key()].toInt(100), 400));
        spin->blockSignals(false);
    }

    // Padding (integer)
    QString paddingStr = profile["TABLE_CELL_PADDING"].toString("5px");
    paddingStr.remove("px", Qt::CaseInsensitive);
    m_currentPadding = qBound(0, (int)paddingStr.toDouble(), 50);
    m_paddingSpin->blockSignals(true);
    m_paddingSpin->setValue(m_currentPadding);
    m_paddingSpin->blockSignals(false);

    // Colors
    QJsonObject colors = profile["colors"].toObject();
    updateColorFromProfile("PRIMARY_FONT_COLOR", colors["PRIMARY_FONT_COLOR"].toString("#f0ead8"));
    updateColorFromProfile("SECONDARY_FONT_COLOR", colors["SECONDARY_FONT_COLOR"].toString("#c8a96e"));
    updateColorFromProfile("INSTRUMENT_ID_LABEL_FONT_COLOR", colors["INSTRUMENT_ID_LABEL_FONT_COLOR"].toString("#777770"));
    updateColorFromProfile("INSTRUMENT_ID_VALUE_FONT_COLOR", colors["INSTRUMENT_ID_VALUE_FONT_COLOR"].toString("#1a1a1e"));
    updateColorFromProfile("INSTRUMENT_ID_DIVIDER_FONT_COLOR", colors["INSTRUMENT_ID_DIVIDER_FONT_COLOR"].toString("#2c2518"));
    updateColorFromProfile("VALUES_1_FONT_COLOR", colors["VALUES_1_FONT_COLOR"].toString("#1a1a1e"));
    updateColorFromProfile("TABLE_BG_COLOR", colors["TABLE_BG_COLOR"].toString("#faf8f4"));
    updateColorFromProfile("CURTAINS_DATA_TABLE_BG_COLOR", colors["CURTAINS_DATA_TABLE_BG_COLOR"].toString("#faf8f4"));

    // Font family (combo)
    m_currentFontFamily = colors["FONT_FAMILY"].toString("Arial");
    m_fontFamilyCombo->blockSignals(true);
    int comboIdx = m_fontFamilyCombo->findText(m_currentFontFamily);
    if (comboIdx >= 0) {
        m_fontFamilyCombo->setCurrentIndex(comboIdx);
    } else {
        // If the stored font is not in the list, add it temporarily
        m_fontFamilyCombo->addItem(m_currentFontFamily);
        m_fontFamilyCombo->setCurrentIndex(m_fontFamilyCombo->count() - 1);
    }
    m_fontFamilyCombo->blockSignals(false);

    // Measurement chart settings
    loadChartSettingsToControls(profile);
}

void ReportSettingsDialog::clearControls()
{
    m_currentImageBase64.clear();
    updateImagePreview("");
    m_globalScaleSpin->blockSignals(true);
    m_globalScaleSpin->setValue(100);
    m_globalScaleSpin->blockSignals(false);
    for (QSpinBox *spin : m_regionScaleSpins) {
        spin->blockSignals(true);
        spin->setValue(100);
        spin->blockSignals(false);
    }
    m_paddingSpin->blockSignals(true);
    m_paddingSpin->setValue(5);
    m_paddingSpin->blockSignals(false);
    m_fontFamilyCombo->blockSignals(true);
    m_fontFamilyCombo->setCurrentIndex(0); // Arial
    m_fontFamilyCombo->blockSignals(false);
    updateColorFromProfile("PRIMARY_FONT_COLOR", "#000000");
    updateColorFromProfile("SECONDARY_FONT_COLOR", "#000000");
    updateColorFromProfile("INSTRUMENT_ID_LABEL_FONT_COLOR", "#000000");
    updateColorFromProfile("INSTRUMENT_ID_VALUE_FONT_COLOR", "#000000");
    updateColorFromProfile("INSTRUMENT_ID_DIVIDER_FONT_COLOR", "#000000");
    updateColorFromProfile("VALUES_1_FONT_COLOR", "#000000");
    updateColorFromProfile("TABLE_BG_COLOR", "#000000");
    updateColorFromProfile("CURTAINS_DATA_TABLE_BG_COLOR", "#000000");
    clearChartSettingsControls();
}

void ReportSettingsDialog::setControlsEnabled(bool enabled)
{
    m_loadImageBtn->setEnabled(enabled);
    m_fontFamilyCombo->setEnabled(enabled);
    m_globalScaleSpin->setEnabled(enabled);
    for (QSpinBox *spin : m_regionScaleSpins)
        spin->setEnabled(enabled);
    m_paddingSpin->setEnabled(enabled);
    m_colorBtnPrimaryFont->setEnabled(enabled);
    m_colorBtnSecondaryFont->setEnabled(enabled);
    m_colorBtnInstrumentIdLabel->setEnabled(enabled);
    m_colorBtnInstrumentIdValue->setEnabled(enabled);
    m_colorBtnInstrumentIdDivider->setEnabled(enabled);
    m_colorBtnValues1->setEnabled(enabled);
    m_colorBtnTableBg->setEnabled(enabled);
    m_colorBtnCurtainsBg->setEnabled(enabled);
    m_resetBtnPrimaryFont->setEnabled(enabled);
    m_resetBtnSecondaryFont->setEnabled(enabled);
    m_resetBtnInstrumentIdLabel->setEnabled(enabled);
    m_resetBtnInstrumentIdValue->setEnabled(enabled);
    m_resetBtnInstrumentIdDivider->setEnabled(enabled);
    m_resetBtnValues1->setEnabled(enabled);
    m_resetBtnTableBg->setEnabled(enabled);
    m_resetBtnCurtainsBg->setEnabled(enabled);
    setChartControlsEnabled(enabled);
}

void ReportSettingsDialog::onProfileComboChanged(int index)
{
    m_currentIndex = index;

    if (index < 0 || index >= m_configs.size()) return;

    // Remember the selected profile so it is preselected next time the dialog opens
    rememberCurrentProfile();

    // Load profile to controls
    loadProfileToControls(index);

    // Update profile row state (warning, delete/rename enablement).
    // The default profile is editable too: editing it auto-creates a user profile.
    updateProfileControlsState();

    // Update preview
    updatePreview();
    updateChartPreview();
}

bool ReportSettingsDialog::isCurrentProfileDefault() const
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size())
        return false;
    return m_configs[m_currentIndex].toObject()["reportStyleName"].toString() == "Default Report Style";
}

QString ReportSettingsDialog::generateUnnamedProfileName() const
{
    QSet<QString> names;
    for (int i = 0; i < m_configs.size(); ++i)
        names.insert(m_configs[i].toObject()["reportStyleName"].toString());

    int counter = 1;
    QString name = QString("Unnamed user profile %1").arg(counter);
    while (names.contains(name)) {
        ++counter;
        name = QString("Unnamed user profile %1").arg(counter);
    }
    return name;
}

void ReportSettingsDialog::updateProfileControlsState()
{
    const bool isDefault = isCurrentProfileDefault();

    m_warningLabel->setVisible(isDefault);

    // Editing is always allowed; the default profile is materialized into a copy on change
    setControlsEnabled(true);

    // Default profile itself cannot be deleted or renamed
    m_deleteProfileBtn->setEnabled(!isDefault);
    m_renameProfileBtn->setEnabled(!isDefault);
}

int ReportSettingsDialog::ensureEditableProfile()
{
    if (!isCurrentProfileDefault())
        return m_currentIndex;

    // Materialize a real user profile as a copy of the default, then switch to it.
    QJsonObject newProfile = m_configs[m_currentIndex].toObject();
    newProfile["reportStyleName"] = generateUnnamedProfileName();
    m_configs.append(newProfile);
    const int newIndex = m_configs.size() - 1;
    saveConfigs();

    // Rebuild the combo list and select the new profile WITHOUT triggering a reload,
    // so the values already edited in the controls are preserved.
    populateProfileCombo();
    {
        QSignalBlocker blocker(m_profileCombo);
        m_profileCombo->setCurrentIndex(newIndex);
    }
    m_currentIndex = newIndex;

    updateProfileControlsState();
    rememberCurrentProfile();
    return newIndex;
}

void ReportSettingsDialog::rememberCurrentProfile()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size())
        return;

    const QString name = m_configs[m_currentIndex].toObject()["reportStyleName"].toString();
    if (name.isEmpty())
        return;

    QSettings settings;
    settings.setValue("lastReportStyleProfile", name);
}

bool ReportSettingsDialog::promptProfileName(const QString &title, const QString &initialName, QString &outName)
{
    QDialog dialog(this);
    dialog.setWindowTitle(title);
    dialog.setMinimumWidth(300);

    QVBoxLayout *layout = new QVBoxLayout(&dialog);
    layout->addWidget(new QLabel(tr("Profile name:"), &dialog));

    QLineEdit *nameEdit = new QLineEdit(initialName, &dialog);
    layout->addWidget(nameEdit);

    QDialogButtonBox *buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttonBox);
    connect(buttonBox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    if (dialog.exec() != QDialog::Accepted)
        return false;

    const QString name = nameEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::critical(this, tr("Error"), tr("Profile name cannot be empty."));
        return false;
    }

    outName = name;
    return true;
}

void ReportSettingsDialog::onAddProfileClicked()
{
    QString name;
    if (!promptProfileName(tr("Create New Profile"), QString(), name))
        return;

    // Check for duplicate names
    for (int i = 0; i < m_configs.size(); ++i) {
        if (m_configs[i].toObject()["reportStyleName"].toString() == name) {
            QMessageBox::critical(this, tr("Error"), tr("A profile with this name already exists."));
            return;
        }
    }

    // Create new profile based on current one
    QJsonObject newProfile;
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        newProfile = m_configs[m_currentIndex].toObject();
    }
    newProfile["reportStyleName"] = name;

    m_configs.append(newProfile);
    saveConfigs();

    populateProfileCombo();
    int newIndex = m_configs.size() - 1;
    m_profileCombo->setCurrentIndex(newIndex);
}

void ReportSettingsDialog::onRenameProfileClicked()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size())
        return;

    if (isCurrentProfileDefault()) {
        QMessageBox::warning(this, tr("Cannot Rename"),
                             tr("The default profile cannot be renamed."));
        return;
    }

    const QString currentName = m_configs[m_currentIndex].toObject()["reportStyleName"].toString();

    QString newName;
    if (!promptProfileName(tr("Rename Profile"), currentName, newName))
        return;

    if (newName == currentName)
        return;

    // Check for duplicate names (excluding the profile being renamed)
    for (int i = 0; i < m_configs.size(); ++i) {
        if (i == m_currentIndex)
            continue;
        if (m_configs[i].toObject()["reportStyleName"].toString() == newName) {
            QMessageBox::critical(this, tr("Error"), tr("A profile with this name already exists."));
            return;
        }
    }

    QJsonObject profile = m_configs[m_currentIndex].toObject();
    profile["reportStyleName"] = newName;
    m_configs[m_currentIndex] = profile;
    saveConfigs();
    rememberCurrentProfile();

    // Refresh the combo label while keeping the same selection (no reload)
    populateProfileCombo();
    {
        QSignalBlocker blocker(m_profileCombo);
        m_profileCombo->setCurrentIndex(m_currentIndex);
    }
}

void ReportSettingsDialog::onExportStyleClicked()
{
    QString lastDir = QSettings().value("lastReportStyleDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists())
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    const QString defaultPath = QDir(lastDir).filePath("ST-2_styles.json");
    const QString filePath = QFileDialog::getSaveFileName(
        this, tr("Export Report Styles"), defaultPath, tr("JSON Files (*.json)"));
    if (filePath.isEmpty())
        return;

    // Export every profile in one file; the built-in defaults are included so
    // the file is self-contained, and the import side skips them.
    QJsonObject root;
    root["appVersion"] = QCoreApplication::applicationVersion();
    root["styleFormatVersion"] = 2;
    root["profiles"] = m_configs;

    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Error"),
                             tr("Cannot save the report styles to:\n%1").arg(filePath));
        return;
    }

    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        QMessageBox::warning(this, tr("Error"),
                             tr("Cannot save the report styles to:\n%1").arg(filePath));
        return;
    }

    QSettings().setValue("lastReportStyleDir", QFileInfo(filePath).absolutePath());
    QMessageBox::information(this, tr("Styles Exported"),
                             tr("%1 report style(s) exported to:\n%2")
                                 .arg(m_configs.size())
                                 .arg(QDir::toNativeSeparators(filePath)));
}

void ReportSettingsDialog::onImportStyleClicked()
{
    QString lastDir = QSettings().value("lastReportStyleDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists())
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);

    const QString filePath = QFileDialog::getOpenFileName(
        this, tr("Import Report Styles"), lastDir, tr("JSON Files (*.json);;All Files (*)"));
    if (filePath.isEmpty())
        return;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Error"),
                             tr("Cannot open the report style file:\n%1").arg(filePath));
        return;
    }

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();

    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        QMessageBox::critical(this, tr("Error"),
                              tr("The selected file is not a valid report style."));
        return;
    }

    const QJsonObject root = doc.object();
    const int styleFormatVersion = root.value("styleFormatVersion").toInt(1);
    if (styleFormatVersion > 2) {
        QMessageBox::warning(
            this, tr("Incompatible Style"),
            tr("These styles were created by a newer application version and cannot be loaded."));
        return;
    }

    // Accept the multi-profile export and the legacy single-profile files
    // (wrapped in "profile" or a bare profile object).
    QJsonArray profiles;
    if (root.value("profiles").isArray()) {
        profiles = root.value("profiles").toArray();
    } else if (root.value("profile").isObject()) {
        profiles.append(root.value("profile"));
    } else {
        profiles.append(root);
    }

    const QString sourceVersion = root.value("appVersion").toString();
    if (!sourceVersion.isEmpty()
        && sourceVersion != QCoreApplication::applicationVersion()) {
        QMessageBox::information(
            this, tr("Style Version"),
            tr("These styles were created with application version %1. They will be loaded as is.")
                .arg(sourceVersion));
    }

    // Built-in profiles ship with the application and are merged back on every
    // load, so they are skipped on import.
    const QStringList defaultNames = ReportStyleStore::defaultProfileNames();
    QVector<QJsonObject> candidates;
    int skippedBuiltIn = 0;
    for (const QJsonValue &value : profiles) {
        QJsonObject profile = value.toObject();
        const QString name = profile.value("reportStyleName").toString().trimmed();
        if (name.isEmpty())
            continue;
        if (name == "Default Report Style" || defaultNames.contains(name)) {
            ++skippedBuiltIn;
            continue;
        }
        profile["reportStyleName"] = name;
        candidates.append(profile);
    }

    if (candidates.isEmpty()) {
        QMessageBox::information(this, tr("No Styles Loaded"),
                                 tr("The file does not contain any user report styles."));
        return;
    }

    // Ask once whether existing profiles with the same names may be replaced.
    QStringList conflictingNames;
    for (const QJsonObject &profile : candidates) {
        const QString name = profile.value("reportStyleName").toString();
        for (const QJsonValue &existing : m_configs) {
            if (existing.toObject().value("reportStyleName").toString() == name) {
                conflictingNames.append(name);
                break;
            }
        }
    }
    bool replaceExisting = false;
    if (!conflictingNames.isEmpty()) {
        replaceExisting = QMessageBox::question(
                              this, tr("Profiles Exist"),
                              tr("These profiles already exist and can be replaced:\n%1")
                                  .arg(conflictingNames.join("\n")),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes)
                          == QMessageBox::Yes;
    }

    int added = 0;
    int replaced = 0;
    int kept = 0;
    int firstIndex = -1;
    for (const QJsonObject &profile : candidates) {
        const QString name = profile.value("reportStyleName").toString();
        int existingIndex = -1;
        for (int i = 0; i < m_configs.size(); ++i) {
            if (m_configs[i].toObject().value("reportStyleName").toString() == name) {
                existingIndex = i;
                break;
            }
        }

        if (existingIndex >= 0) {
            if (replaceExisting) {
                m_configs[existingIndex] = profile;
                ++replaced;
                if (firstIndex < 0)
                    firstIndex = existingIndex;
            } else {
                ++kept;
            }
            continue;
        }

        m_configs.append(profile);
        ++added;
        if (firstIndex < 0)
            firstIndex = m_configs.size() - 1;
    }

    if (added == 0 && replaced == 0) {
        QMessageBox::information(this, tr("Nothing Imported"),
                                 tr("All profiles in the file already exist and were kept unchanged."));
        return;
    }

    saveConfigs();
    populateProfileCombo();
    m_profileCombo->setCurrentIndex(firstIndex);
    onProfileComboChanged(firstIndex);

    QSettings().setValue("lastReportStyleDir", QFileInfo(filePath).absolutePath());

    QString summary = tr("%1 profile(s) added, %2 replaced.").arg(added).arg(replaced);
    if (kept > 0)
        summary += "\n" + tr("%1 existing profile(s) kept unchanged.").arg(kept);
    if (skippedBuiltIn > 0)
        summary += "\n" + tr("%1 built-in profile(s) skipped.").arg(skippedBuiltIn);
    QMessageBox::information(this, tr("Styles Imported"), summary);
}

void ReportSettingsDialog::onDeleteProfileClicked()
{
    int index = m_profileCombo->currentIndex();
    if (index < 0 || index >= m_configs.size()) return;

    QString name = m_configs[index].toObject()["reportStyleName"].toString();

    if (name == "Default Report Style") {
        QMessageBox::warning(this, tr("Cannot Delete"), tr("The default profile cannot be deleted."));
        return;
    }

    QMessageBox::StandardButton reply = QMessageBox::question(
        this, tr("Confirm Deletion"),
        tr("Are you sure you want to delete the profile \"%1\"?").arg(name),
        QMessageBox::Yes | QMessageBox::No);

    if (reply == QMessageBox::Yes) {
        m_configs.removeAt(index);
        saveConfigs();
        populateProfileCombo();
        if (m_configs.size() > 0) {
            int newIndex = qMin(index, m_configs.size() - 1);
            m_profileCombo->setCurrentIndex(newIndex);
            // Force reload and preview update in case setCurrentIndex didn't change the index
            // (e.g., when deleting the last profile and combo stays at the same position)
            onProfileComboChanged(newIndex);
        }
    }
}

void ReportSettingsDialog::onLoadImageClicked()
{
    // Determine the starting directory: use last used dir from settings,
    // or default to the user's Documents location.
    QSettings settings;
    QString lastDir = settings.value("lastImageDir").toString();
    if (lastDir.isEmpty() || !QDir(lastDir).exists()) {
        lastDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    }

    QString fileName = QFileDialog::getOpenFileName(
        this, tr("Load Header Image"), lastDir,
        tr("Image Files (*.png *.jpg *.jpeg *.bmp *.gif *.svg *.webp)"));

    if (fileName.isEmpty()) return;

    // Remember the directory for next time
    QFileInfo fi(fileName);
    settings.setValue("lastImageDir", fi.absolutePath());

    QPixmap pix(fileName);
    if (pix.isNull()) {
        QMessageBox::warning(this, tr("Error"), tr("Cannot load image file:\n%1").arg(fileName));
        return;
    }

    // Scale to 64x64
    QPixmap scaled = pix.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation);

    // Create a 64x64 transparent pixmap and center the scaled image
    QPixmap finalPix(64, 64);
    finalPix.fill(Qt::transparent);
    QPainter painter(&finalPix);
    int x = (64 - scaled.width()) / 2;
    int y = (64 - scaled.height()) / 2;
    painter.drawPixmap(x, y, scaled);
    painter.end();

    // Convert to base64 PNG
    QByteArray byteArray;
    QBuffer buffer(&byteArray);
    buffer.open(QIODevice::WriteOnly);
    finalPix.save(&buffer, "PNG");
    buffer.close();

    m_currentImageBase64 = QString::fromLatin1(byteArray.toBase64());

    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    // Save to current profile
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        QJsonObject profile = m_configs[m_currentIndex].toObject();
        profile["HEADER_IMAGE_BASE64"] = m_currentImageBase64;
        m_configs[m_currentIndex] = profile;
        saveConfigs();
    }

    updateImagePreview(m_currentImageBase64);
    updatePreview();
}

void ReportSettingsDialog::onColorButtonClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    // Determine which color key and current value
    QString key;
    QString *currentColorPtr = nullptr;
    QString *prevColorPtr = nullptr;
    QPushButton *colorBtn = nullptr;

    if (btn == m_colorBtnPrimaryFont) {
        key = "PRIMARY_FONT_COLOR";
        currentColorPtr = &m_colorPrimaryFont;
        prevColorPtr = &m_prevColorPrimaryFont;
        colorBtn = m_colorBtnPrimaryFont;
    } else if (btn == m_colorBtnSecondaryFont) {
        key = "SECONDARY_FONT_COLOR";
        currentColorPtr = &m_colorSecondaryFont;
        prevColorPtr = &m_prevColorSecondaryFont;
        colorBtn = m_colorBtnSecondaryFont;
    } else if (btn == m_colorBtnInstrumentIdLabel) {
        key = "INSTRUMENT_ID_LABEL_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdLabel;
        prevColorPtr = &m_prevColorInstrumentIdLabel;
        colorBtn = m_colorBtnInstrumentIdLabel;
    } else if (btn == m_colorBtnInstrumentIdValue) {
        key = "INSTRUMENT_ID_VALUE_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdValue;
        prevColorPtr = &m_prevColorInstrumentIdValue;
        colorBtn = m_colorBtnInstrumentIdValue;
    } else if (btn == m_colorBtnInstrumentIdDivider) {
        key = "INSTRUMENT_ID_DIVIDER_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdDivider;
        prevColorPtr = &m_prevColorInstrumentIdDivider;
        colorBtn = m_colorBtnInstrumentIdDivider;
    } else if (btn == m_colorBtnValues1) {
        key = "VALUES_1_FONT_COLOR";
        currentColorPtr = &m_colorValues1;
        prevColorPtr = &m_prevColorValues1;
        colorBtn = m_colorBtnValues1;
    } else if (btn == m_colorBtnTableBg) {
        key = "TABLE_BG_COLOR";
        currentColorPtr = &m_colorTableBg;
        prevColorPtr = &m_prevColorTableBg;
        colorBtn = m_colorBtnTableBg;
    } else if (btn == m_colorBtnCurtainsBg) {
        key = "CURTAINS_DATA_TABLE_BG_COLOR";
        currentColorPtr = &m_colorCurtainsBg;
        prevColorPtr = &m_prevColorCurtainsBg;
        colorBtn = m_colorBtnCurtainsBg;
    } else {
        return;
    }

    // Backup current color before opening dialog
    QString backupColor = *currentColorPtr;

    QColor initialColor(currentColorPtr->isEmpty() ? "#000000" : *currentColorPtr);
    QColorDialog *dialog = new QColorDialog(initialColor, this);
    dialog->setWindowTitle(tr("Select Color"));
    dialog->setOption(QColorDialog::DontUseNativeDialog, true);
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Live update: change button color and preview as user moves in the color picker
    connect(dialog, &QColorDialog::currentColorChanged, this, [this, currentColorPtr, colorBtn](const QColor &color) {
        if (!color.isValid()) return;
        QString colorStr = color.name();
        *currentColorPtr = colorStr;
        updateColorButtonColor(colorBtn, colorStr);
        updatePreviewWithLiveColors();
    });

    // On accept: save to profile config, set previous to backup (value before dialog)
    connect(dialog, &QColorDialog::accepted, this, [this, currentColorPtr, prevColorPtr, key, backupColor]() {
        *prevColorPtr = backupColor;  // previous becomes the value before dialog opened
        saveColorToProfile(key, *currentColorPtr);
    });

    // On reject: restore backup
    connect(dialog, &QColorDialog::rejected, this, [this, currentColorPtr, colorBtn, backupColor]() {
        *currentColorPtr = backupColor;
        updateColorButtonColor(colorBtn, backupColor);
        updatePreview();
    });

    dialog->open();
}

void ReportSettingsDialog::onResetColorClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn) return;

    QString key;
    QString *currentColorPtr = nullptr;
    QString *prevColorPtr = nullptr;
    QPushButton *colorBtn = nullptr;

    if (btn == m_resetBtnPrimaryFont) {
        key = "PRIMARY_FONT_COLOR";
        currentColorPtr = &m_colorPrimaryFont;
        prevColorPtr = &m_prevColorPrimaryFont;
        colorBtn = m_colorBtnPrimaryFont;
    } else if (btn == m_resetBtnSecondaryFont) {
        key = "SECONDARY_FONT_COLOR";
        currentColorPtr = &m_colorSecondaryFont;
        prevColorPtr = &m_prevColorSecondaryFont;
        colorBtn = m_colorBtnSecondaryFont;
    } else if (btn == m_resetBtnInstrumentIdLabel) {
        key = "INSTRUMENT_ID_LABEL_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdLabel;
        prevColorPtr = &m_prevColorInstrumentIdLabel;
        colorBtn = m_colorBtnInstrumentIdLabel;
    } else if (btn == m_resetBtnInstrumentIdValue) {
        key = "INSTRUMENT_ID_VALUE_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdValue;
        prevColorPtr = &m_prevColorInstrumentIdValue;
        colorBtn = m_colorBtnInstrumentIdValue;
    } else if (btn == m_resetBtnInstrumentIdDivider) {
        key = "INSTRUMENT_ID_DIVIDER_FONT_COLOR";
        currentColorPtr = &m_colorInstrumentIdDivider;
        prevColorPtr = &m_prevColorInstrumentIdDivider;
        colorBtn = m_colorBtnInstrumentIdDivider;
    } else if (btn == m_resetBtnValues1) {
        key = "VALUES_1_FONT_COLOR";
        currentColorPtr = &m_colorValues1;
        prevColorPtr = &m_prevColorValues1;
        colorBtn = m_colorBtnValues1;
    } else if (btn == m_resetBtnTableBg) {
        key = "TABLE_BG_COLOR";
        currentColorPtr = &m_colorTableBg;
        prevColorPtr = &m_prevColorTableBg;
        colorBtn = m_colorBtnTableBg;
    } else if (btn == m_resetBtnCurtainsBg) {
        key = "CURTAINS_DATA_TABLE_BG_COLOR";
        currentColorPtr = &m_colorCurtainsBg;
        prevColorPtr = &m_prevColorCurtainsBg;
        colorBtn = m_colorBtnCurtainsBg;
    } else {
        return;
    }

    *currentColorPtr = *prevColorPtr;
    updateColorButtonColor(colorBtn, *currentColorPtr);
    saveColorToProfile(key, *currentColorPtr);
    updatePreview();
}

void ReportSettingsDialog::onFontFamilyComboChanged(int /*index*/)
{
    m_currentFontFamily = m_fontFamilyCombo->currentText();

    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    // Save to current profile
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        QJsonObject profile = m_configs[m_currentIndex].toObject();
        QJsonObject colors = profile["colors"].toObject();
        colors["FONT_FAMILY"] = m_currentFontFamily;
        profile["colors"] = colors;
        m_configs[m_currentIndex] = profile;
        saveConfigs();
    }

    updatePreview();
    // Charts use the profile font family too, so refresh the chart preview.
    updateChartPreview();
}

void ReportSettingsDialog::onGlobalFontScaleChanged(int value)
{
    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    // Save to current profile
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        QJsonObject profile = m_configs[m_currentIndex].toObject();
        profile["GLOBAL_FONT_SCALE"] = value;
        m_configs[m_currentIndex] = profile;
        saveConfigs();
    }

    updatePreview();
}

void ReportSettingsDialog::onRegionFontScaleChanged(const QString &key, int value)
{
    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    // Save to current profile
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        QJsonObject profile = m_configs[m_currentIndex].toObject();
        profile[key] = value;
        m_configs[m_currentIndex] = profile;
        saveConfigs();
    }

    updatePreview();
}

void ReportSettingsDialog::onPaddingChanged(int value)
{
    m_currentPadding = value;

    // Editing the default profile materializes a real user profile first
    ensureEditableProfile();

    // Save to current profile
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size()) {
        QJsonObject profile = m_configs[m_currentIndex].toObject();
        profile["TABLE_CELL_PADDING"] = QString::number(m_currentPadding) + "px";
        m_configs[m_currentIndex] = profile;
        saveConfigs();
    }

    updatePreview();
}

void ReportSettingsDialog::updatePreview()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size()) {
        m_previewBrowser->clear();
        return;
    }

    QJsonObject profile = m_configs[m_currentIndex].toObject();
    QString html = applyStyleToTemplate(profile);
    setPreviewHtmlPreservingScroll(html);
}

void ReportSettingsDialog::setPreviewHtmlPreservingScroll(const QString &html)
{
    // Keep the current scroll position: setHtml() always resets the view to the top,
    // which is jarring while the user tweaks colors and watches the preview.
    QScrollBar *scrollBar = m_previewBrowser->verticalScrollBar();
    const int scrollPos = scrollBar->value();

    m_previewBrowser->setHtml(html);

    // The document layout may not be recalculated synchronously, so restore the
    // position both right away and once the event loop has processed the layout.
    scrollBar->setValue(scrollPos);
    QTimer::singleShot(0, m_previewBrowser, [scrollBar, scrollPos]() {
        scrollBar->setValue(scrollPos);
    });
}

void ReportSettingsDialog::updatePreviewWithLiveColors()
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size()) {
        m_previewBrowser->clear();
        return;
    }

    // Start with the saved profile, but override colors with current live values
    QJsonObject profile = m_configs[m_currentIndex].toObject();
    QJsonObject colors = profile["colors"].toObject();
    colors["PRIMARY_FONT_COLOR"] = m_colorPrimaryFont;
    colors["SECONDARY_FONT_COLOR"] = m_colorSecondaryFont;
    colors["INSTRUMENT_ID_LABEL_FONT_COLOR"] = m_colorInstrumentIdLabel;
    colors["INSTRUMENT_ID_VALUE_FONT_COLOR"] = m_colorInstrumentIdValue;
    colors["INSTRUMENT_ID_DIVIDER_FONT_COLOR"] = m_colorInstrumentIdDivider;
    colors["VALUES_1_FONT_COLOR"] = m_colorValues1;
    colors["TABLE_BG_COLOR"] = m_colorTableBg;
    colors["CURTAINS_DATA_TABLE_BG_COLOR"] = m_colorCurtainsBg;
    colors["FONT_FAMILY"] = m_currentFontFamily;
    profile["colors"] = colors;
    profile["TABLE_CELL_PADDING"] = QString::number(m_currentPadding) + "px";
    profile["HEADER_IMAGE_BASE64"] = m_currentImageBase64;

    QString html = applyStyleToTemplate(profile);
    setPreviewHtmlPreservingScroll(html);
}

QString ReportSettingsDialog::loadTemplateForPreview()
{
#ifdef Q_OS_MAC
    QDir dir(QCoreApplication::applicationDirPath());
    dir.cdUp();
    dir.cd("Resources");
    QString templatePath = dir.absolutePath() + "/assets/st2_fp_report_template.html";
#else
    QString templatePath = QCoreApplication::applicationDirPath() + "/assets/st2_fp_report_template.html";
#endif

    QFile file(templatePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return QString();
    }

    QString html = QString::fromUtf8(file.readAll());
    file.close();
    return html;
}

QString ReportSettingsDialog::applyStyleToTemplate(const QJsonObject &style)
{
    QString html = loadTemplateForPreview();
    if (html.isEmpty()) return QString();

    // Remove template row comments (START/END) but keep EXAMPLE blocks
    // Remove FOcal_PLANE_SPEED_ROW_TEMPLATE_START/END (only one block)
    static const QRegularExpression speedRowRe(
        QStringLiteral("<!--FOCAL_PLANE_SPEED_ROW_TEMPLATE_START.*?FOCAL_PLANE_SPEED_ROW_TEMPLATE_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    html.remove(speedRowRe);

    // Remove the FOCAL_PLANE_CURTAIN_ROW_TEMPLATE_START/END block (the template)
    static const QRegularExpression curtainRowRe(
        QStringLiteral("<!--FOCAL_PLANE_CURTAIN_ROW_TEMPLATE_START.*?FOCAL_PLANE_CURTAIN_ROW_TEMPLATE_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    html.remove(curtainRowRe);

    // Remove the EXAMPLE comment markers but keep the content
    html.remove("<!--FOCAL_PLANE_SPEED_ROW_EXAMPLE_START");
    html.remove("FOCAL_PLANE_SPEED_ROW_EXAMPLE_END-->");
    // Remove remaining curtain template markers (from the example block)
    html.remove("<!--FOCAL_PLANE_CURTAIN_ROW_EXAMPLE_START");
    html.remove("FOCAL_PLANE_CURTAIN_ROW_EXAMPLE_END-->");

    // The preview does not embed charts, so drop the whole charts section
    // (otherwise the raw {{CHARTS_CONTENT}} placeholder shows up in it).
    static const QRegularExpression chartsSectionRe(
        QStringLiteral("<!--CHARTS_SECTION_START-->(.*?)<!--CHARTS_SECTION_END-->"),
        QRegularExpression::DotMatchesEverythingOption);
    html.remove(chartsSectionRe);

    // Apply style placeholders
    QJsonObject colors = style["colors"].toObject();

    // Colors
    html.replace("{{PRIMARY_FONT_COLOR}}", colors["PRIMARY_FONT_COLOR"].toString("#f0ead8"));
    html.replace("{{SECONDARY_FONT_COLOR}}", colors["SECONDARY_FONT_COLOR"].toString("#c8a96e"));
    html.replace("{{INSTRUMENT_ID_LABEL_FONT_COLOR}}", colors["INSTRUMENT_ID_LABEL_FONT_COLOR"].toString("#777770"));
    html.replace("{{INSTRUMENT_ID_VALUE_FONT_COLOR}}", colors["INSTRUMENT_ID_VALUE_FONT_COLOR"].toString("#1a1a1e"));
    html.replace("{{INSTRUMENT_ID_DIVIDER_FONT_COLOR}}", colors["INSTRUMENT_ID_DIVIDER_FONT_COLOR"].toString("#2c2518"));
    html.replace("{{VALUES_1_FONT_COLOR}}", colors["VALUES_1_FONT_COLOR"].toString("#1a1a1e"));
    html.replace("{{TABLE_BG_COLOR}}", colors["TABLE_BG_COLOR"].toString("#faf8f4"));
    html.replace("{{CURTAINS_DATA_TABLE_BG_COLOR}}", colors["CURTAINS_DATA_TABLE_BG_COLOR"].toString("#faf8f4"));
    html.replace("{{FONT_FAMILY}}", colors["FONT_FAMILY"].toString("Arial"));

    // Text scaling: final size = base size * global scale * region scale
    const int globalScale        = scalePercent(style, "GLOBAL_FONT_SCALE");
    const int headerScale        = scalePercent(style, "HEADER_FONT_SCALE");
    const int instrumentIdScale  = scalePercent(style, "INSTRUMENT_ID_FONT_SCALE");
    const int shutterSpeedsScale = scalePercent(style, "SHUTTER_SPEEDS_FONT_SCALE");
    const int curtainTableScale  = scalePercent(style, "CURTAIN_TABLE_FONT_SCALE");
    const int statusBlockScale   = scalePercent(style, "STATUS_BLOCK_FONT_SCALE");
    const int remarksScale       = scalePercent(style, "REMARKS_FONT_SCALE");
    const int footerScale        = scalePercent(style, "FOOTER_FONT_SCALE");

    // Header
    html.replace("{{HEADER_TITLE_FONT_SIZE}}", scaledFontPt(15.0, globalScale, headerScale));
    html.replace("{{HEADER_SUB_FONT_SIZE}}", scaledFontPt(8.0, globalScale, headerScale));
    html.replace("{{HEADER_META_FONT_SIZE}}", scaledFontPt(7.0, globalScale, headerScale));

    // Instrument identification
    html.replace("{{INSTRUMENT_ID_VALUE_FONT_SIZE}}", scaledFontPt(8.5, globalScale, instrumentIdScale));
    html.replace("{{INSTRUMENT_ID_LABEL_FONT_SIZE}}", scaledFontPt(6.2, globalScale, instrumentIdScale));
    html.replace("{{INSTRUMENT_ID_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, instrumentIdScale));

    // Shutter speed measurements
    html.replace("{{SHUTTER_SPEEDS_TABLE_FONT_SIZE}}", scaledFontPt(8.0, globalScale, shutterSpeedsScale));
    html.replace("{{SHUTTER_SPEEDS_HEADER_FONT_SIZE}}", scaledFontPt(6.8, globalScale, shutterSpeedsScale));
    html.replace("{{SHUTTER_SPEEDS_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, shutterSpeedsScale));
    html.replace("{{PILL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, shutterSpeedsScale));
    html.replace("{{BADGE_FONT_SIZE}}", scaledFontPt(6.8, globalScale, shutterSpeedsScale));

    // Curtain measurements table
    html.replace("{{CURTAIN_TABLE_FONT_SIZE}}", scaledFontPt(8.0, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_HEADER_FONT_SIZE}}", scaledFontPt(8.0, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_UNIT_FONT_SIZE}}", scaledFontPt(5.5, globalScale, curtainTableScale));
    html.replace("{{CURTAIN_TABLE_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, curtainTableScale));
    html.replace("{{FP_NOTE_FONT_SIZE}}", scaledFontPt(5.8, globalScale, curtainTableScale));

    // Status block
    html.replace("{{STATUS_TITLE_FONT_SIZE}}", scaledFontPt(10.0, globalScale, statusBlockScale));
    html.replace("{{STATUS_STATS_FONT_SIZE}}", scaledFontPt(7.5, globalScale, statusBlockScale));

    // Remarks
    html.replace("{{REMARKS_FONT_SIZE}}", scaledFontPt(7.5, globalScale, remarksScale));
    html.replace("{{REMARKS_SECTION_LABEL_FONT_SIZE}}", scaledFontPt(7.0, globalScale, remarksScale));

    // Footer
    html.replace("{{SIG_FONT_SIZE}}", scaledFontPt(6.0, globalScale, footerScale));
    html.replace("{{FOOTER_FONT_SIZE}}", scaledFontPt(5.8, globalScale, footerScale));

    // Cell padding is independent of the font scaling
    html.replace("{{TABLES_CELL_PADDING}}", style["TABLE_CELL_PADDING"].toString("5px"));

    // Header image
    QString imageBase64 = style["HEADER_IMAGE_BASE64"].toString();
    if (imageBase64.isEmpty()) {
        html.replace("{{HEADER_IMAGE_BASE64}}", "");
    } else {
        html.replace("{{HEADER_IMAGE_BASE64}}", imageBase64);
    }

    // Fill in some example data for preview
    html.replace("{{DATE}}", AppDateTime::formatDateTime(QDateTime(QDate(2026, 1, 15), QTime(10, 30))));
    html.replace("{{MEASUREMENT_DATE}}", AppDateTime::formatDateTime(QDateTime(QDate(2026, 1, 15), QTime(10, 30))));
    html.replace("{{DEVICE_SERIAL}}", "EX12345");
    html.replace("{{HARDWARE}}", "1.0");
    html.replace("{{FIRMWARE}}", "ST-2 FW 1.0");
    html.replace("{{APP_VERSION}}", "v1.0");
    html.replace("{{CAMERA_MODEL}}", "Example Camera");
    html.replace("{{SERIAL_NUMBER}}", "EX12345");
    html.replace("{{SHUTTER_NAME}}", "Example Shutter");
    html.replace("{{SHUTTER_TYPE}}", "Focal Plane - Horizontal");
    html.replace("{{FRAME_FORMAT}}", "35 mm");
    html.replace("{{SPEED_SERIES}}", "New Style (ISO)");
    html.replace("{{TECHNICIAN}}", "Technician");
    html.replace("{{MEASUREMENT_RUNS}}", "3");
    html.replace("{{TOLERANCE}}", "spd ≤ 1/15: CV (%) WARN 7% / FAIL 15%<br>"
                                  "spd > 1/15 up to 1/250: CV (%) WARN 7% / FAIL 15%<br>"
                                  "spd > 1/250 up to 1/1000: CV (%) WARN 7% / FAIL 15%<br>"
                                  "spd > 1/1000: CV (%) WARN 7% / FAIL 15%");
    html.replace("{{NOTES}}", "This is a preview of the report style.");

    // Status placeholders
    html.replace("{{STATUS}}", "PASS");
    html.replace("{{STATUS_COLOR}}", "#2e7d32");
    html.replace("{{STATUS_BG_COLOR}}", "#e8f5e9");
    html.replace("{{STATUS_BORDER_COLOR}}", "#2e7d32");
    html.replace("{{SPEEDS_TESTED}}", "3");
    html.replace("{{PASSED_COUNT}}", "1");
    html.replace("{{WARNED_COUNT}}", "1");
    html.replace("{{FAILED_COUNT}}", "1");

    return html;
}

QWidget *ReportSettingsDialog::makeColorButtonWithReset(const QString &key, QPushButton *&colorBtnOut, QPushButton *&resetBtnOut)
{
    QWidget *container = new QWidget(this);
    QHBoxLayout *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // Color button
    QPushButton *colorBtn = new QPushButton(container);
    colorBtn->setMinimumHeight(28);
    colorBtn->setMaximumWidth(120);
    colorBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    colorBtn->setCursor(Qt::PointingHandCursor);
    connect(colorBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onColorButtonClicked);
    layout->addWidget(colorBtn);

    // Reset button — small square
    QPushButton *resetBtn = new QPushButton(QIcon(":/assets/refresh.png"), "", container);
    resetBtn->setFixedSize(28, 28);
    resetBtn->setToolTip(tr("Reset to previous value"));
    resetBtn->setStyleSheet("QPushButton { font-size: 14px; padding: 0; }");
    resetBtn->setCursor(Qt::PointingHandCursor);
    connect(resetBtn, &QPushButton::clicked, this, &ReportSettingsDialog::onResetColorClicked);
    layout->addWidget(resetBtn);

    colorBtnOut = colorBtn;
    resetBtnOut = resetBtn;
    return container;
}

void ReportSettingsDialog::updateColorButtonColor(QPushButton *btn, const QString &color, bool capWidth)
{
    if (!btn) return;
    QString sheet = QString("background-color: %1; border: 1px solid #888; min-height: 28px;").arg(color);
    // Report-wide color swatches keep a fixed max width; chart color rows let the
    // swatch stretch so its left edge lines up with the spin boxes next to it.
    if (capWidth)
        sheet += " max-width: 120px;";
    btn->setStyleSheet(sheet);
}

void ReportSettingsDialog::updateImagePreview(const QString &base64)
{
    if (base64.isEmpty()) {
        m_imagePreview->setText(tr("No\nImage"));
        m_imagePreview->setStyleSheet("border: 1px solid #555; background-color: #2a2a2a; color: #aaa; font-size: 10px;");
        return;
    }

    QByteArray bytes = QByteArray::fromBase64(base64.toLatin1());
    QPixmap pix;
    pix.loadFromData(bytes);
    if (!pix.isNull()) {
        m_imagePreview->setText("");
        m_imagePreview->setStyleSheet("border: 1px solid #555; background-color: #2a2a2a;");
        m_imagePreview->setPixmap(pix.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else {
        m_imagePreview->setText(tr("No\nImage"));
        m_imagePreview->setStyleSheet("border: 1px solid #555; background-color: #2a2a2a; color: #aaa; font-size: 10px;");
    }
}

void ReportSettingsDialog::loadChartSettingsToControls(const QJsonObject &profile)
{
    // Start from defaults so profiles without a "chart" object (or with only some
    // keys) fall back to the standard chart look instead of keeping stale values.
    QJsonObject chart = defaultChartSettings();
    const QJsonObject stored = profile.value("chart").toObject();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it)
        chart[it.key()] = it.value();

    // Color values (and the "previous" snapshot used by the reset buttons)
    const QStringList colorKeys = {
        "TITLE_FONT_COLOR", "AXIS_TITLE_FONT_COLOR", "AXIS_LABEL_FONT_COLOR",
        "AXIS_LINE_COLOR", "BACKGROUND_COLOR", "POINT_LABEL_FONT_COLOR",
        "POINT_COLOR", "LINE_COLOR"
    };
    for (const QString &key : colorKeys) {
        QString color = chart.value(key).toString();
        if (color.isEmpty())
            color = "#000000";
        m_chartColors.insert(key, color);
        m_chartPrevColors.insert(key, color);
        if (QPushButton *btn = m_chartColorButtons.value(key))
            updateColorButtonColor(btn, color, false);
    }

    // Size / width spin boxes (keep the current value when a key is absent)
    for (auto it = m_chartSizeSpins.constBegin(); it != m_chartSizeSpins.constEnd(); ++it) {
        QDoubleSpinBox *spin = it.value();
        if (!spin)
            continue;
        const double value = chart.value(it.key()).toDouble(spin->value());
        spin->blockSignals(true);
        spin->setValue(value);
        spin->blockSignals(false);
    }

    if (m_chartsPerRowSpin) {
        const int perRow = chart.value("CHARTS_PER_ROW").toInt(2);
        m_chartsPerRowSpin->blockSignals(true);
        m_chartsPerRowSpin->setValue(qBound(1, perRow, 4));
        m_chartsPerRowSpin->blockSignals(false);
    }

    updateChartPreview();
}

void ReportSettingsDialog::clearChartSettingsControls()
{
    const QJsonObject defaults = defaultChartSettings();

    for (auto it = m_chartColorButtons.constBegin(); it != m_chartColorButtons.constEnd(); ++it) {
        const QString color = defaults.value(it.key()).toString("#000000");
        m_chartColors.insert(it.key(), color);
        m_chartPrevColors.insert(it.key(), color);
        updateColorButtonColor(it.value(), color, false);
    }

    for (auto it = m_chartSizeSpins.constBegin(); it != m_chartSizeSpins.constEnd(); ++it) {
        QDoubleSpinBox *spin = it.value();
        if (!spin)
            continue;
        spin->blockSignals(true);
        spin->setValue(defaults.value(it.key()).toDouble(spin->value()));
        spin->blockSignals(false);
    }

    if (m_chartsPerRowSpin) {
        m_chartsPerRowSpin->blockSignals(true);
        m_chartsPerRowSpin->setValue(defaults.value("CHARTS_PER_ROW").toInt(2));
        m_chartsPerRowSpin->blockSignals(false);
    }
}

void ReportSettingsDialog::setChartControlsEnabled(bool enabled)
{
    if (m_chartsPerRowSpin)
        m_chartsPerRowSpin->setEnabled(enabled);
    for (QDoubleSpinBox *spin : m_chartSizeSpins)
        if (spin)
            spin->setEnabled(enabled);
    for (QPushButton *btn : m_chartColorButtons)
        if (btn)
            btn->setEnabled(enabled);
    for (QPushButton *btn : m_chartResetButtons)
        if (btn)
            btn->setEnabled(enabled);
}

void ReportSettingsDialog::saveChartSettingToProfile(const QString &key, const QJsonValue &value)
{
    if (m_currentIndex < 0 || m_currentIndex >= m_configs.size())
        return;

    // Editing the default profile materializes a real user profile first, unless
    // the value did not actually change (e.g. Reset without any edit).
    if (isCurrentProfileDefault()) {
        QJsonObject defChart = defaultChartSettings();
        const QJsonObject stored = m_configs[m_currentIndex].toObject().value("chart").toObject();
        for (auto it = stored.constBegin(); it != stored.constEnd(); ++it)
            defChart[it.key()] = it.value();
        if (defChart.value(key) == value)
            return;
    }

    ensureEditableProfile();

    QJsonObject profile = m_configs[m_currentIndex].toObject();
    QJsonObject chart = profile.value("chart").toObject();
    chart[key] = value;
    profile["chart"] = chart;
    m_configs[m_currentIndex] = profile;
    saveConfigs();
}

void ReportSettingsDialog::onChartColorButtonClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn)
        return;

    QString key;
    for (auto it = m_chartColorButtons.constBegin(); it != m_chartColorButtons.constEnd(); ++it) {
        if (it.value() == btn) { key = it.key(); break; }
    }
    if (key.isEmpty())
        return;

    const QString backupColor = m_chartColors.value(key);

    QColorDialog *dialog = new QColorDialog(
        QColor(backupColor.isEmpty() ? "#000000" : backupColor), this);
    dialog->setWindowTitle(tr("Select Color"));
    dialog->setOption(QColorDialog::DontUseNativeDialog, true);
    dialog->setAttribute(Qt::WA_DeleteOnClose);

    // Live update while the user moves around the color picker.
    connect(dialog, &QColorDialog::currentColorChanged, this, [this, key, btn](const QColor &color) {
        if (!color.isValid()) return;
        const QString colorStr = color.name();
        m_chartColors.insert(key, colorStr);
        updateColorButtonColor(btn, colorStr, false);
        updateChartPreview();
    });

    connect(dialog, &QColorDialog::accepted, this, [this, key, backupColor]() {
        m_chartPrevColors.insert(key, backupColor);
        saveChartSettingToProfile(key, m_chartColors.value(key));
        updateChartPreview();
    });

    connect(dialog, &QColorDialog::rejected, this, [this, key, btn, backupColor]() {
        m_chartColors.insert(key, backupColor);
        updateColorButtonColor(btn, backupColor, false);
        updateChartPreview();
    });

    dialog->open();
}

void ReportSettingsDialog::onChartColorResetClicked()
{
    QPushButton *btn = qobject_cast<QPushButton *>(sender());
    if (!btn)
        return;

    QString key;
    for (auto it = m_chartResetButtons.constBegin(); it != m_chartResetButtons.constEnd(); ++it) {
        if (it.value() == btn) { key = it.key(); break; }
    }
    if (key.isEmpty())
        return;

    const QString color = m_chartPrevColors.value(key);
    m_chartColors.insert(key, color);
    if (QPushButton *colorBtn = m_chartColorButtons.value(key))
        updateColorButtonColor(colorBtn, color, false);
    saveChartSettingToProfile(key, color);
    updateChartPreview();
}

void ReportSettingsDialog::onChartSizeChanged(const QString &key, double value)
{
    saveChartSettingToProfile(key, value);
    updateChartPreview();
}

void ReportSettingsDialog::onChartsPerRowChanged(int value)
{
    saveChartSettingToProfile("CHARTS_PER_ROW", value);
    updateChartPreview();
}

void ReportSettingsDialog::updateChartPreview()
{
    if (!m_chartPreviewLayout)
        return;

    // Drop the previous grid cells; stretches are reset in buildChartGrid().
    // Delete immediately so old views do not linger while the layout is rebuilt
    // (this is also triggered live while the color picker is being dragged).
    while (QLayoutItem *item = m_chartPreviewLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            delete w;
        delete item;
    }

    buildChartGrid();
}


void ReportSettingsDialog::buildChartGrid()
{
    if (!m_chartPreviewLayout)
        return;

    // Assemble the current (possibly unsaved) chart settings into a profile copy
    // so the preview reflects live edits even before they are committed.
    QJsonObject profile;
    if (m_currentIndex >= 0 && m_currentIndex < m_configs.size())
        profile = m_configs[m_currentIndex].toObject();

    QJsonObject chart;
    for (auto it = m_chartColors.constBegin(); it != m_chartColors.constEnd(); ++it)
        chart[it.key()] = it.value();
    for (auto it = m_chartSizeSpins.constBegin(); it != m_chartSizeSpins.constEnd(); ++it)
        if (it.value())
            chart[it.key()] = it.value()->value();
    if (m_chartsPerRowSpin)
        chart["CHARTS_PER_ROW"] = m_chartsPerRowSpin->value();
    profile["chart"] = chart;

    const ChartStyle style = ReportChartStyle::fromProfile(profile);
    const int perRow = qBound(1, style.chartsPerRow, 4);

    // Reset stretches left over from a previous layout (fewer charts per row).
    for (int c = 0; c < 4; ++c)
        m_chartPreviewLayout->setColumnStretch(c, c < perRow ? 1 : 0);
    m_chartPreviewLayout->setRowStretch(0, 0);
    m_chartPreviewLayout->setRowStretch(1, 1);

    static const QVector<double> sampleValues = {12.413, 12.552, 12.384, 12.617, 12.475, 12.521};

    for (int i = 0; i < perRow; ++i) {
        QWidget *cell = new QWidget(m_chartPreviewHost);
        QVBoxLayout *cellLayout = new QVBoxLayout(cell);
        cellLayout->setContentsMargins(2, 2, 2, 2);
        cellLayout->setSpacing(2);

        // The title is drawn inside the chart so the preview matches the report,
        // where the title and the chart are rasterized together.
        QChart *chartPt = buildParamChart(sampleValues, QStringLiteral("ms"), style, 1.0,
                                          QStringLiteral("1/500 \u00B7 Sensor 1 Time (ms)"), 3);
        QChartView *view = new QChartView(chartPt, cell);
        view->setRenderHint(QPainter::Antialiasing);
        view->setMinimumHeight(180);
        cellLayout->addWidget(view, 1);

        m_chartPreviewLayout->addWidget(cell, 0, i);
    }
}

