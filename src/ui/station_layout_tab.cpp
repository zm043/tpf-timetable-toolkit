#include "ui/station_layout_tab.h"
#include "ui/station_manager.h"

#include "core/i18n.h"
#include "data/save_sync_stamp.h"
#include "ui/map_canvas.h"
#include "ui/station_layout_views.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QShowEvent>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>

namespace tpft {

StationLayoutTab::StationLayoutTab(const ProjectConfig& config, QWidget* parent)
    : QWidget(parent), m_config(config) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    rootLayout->addWidget(m_stack, 1);

    // ================= Page 0: Global Map & Station Picker =================
    auto* mapPage = new QWidget(m_stack);
    auto* mapPageLayout = new QVBoxLayout(mapPage);
    mapPageLayout->setContentsMargins(10, 10, 10, 10);
    mapPageLayout->setSpacing(8);

    auto* topBar = new QHBoxLayout();
    topBar->setSpacing(8);

    auto* importBtn = new QPushButton(
        tpft::i18n::tr("从存档读取站场结构 (.sav.lua)", "Load Station Yards from Save (.sav.lua)"), mapPage);
    importBtn->setMinimumHeight(30);
    importBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: #2563eb; color: white; font-weight: bold; "
                       "padding: 4px 12px; border-radius: 4px; }"
                       "QPushButton:hover { background-color: #1d4ed8; }"));

    auto* syncBtn = new QPushButton(tpft::i18n::tr("同步全局地图", "Sync Global Map"), mapPage);
    syncBtn->setMinimumHeight(30);

    auto* fitMapBtn = new QPushButton(tpft::i18n::tr("适应全图", "Fit All"), mapPage);
    fitMapBtn->setMinimumHeight(30);

    m_mapStatusLabel = new QLabel(
        tpft::i18n::tr(
            "尚未导入站场结构：请先在游戏内打开「时刻表助手 → 标尺测算 & 站场」，点击「扫描全部铁路站场」并保存游戏，再点击左侧按钮读取。",
            "No station yards loaded. In the game, open Timetable Assistant → Running Time Profiling & Station Yards, "
            "click Scan All Railway Station Yards, save the game, then click the button on the left to load them."),
        mapPage);
    m_mapStatusLabel->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));
    m_mapStatusLabel->setWordWrap(true);

    topBar->addWidget(importBtn);
    topBar->addWidget(syncBtn);
    auto* stationsBtn = new QPushButton(i18n::tr("车站管理","Stations"),mapPage);
    topBar->addWidget(stationsBtn);
    topBar->addWidget(fitMapBtn);
    topBar->addWidget(m_mapStatusLabel, 1);
    mapPageLayout->addLayout(topBar);

    auto* mapSplitter = new QSplitter(Qt::Horizontal, mapPage);

    m_mapCanvas = new MapCanvas(mapSplitter);
    m_mapCanvas->setMinimumWidth(420);
    mapSplitter->addWidget(m_mapCanvas);

    auto* sideBox = new QGroupBox(
        tpft::i18n::tr("已扫描车站（支持多选删除 / 合并）", "Scanned Stations (Multi-select to Delete / Merge)"),
        mapSplitter);
    sideBox->setMinimumWidth(250);
    sideBox->setMaximumWidth(350);
    auto* sideLayout = new QVBoxLayout(sideBox);
    sideLayout->setContentsMargins(8, 10, 8, 8);
    sideLayout->setSpacing(6);

    m_searchEdit = new QLineEdit(sideBox);
    m_searchEdit->setPlaceholderText(tpft::i18n::tr("搜索车站名称...", "Search station names..."));
    m_searchEdit->setClearButtonEnabled(true);
    sideLayout->addWidget(m_searchEdit);

    m_stationList = new QListWidget(sideBox);
    m_stationList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    sideLayout->addWidget(m_stationList, 1);

    auto* listBtnRow = new QHBoxLayout();
    listBtnRow->setSpacing(6);
    auto* delBtn = new QPushButton(tpft::i18n::tr("删除选中", "Delete Selected"), sideBox);
    delBtn->setToolTip(tpft::i18n::tr(
        "删除多余站点（如附带公交站）并自动保存",
        "Delete unwanted stations (such as attached bus stops) and save automatically."));
    auto* mergeBtn = new QPushButton(tpft::i18n::tr("合并站场视图", "Merge Yard Views"), sideBox);
    mergeBtn->setToolTip(tpft::i18n::tr(
        "将选中的 2 个及以上相邻站场合并展示，原站场可通过拆分恢复",
        "Merge two or more adjacent station yards into a single view. Split the merged yard to restore the originals."));
    auto* splitBtn = new QPushButton(tpft::i18n::tr("拆分合并站场", "Split Merged Yard"), sideBox);
    splitBtn->setToolTip(tpft::i18n::tr(
        "将选中的合并站场拆分为原始站场并自动保存",
        "Split the selected merged yard into its original station yards and save automatically."));
    listBtnRow->addWidget(delBtn);
    listBtnRow->addWidget(mergeBtn);
    listBtnRow->addWidget(splitBtn);
    sideLayout->addLayout(listBtnRow);

    auto* hintLbl = new QLabel(
        tpft::i18n::tr(
            "提示：单击地图紫色车站或双击列表查看；按住 Cmd/Ctrl 多选可删除或合并站场，单选合并站场可拆分恢复。",
            "Tip: Click a purple station on the map or double-click a station in the list to view its Station Yard Layout. "
            "Hold Cmd/Ctrl to select multiple yards for deletion or merging. Select a single merged yard to split it."),
        sideBox);
    hintLbl->setStyleSheet(QStringLiteral("color: #64748b; font-size: 11px;"));
    hintLbl->setWordWrap(true);
    sideLayout->addWidget(hintLbl);

    mapSplitter->addWidget(sideBox);
    mapSplitter->setStretchFactor(0, 1);
    mapSplitter->setStretchFactor(1, 0);
    mapPageLayout->addWidget(mapSplitter, 1);

    m_stack->addWidget(mapPage);

    // ================= Page 1: Single Station Geo Yard Inspector =================
    auto* detailPage = new QWidget(m_stack);
    auto* detailLayout = new QVBoxLayout(detailPage);
    detailLayout->setContentsMargins(10, 10, 10, 10);
    detailLayout->setSpacing(6);

    auto* detailBar = new QHBoxLayout();
    detailBar->setSpacing(8);

    auto* backBtn = new QPushButton(tpft::i18n::tr("← 返回全局地图", "← Back to Map Overview"), detailPage);
    backBtn->setMinimumHeight(28);

    m_stationCombo = new QComboBox(detailPage);
    m_stationCombo->setMinimumWidth(180);
    m_stationCombo->setMinimumHeight(26);

    m_alignHorizCheck = new QCheckBox(tpft::i18n::tr("水平对齐", "Horizontal Align"), detailPage);
    m_alignHorizCheck->setChecked(true);

    m_showSignalsCheck = new QCheckBox(tpft::i18n::tr("信号机", "Signals"), detailPage);
    m_showSignalsCheck->setChecked(true);

    m_showExitsCheck = new QCheckBox(tpft::i18n::tr("出口", "Exits"), detailPage);
    m_showExitsCheck->setChecked(true);

    m_yStretchSpin = new QDoubleSpinBox(detailPage);
    m_yStretchSpin->setRange(1.0, 5.0);
    m_yStretchSpin->setSingleStep(0.2);
    m_yStretchSpin->setDecimals(1);
    m_yStretchSpin->setValue(2.4);
    m_yStretchSpin->setSuffix(QStringLiteral("x"));
    m_yStretchSpin->setToolTip(tpft::i18n::tr(
        "纵向展开股道间距倍数（避免股道上下挤在一起）",
        "Vertical track spacing multiplier. Increase it to prevent tracks from overlapping."));

    m_compressSpin = new QDoubleSpinBox(detailPage);
    m_compressSpin->setRange(0.2, 1.0);
    m_compressSpin->setSingleStep(0.1);
    m_compressSpin->setDecimals(2);
    m_compressSpin->setValue(0.48);
    m_compressSpin->setSuffix(QStringLiteral("x"));
    m_compressSpin->setToolTip(tpft::i18n::tr(
        "站台区横向压缩比例（缩短过长站台，给咽喉留更多空间）",
        "Horizontal compression ratio for the platform area. Shorten long platforms to leave more room for the station throats."));

    m_cropBtn = new QPushButton(tpft::i18n::tr("✂ 圈选删除", "✂ Lasso Erase"), detailPage);
    m_cropBtn->setCheckable(true);
    m_cropBtn->setMinimumHeight(28);
    m_cropBtn->setToolTip(tpft::i18n::tr(
        "按住左键自由画圈框选要删除的咽喉小块，闪烁虚线预览后确认删除",
        "Hold the left mouse button and draw around the part of the station throat to erase. "
        "Review the flashing dashed outline, then confirm the erase."));
    m_cropBtn->setStyleSheet(
        QStringLiteral("QPushButton:checked { background-color: #dc2626; color: white; font-weight: bold; }"));

    m_undoCropBtn = new QPushButton(tpft::i18n::tr("↩ 撤销", "↩ Undo"), detailPage);
    m_undoCropBtn->setMinimumHeight(28);
    m_undoCropBtn->setEnabled(false);
    m_undoCropBtn->setToolTip(tpft::i18n::tr(
        "撤销上一步咽喉删除", "Undo the last erase operation on the station throat."));

    m_restoreOrigBtn = new QPushButton(tpft::i18n::tr("↺ 恢复原样", "↺ Restore Original"), detailPage);
    m_restoreOrigBtn->setMinimumHeight(28);
    m_restoreOrigBtn->setEnabled(false);
    m_restoreOrigBtn->setToolTip(tpft::i18n::tr(
        "将当前车站咽喉恢复为最初未裁剪的样子",
        "Restore the current station throat to its original, untrimmed layout."));

    detailBar->addWidget(backBtn);
    detailBar->addWidget(m_stationCombo);
    detailBar->addWidget(m_alignHorizCheck);
    detailBar->addWidget(m_showSignalsCheck);
    detailBar->addWidget(m_showExitsCheck);
    detailBar->addWidget(new QLabel(tpft::i18n::tr("纵向展开:", "Vertical Stretch:"), detailPage));
    detailBar->addWidget(m_yStretchSpin);
    detailBar->addWidget(new QLabel(tpft::i18n::tr("站台压缩:", "Platform Compression:"), detailPage));
    detailBar->addWidget(m_compressSpin);
    detailBar->addWidget(m_cropBtn);
    detailBar->addWidget(m_undoCropBtn);
    detailBar->addWidget(m_restoreOrigBtn);
    detailBar->addStretch(1);
    detailLayout->addLayout(detailBar);

    // Freehand lasso erase instruction & confirmation banner (hidden unless in erase mode)
    m_cropBanner = new QWidget(detailPage);
    m_cropBanner->setStyleSheet(
        QStringLiteral("QWidget { background-color: #fef2f2; border: 1px solid #f87171; border-radius: 4px; }"));
    auto* cropLay = new QHBoxLayout(m_cropBanner);
    cropLay->setContentsMargins(10, 5, 10, 5);
    m_cropBannerText = new QLabel(
        tpft::i18n::tr(
            "<b>自由圈选删除模式</b>：<b>按住左键</b>自由画一圈框选要删除的咽喉区域"
            "（滚轮缩放，右键/中键拖动画面），松开后将闪烁虚线预览；<b>Esc</b> 退出。",
            "<b>Lasso Erase Mode</b>: <b>Hold the left mouse button</b> and draw around the station throat area to erase. "
            "Use the mouse wheel to zoom and drag with the right or middle mouse button to pan. "
            "Release to preview the flashing dashed outline. Press <b>Esc</b> to exit."),
        m_cropBanner);
    m_cropBannerText->setStyleSheet(QStringLiteral("border: none; color: #991b1b; font-size: 12px;"));
    m_cropBannerText->setWordWrap(true);
    m_confirmEraseBtn = new QPushButton(tpft::i18n::tr("确认删除", "Confirm Erase"), m_cropBanner);
    m_confirmEraseBtn->setEnabled(false);
    m_confirmEraseBtn->setStyleSheet(
        QStringLiteral("QPushButton { background-color: #dc2626; color: white; font-weight: bold; "
                       "padding: 4px 12px; border-radius: 4px; }"
                       "QPushButton:hover { background-color: #b91c1c; }"
                       "QPushButton:disabled { background-color: #fca5a5; color: #fef2f2; }"));
    m_clearSelBtn = new QPushButton(tpft::i18n::tr("重选", "Clear Selection"), m_cropBanner);
    m_clearSelBtn->setEnabled(false);
    auto* exitCropBtn = new QPushButton(tpft::i18n::tr("退出圈选", "Exit Lasso"), m_cropBanner);
    cropLay->addWidget(m_cropBannerText, 1);
    cropLay->addWidget(m_confirmEraseBtn);
    cropLay->addWidget(m_clearSelBtn);
    cropLay->addWidget(exitCropBtn);
    m_cropBanner->setVisible(false);
    detailLayout->addWidget(m_cropBanner);

    m_statsLabel = new QLabel(detailPage);
    m_statsLabel->setStyleSheet(
        QStringLiteral("QLabel { background-color: #f1f5f9; border: 1px solid #cbd5e1; "
                       "border-radius: 4px; padding: 5px 10px; color: #1e293b; font-size: 12px; }"));
    m_statsLabel->setWordWrap(true);
    detailLayout->addWidget(m_statsLabel);

    auto* detailSplitter = new QSplitter(Qt::Horizontal, detailPage);
    m_geoCanvas = new StationGeoCanvas(detailSplitter);

    auto* exitPanel = new QWidget(detailSplitter);
    auto* exitLay = new QVBoxLayout(exitPanel);
    exitLay->setContentsMargins(6, 4, 4, 4);
    exitLay->setSpacing(4);
    auto* exitTitle = new QLabel(
        tpft::i18n::tr(
            "<b>出口管理</b> <span style=\"color:#64748b;font-size:11px;\">(勾选启停 · 双击改名 · 设行别)</span>",
            "<b>Exit Management</b> <span style=\"color:#64748b;font-size:11px;\">"
            "(Check to enable · Double-click to rename · Set direction)</span>"),
        exitPanel);
    exitTitle->setWordWrap(true);
    exitLay->addWidget(exitTitle);

    m_exitTable = new QTableWidget(0, 4, exitPanel);
    m_exitTable->setHorizontalHeaderLabels(
        {tpft::i18n::tr("启用", "Enabled"),
         tpft::i18n::tr("方向名", "Direction Name"),
         tpft::i18n::tr("位置", "Position"),
         tpft::i18n::tr("行别", "Direction")});
    m_exitTable->verticalHeader()->setVisible(false);
    m_exitTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_exitTable->setAlternatingRowColors(true);
    m_exitTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_exitTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_exitTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_exitTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_exitTable->setToolTip(
        tpft::i18n::tr(
            "多线并行出口（如上海4线昆山）可在此单独禁用外侧/预留线、改名或手动指定仅进/仅出；\n"
            "所有修改自动静默保存到项目，并立即对「站台分配自动化」生效。",
            "For exits with parallel tracks (e.g. the four tracks from Shanghai to Kunshan), "
            "you can disable individual outer or reserved tracks, rename exits, or set the direction "
            "to Auto, Arrival Only or Departure Only.\n"
            "All changes are saved automatically to the project and take effect immediately in Automated Platform Assignment."));
    exitLay->addWidget(m_exitTable, 1);

    detailSplitter->addWidget(m_geoCanvas);
    detailSplitter->addWidget(exitPanel);
    detailSplitter->setStretchFactor(0, 1);
    detailSplitter->setStretchFactor(1, 0);
    detailSplitter->setSizes({920, 290});
    {
        QSettings settings;
        const QByteArray savedState = settings.value(QStringLiteral("StationLayoutTab/detailSplitter")).toByteArray();
        if (!savedState.isEmpty()) {
            detailSplitter->restoreState(savedState);
        }
    }
    connect(detailSplitter, &QSplitter::splitterMoved, this, [detailSplitter]() {
        QSettings settings;
        settings.setValue(QStringLiteral("StationLayoutTab/detailSplitter"), detailSplitter->saveState());
    });
    detailLayout->addWidget(detailSplitter, 1);

    m_stack->addWidget(detailPage);

    // Connections
    auto manage = [this](const QString& id) {
        if (!manageStations(this,m_config.projectFilePath,m_displayModel,m_mapCanvas,id)) return;
        m_undoStacks.clear();
        reloadFromProject();
        emit stationRelationsChanged();
    };
    connect(stationsBtn,&QPushButton::clicked,this,[manage]{manage({});});
    connect(m_mapCanvas,&MapCanvas::manageStationRequested,this,manage);
    connect(importBtn, &QPushButton::clicked, this, &StationLayoutTab::onImportFromSaveClicked);
    connect(syncBtn, &QPushButton::clicked, this, &StationLayoutTab::onSyncMapClicked);
    connect(fitMapBtn, &QPushButton::clicked, m_mapCanvas, &MapCanvas::fitMapToView);
    connect(m_mapCanvas, &MapCanvas::stationClicked, this, [this](const QString& stationId) {
        if (!m_layoutLib.stations.contains(stationId)) {
            for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
                const auto& st = it.value();
                if (st.isMerged() && st.mergedSourceIds.contains(stationId)) {
                    onMapStationClicked(it.key());
                    return;
                }
            }
        }
        onMapStationClicked(stationId);
    });
    connect(m_stationList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem*) {
        onStationListDoubleClicked();
    });
    connect(m_searchEdit, &QLineEdit::textChanged, this, &StationLayoutTab::onFilterTextChanged);
    connect(delBtn, &QPushButton::clicked, this, &StationLayoutTab::onDeleteSelectedStations);
    connect(mergeBtn, &QPushButton::clicked, this, &StationLayoutTab::onMergeSelectedStations);
    connect(splitBtn, &QPushButton::clicked, this, &StationLayoutTab::onSplitSelectedMergedStation);

    connect(backBtn, &QPushButton::clicked, this, &StationLayoutTab::onBackToMapClicked);
    connect(m_stationCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &StationLayoutTab::onStationComboChanged);
    connect(m_alignHorizCheck, &QCheckBox::toggled, m_geoCanvas, &StationGeoCanvas::setAlignHorizontal);
    connect(m_showSignalsCheck, &QCheckBox::toggled, m_geoCanvas, &StationGeoCanvas::setShowSignals);
    connect(m_showExitsCheck, &QCheckBox::toggled, m_geoCanvas, &StationGeoCanvas::setShowExits);
    connect(m_yStretchSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            m_geoCanvas, &StationGeoCanvas::setYStretch);
    connect(m_compressSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            m_geoCanvas, &StationGeoCanvas::setStationCompress);

    connect(m_cropBtn, &QPushButton::toggled, this, &StationLayoutTab::onCropButtonToggled);
    connect(m_undoCropBtn, &QPushButton::clicked, this, &StationLayoutTab::onUndoCropClicked);
    connect(m_exitTable, &QTableWidget::itemChanged, this, &StationLayoutTab::onExitTableItemChanged);
    connect(m_restoreOrigBtn, &QPushButton::clicked, this, &StationLayoutTab::onRestoreOriginalClicked);
    connect(m_confirmEraseBtn, &QPushButton::clicked, m_geoCanvas, &StationGeoCanvas::confirmPendingErase);
    connect(m_clearSelBtn, &QPushButton::clicked, m_geoCanvas, &StationGeoCanvas::clearPendingErase);
    connect(exitCropBtn, &QPushButton::clicked, m_geoCanvas, &StationGeoCanvas::cancelCropMode);
    connect(m_geoCanvas, &StationGeoCanvas::cropModeChanged, this, [this](bool active) {
        m_cropBtn->blockSignals(true);
        m_cropBtn->setChecked(active);
        m_cropBtn->blockSignals(false);
        m_cropBanner->setVisible(active);
        if (!active) {
            onPendingEraseChanged(false, 0, 0, 0, false);
        }
    });
    connect(m_geoCanvas, &StationGeoCanvas::pendingEraseChanged, this, &StationLayoutTab::onPendingEraseChanged);
    connect(m_geoCanvas, &StationGeoCanvas::layoutCropped, this, &StationLayoutTab::onLayoutCropped);
    // Defer heavy 65-station layout deserialization & second MapCanvas build until Tab 5 is actually opened!
}

void StationLayoutTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    const QFileInfo fi(m_config.projectFilePath);
    const QString stamp = QStringLiteral("%1|%2")
                              .arg(fi.size())
                              .arg(fi.lastModified().toMSecsSinceEpoch());
    if (stamp == m_lastProjectFileStamp) {
        return;
    }
    reloadFromProject();
}

void StationLayoutTab::reloadFromProject() {
    QFile f(m_config.projectFilePath);
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        if (doc.isObject()) {
            const QJsonObject root = doc.object();
            if (root.contains(QStringLiteral("profiler")) &&
                root.value(QStringLiteral("profiler")).isObject()) {
                m_displayModel = ProfilerModel::fromJson(root.value(QStringLiteral("profiler")).toObject());
            } else {
                m_displayModel = ProfilerModel();
            }
            if (root.contains(QStringLiteral("stationLayouts")) &&
                root.value(QStringLiteral("stationLayouts")).isObject()) {
                m_layoutLib = StationLayoutLibrary::fromJson(root.value(QStringLiteral("stationLayouts")).toObject());
            } else {
                m_layoutLib = StationLayoutLibrary();
            }
        }
    }
    const QFileInfo fi(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2")
                                 .arg(fi.size())
                                 .arg(fi.lastModified().toMSecsSinceEpoch());
    rebuildMapDisplayModel();
    rebuildStationList();
}

void StationLayoutTab::rebuildMapDisplayModel() {
    const bool synthesizedBounds = !m_displayModel.hasValidMap();
    double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;

    QSet<QString> scannedIds;
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        const auto& st = it.value();
        if (!st.isMerged()) scannedIds.insert(st.stationId);
        if (st.isMerged()) {
            for (const QString& srcId : st.mergedSourceIds) {
                scannedIds.insert(srcId);
                if (!m_displayModel.nodes.contains(srcId) && m_layoutLib.originalStations.contains(srcId)) {
                    const auto src = m_layoutLib.originalStations.value(srcId);
                    StationNode node;
                    node.id=srcId; node.name=src.name; node.x=src.x; node.y=src.y; node.z=src.z;
                    m_displayModel.nodes.insert(srcId,node);
                }
            }
        }
        if (!st.isMerged() && !m_displayModel.nodes.contains(st.stationId)) {
            StationNode node;
            node.id = st.stationId;
            node.name = st.name;
            node.x = st.x;
            node.y = st.y;
            node.z = st.z;
            m_displayModel.nodes.insert(node.id, node);
        }
        minX = std::min(minX, st.x);
        maxX = std::max(maxX, st.x);
        minY = std::min(minY, st.y);
        maxY = std::max(maxY, st.y);
    }

    if (synthesizedBounds && !m_layoutLib.stations.isEmpty()) {
        const double padX = std::max(500.0, (maxX - minX) * 0.12);
        const double padY = std::max(500.0, (maxY - minY) * 0.12);
        m_displayModel.mapInfo.minX = minX - padX;
        m_displayModel.mapInfo.maxX = maxX + padX;
        m_displayModel.mapInfo.minY = minY - padY;
        m_displayModel.mapInfo.maxY = maxY + padY;
        m_displayModel.mapInfo.widthM = m_displayModel.mapInfo.maxX - m_displayModel.mapInfo.minX;
        m_displayModel.mapInfo.heightM = m_displayModel.mapInfo.maxY - m_displayModel.mapInfo.minY;
        m_displayModel.mapInfo.aspectRatio =
            m_displayModel.mapInfo.widthM / std::max(1.0, m_displayModel.mapInfo.heightM);
    }

    auto relations = StationRelations::load(m_config.projectFilePath);
    relations.discover(m_displayModel.nodes,&m_layoutLib);
    m_mapCanvas->setRelations(relations);
    m_mapCanvas->setModel(&m_displayModel);
    m_mapCanvas->setHighlightedStations(scannedIds);

    if (m_layoutLib.stations.isEmpty()) {
        m_mapStatusLabel->setText(
            tpft::i18n::tr(
                "尚未导入站场结构：请先在游戏内打开「时刻表助手 → 标尺测算 & 站场」，点击「扫描全部铁路站场」并保存游戏，再点击左侧按钮读取。",
                "No station yards loaded. In the game, open Timetable Assistant → Running Time Profiling & Station Yards, "
                "click Scan All Railway Station Yards, save the game, then click the button on the left to load them."));
    } else {
        m_mapStatusLabel->setText(
            tpft::i18n::tr(
                "已载入 %1 座铁路站场结构（咽喉半径 %2 m）| 点击地图车站或双击列表查看。",
                "Station yards loaded: %1 (throat radius: %2 m) | Click a station on the map or double-click it in the list to view its layout.")
                .arg(m_layoutLib.stations.size())
                .arg(m_layoutLib.throatRadiusM, 0, 'f', 0));
    }
}

void StationLayoutTab::rebuildStationList() {
    const QString filter = m_searchEdit ? m_searchEdit->text().trimmed() : QString();
    m_stationList->clear();

    QVector<const StationLayout*> sorted;
    sorted.reserve(m_layoutLib.stations.size());
    for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
        sorted.push_back(&it.value());
    }
    std::sort(sorted.begin(), sorted.end(), [](const StationLayout* a, const StationLayout* b) {
        const int c = a->name.localeAwareCompare(b->name);
        return (c != 0) ? (c < 0) : (a->platformCount > b->platformCount);
    });

    m_stationCombo->blockSignals(true);
    m_stationCombo->clear();
    int curComboIdx = -1;

    for (const StationLayout* st : sorted) {
        m_stationCombo->addItem(
            tpft::i18n::tr("%1 (%2台 · %3岔)", "%1 (Platforms: %2 · Switches: %3)")
                .arg(st->name)
                .arg(st->platformCount)
                .arg(st->switchCount),
            st->stationId);
        if (st->stationId == m_currentStationId) {
            curComboIdx = m_stationCombo->count() - 1;
        }

        if (!filter.isEmpty() && !st->name.contains(filter, Qt::CaseInsensitive)) {
            continue;
        }
        auto* item = new QListWidgetItem(
            tpft::i18n::tr("%1  [%2台 · %3岔 · ID:%4]", "%1  [Platforms: %2 · Switches: %3 · ID:%4]")
                .arg(st->name)
                .arg(st->platformCount)
                .arg(st->switchCount)
                .arg(st->stationId),
            m_stationList);
        item->setData(Qt::UserRole, st->stationId);
    }

    if (curComboIdx >= 0) {
        m_stationCombo->setCurrentIndex(curComboIdx);
    }
    m_stationCombo->blockSignals(false);
}

void StationLayoutTab::onDeleteSelectedStations() {
    const auto items = m_stationList->selectedItems();
    if (items.isEmpty()) return;

    QStringList names;
    QStringList ids;
    for (auto* it : items) {
        const QString sid = it->data(Qt::UserRole).toString();
        ids.push_back(sid);
        if (m_layoutLib.stations.contains(sid)) {
            names.push_back(QStringLiteral("%1 (ID:%2)").arg(m_layoutLib.stations.value(sid).name, sid));
        }
    }

    const auto ans = QMessageBox::question(
        this, tpft::i18n::tr("确认删除站点", "Confirm Station Deletion"),
        tpft::i18n::tr(
            "确定从站场库中删除以下 %1 个站点吗？（如多余的公交附属站）\n\n%2",
            "Delete the following %1 station(s) from the station yard library (e.g. unwanted attached bus stops)?\n\n%2")
            .arg(ids.size())
            .arg(names.join(QStringLiteral("\n"))));
    if (ans != QMessageBox::Yes) return;

    for (const QString& sid : ids) {
        m_layoutLib.stations.remove(sid);
        m_layoutLib.originalStations.remove(sid);
        m_undoStacks.remove(sid);
        if (m_currentStationId == sid) m_currentStationId.clear();
    }
    auto relations = StationRelations::load(m_config.projectFilePath);
    for (const QString& id : ids) {
        const auto group = relations.find(id);
        if (!group.members.isEmpty()) {
            relations.groups.remove(group.key());
            relations.separate.insert(group.key());
        }
    }
    QString deleteError;
    relations.save(m_config.projectFilePath,&m_layoutLib,&deleteError);
    emit stationRelationsChanged();
    const QFileInfo fiDel(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiDel.size()).arg(fiDel.lastModified().toMSecsSinceEpoch());
    rebuildMapDisplayModel();
    rebuildStationList();
}

void StationLayoutTab::onMergeSelectedStations() {
    const auto items = m_stationList->selectedItems();
    if (items.size() < 2) {
        QMessageBox::information(
            this, tpft::i18n::tr("合并站场视图", "Merge Yard Views"),
            tpft::i18n::tr(
                "请按住 Cmd/Ctrl 在右侧列表中选中至少 2 个相邻站场（例如「丹阳」与「丹阳货场」），再点击合并。",
                "Hold Cmd/Ctrl and select at least two adjacent station yards in the list on the right "
                "(e.g. Danyang and Danyang Freight Yard), then click Merge Yard Views."));
        return;
    }

    QVector<StationLayout> sources;
    sources.reserve(items.size());
    QStringList names;
    for (const auto* item : items) {
        const QString sid = item->data(Qt::UserRole).toString();
        const auto it = m_layoutLib.stations.constFind(sid);
        if (it == m_layoutLib.stations.constEnd()) {
            QMessageBox::warning(
                this, tpft::i18n::tr("合并站场视图", "Merge Yard Views"),
                tpft::i18n::tr(
                    "选中的站场已不存在，请重新选择。",
                    "The selected station yard no longer exists. Please select again."));
            return;
        }
        if (it->isMerged()) {
            QMessageBox::information(this,windowTitle(),i18n::tr("请先拆分已有联合站场。","Split existing joint yards first."));
            return;
        }
        sources.push_back(it.value());
        names.push_back(it.value().name);
    }

    bool ok = false;
    const QString mergedName = QInputDialog::getText(
        this, tpft::i18n::tr("合并站场视图", "Merge Yard Views"),
        tpft::i18n::tr(
            "输入合并后的展示名称（原站场将从列表中移除，可通过拆分恢复）：",
            "Enter a display name for the merged yard. The original yards will be removed from the list "
            "and can be restored by splitting the merged yard:"),
        QLineEdit::Normal, names.join(QStringLiteral(" + ")), &ok);
    if (!ok || mergedName.trimmed().isEmpty()) return;

    const StationLayout merged = buildMergedStationLayout(sources, mergedName.trimmed());
    if (merged.stationId.isEmpty() || !merged.isMerged()) {
        QMessageBox::warning(
            this, tpft::i18n::tr("合并站场失败", "Failed to Merge Station Yards"),
            tpft::i18n::tr(
                "无法生成有效的合并站场，请检查所选站场。",
                "Could not create a valid merged yard. Please check the selected station yards."));
        return;
    }

    auto relations = StationRelations::load(m_config.projectFilePath);
    for (const auto& id : merged.mergedSourceIds) {
        const auto old = relations.find(id);
        for (const auto& member : old.members) if (!merged.mergedSourceIds.contains(member)) {
            QMessageBox::warning(this,windowTitle(),i18n::tr("请先在车站管理中调整已有的关联。","Edit existing groups in Manage stations first."));
            return;
        }
    }
    auto group = relations.find(merged.mergedSourceIds.first());
    if (group.members.isEmpty()) group.display = "together";
    group.members = merged.mergedSourceIds;
    group.name = merged.name;
    group.joint = true;
    relations.put(group);
    const StationLayoutLibrary previousLib = m_layoutLib;
    for (const auto& src : sources) {
        const QString& sid = src.stationId;
        if (!m_layoutLib.originalStations.contains(sid)) {
            m_layoutLib.originalStations.insert(sid, src);
        }
        m_layoutLib.stations.remove(sid);
    }
    m_layoutLib.stations.insert(merged.stationId, merged);
    m_layoutLib.originalStations.insert(merged.stationId, merged);

    QString saveErr;
    if (!relations.save(m_config.projectFilePath,&m_layoutLib,&saveErr)) {
        m_layoutLib = previousLib;
        QMessageBox::critical(
            this, tpft::i18n::tr("保存项目文件失败", "Failed to Save Project File"),
            tpft::i18n::tr(
                "无法保存合并站场，已撤销本次合并：\n%1",
                "Could not save the merged yard. The merge has been undone:\n%1").arg(saveErr));
        return;
    }

    emit stationRelationsChanged();
    for (const auto& src : sources) {
        m_undoStacks.remove(src.stationId);
    }
    m_undoStacks.remove(merged.stationId);
    const QFileInfo fiMerge(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiMerge.size()).arg(fiMerge.lastModified().toMSecsSinceEpoch());
    rebuildMapDisplayModel();
    rebuildStationList();
    openStationInspector(merged.stationId);
}

void StationLayoutTab::onSplitSelectedMergedStation() {
    const auto items = m_stationList->selectedItems();
    const QString sid = items.size() == 1
        ? items.constFirst()->data(Qt::UserRole).toString()
        : QString();
    const auto it = m_layoutLib.stations.constFind(sid);
    if (items.size() != 1 || it == m_layoutLib.stations.constEnd() || !it.value().isMerged()) {
        QMessageBox::information(
            this, tpft::i18n::tr("拆分合并站场", "Split Merged Yard"),
            tpft::i18n::tr(
                "请在右侧列表中选中一个已合并的站场，再点击拆分。",
                "Select one merged yard in the list on the right, then click Split Merged Yard."));
        return;
    }

    const QString mergedName = it.value().name;
    const auto sourceIds = it.value().mergedSourceIds;
    const StationLayoutLibrary previousLib = m_layoutLib;
    if (!splitMergedStationLayout(m_layoutLib, sid)) {
        m_layoutLib = previousLib;
        QMessageBox::warning(this, tpft::i18n::tr("拆分合并站场失败", "Failed to Split Merged Yard"),
                             tpft::i18n::tr(
                                 "无法恢复「%1」的原始站场，请检查项目中的原始站场数据。",
                                 "Could not restore the original yards for “%1”. Check the original yard data in the project.")
                                 .arg(mergedName));
        return;
    }

    QString saveErr;
    auto relations = StationRelations::load(m_config.projectFilePath);
    auto group = relations.find(sourceIds.first());
    group.joint = false;
    relations.put(group);
    if (!relations.save(m_config.projectFilePath,&m_layoutLib,&saveErr)) {
        m_layoutLib = previousLib;
        QMessageBox::critical(this, tpft::i18n::tr("保存项目文件失败", "Failed to Save Project File"),
                              tpft::i18n::tr(
                                  "无法保存拆分结果，已撤销本次拆分：\n%1",
                                  "Could not save the split result. The split has been undone:\n%1").arg(saveErr));
        return;
    }

    m_undoStacks.remove(sid);
    for (const QString& srcId : sourceIds) {
        m_undoStacks.remove(srcId);
    }
    if (m_currentStationId == sid) {
        m_currentStationId.clear();
    }
    emit stationRelationsChanged();
    const QFileInfo fiSplit(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiSplit.size()).arg(fiSplit.lastModified().toMSecsSinceEpoch());
    rebuildMapDisplayModel();
    rebuildStationList();
    QMessageBox::information(this, tpft::i18n::tr("站场已拆分", "Merged Yard Split"),
                             tpft::i18n::tr(
                                 "已拆分「%1」，恢复原始站场并自动保存至项目文件。",
                                 "“%1” has been split. The original yards have been restored and automatically saved to the project file.")
                                 .arg(mergedName));
}

void StationLayoutTab::onImportFromSaveClicked() {
    StationLayoutLibrary lib;
    QString err;
    if (!loadStationLayoutsFromSave(m_config.saveFilePath, &lib, &err)) {
        QMessageBox::warning(this, tpft::i18n::tr("读取站场结构失败", "Failed to Read Yard Layouts"), err);
        return;
    }

    bool appendOnly = false;
    if (!m_layoutLib.stations.isEmpty()) {
        QSet<QString> knownIds;
        for (auto it = m_layoutLib.stations.constBegin(); it != m_layoutLib.stations.constEnd(); ++it) {
            knownIds.insert(it.key());
            const auto& st = it.value();
            if (st.isMerged()) {
                for (const QString& srcId : st.mergedSourceIds) {
                    knownIds.insert(srcId);
                }
            }
        }

        qsizetype newOnlyCount = 0;
        qsizetype overlapCount = 0;
        for (auto it = lib.stations.constBegin(); it != lib.stations.constEnd(); ++it) {
            if (knownIds.contains(it.key())) {
                ++overlapCount;
            } else {
                ++newOnlyCount;
            }
        }

        QMessageBox box(this);
        box.setIcon(QMessageBox::Question);
        box.setWindowTitle(tpft::i18n::tr("选择站场结构同步方式", "Choose Yard Layout Sync Method"));
        box.setText(tpft::i18n::tr(
            "当前项目已保存 %1 座站场（含裁剪与合并结果），本次从存档读取到 %2 座车站（其中新增 %3 座、已存在 %4 座，含已合并的原站）。\n\n"
            "请选择同步方式：\n"
            "• 智能同步（推荐）：添加新增车站，仅更新发生变动的站场，保留已有咽喉裁剪与合并关系；\n"
            "• 强制全覆盖：用本次存档扫描结果完整替换全部站场，清空之前的咽喉裁剪记录与合并关系。",
            "The project contains %1 saved yards, including cropped and merged layouts. The save game contains %2 stations "
            "(%3 new and %4 existing, including the original stations in merged yards).\n\n"
            "Choose a sync method:\n"
            "• Smart Incremental Sync (recommended): Add new stations and update only changed yards, preserving existing throat crops and yard merges.\n"
            "• Force Full Overwrite: Replace all yard layouts with the latest save game scan, clearing all previous throat crops and yard merges.")
            .arg(m_layoutLib.stations.size())
            .arg(lib.stations.size())
            .arg(newOnlyCount)
            .arg(overlapCount));
        auto* appendBtn = box.addButton(
            tpft::i18n::tr("智能同步（仅更新变动，保留裁剪与合并）",
                           "Smart Incremental Sync (Changes Only, Keep Crops and Merges)"),
            QMessageBox::AcceptRole);
        auto* overwriteBtn = box.addButton(
            tpft::i18n::tr("强制全覆盖", "Force Full Overwrite"), QMessageBox::DestructiveRole);
        box.addButton(tpft::i18n::tr("取消", "Cancel"), QMessageBox::RejectRole);
        box.setDefaultButton(appendBtn);
        box.exec();
        if (box.clickedButton() != appendBtn && box.clickedButton() != overwriteBtn) {
            return;
        }
        appendOnly = (box.clickedButton() == appendBtn);
    }

    auto staged = m_layoutLib;
    const int changedCount = mergeStationLayouts(staged, lib, appendOnly);
    auto relations = StationRelations::load(m_config.projectFilePath);
    auto scanNodes = m_displayModel.nodes;
    for (const auto& yard : staged.stations) {
        if (yard.isMerged()) {
            for (const auto& id : yard.mergedSourceIds) {
                if (scanNodes.contains(id) || !staged.originalStations.contains(id)) continue;
                const auto source=staged.originalStations.value(id);
                StationNode n; n.id=id; n.name=source.name; n.x=source.x; n.y=source.y; n.z=source.z;
                scanNodes.insert(id,n);
            }
        } else if (!scanNodes.contains(yard.stationId)) {
            StationNode n; n.id=yard.stationId; n.name=yard.name; n.x=yard.x; n.y=yard.y; n.z=yard.z;
            scanNodes.insert(n.id,n);
        }
    }
    relations.discover(scanNodes,&staged);
    for (auto& g : relations.groups) {
        bool ready=true;
        for (const auto& id : g.members) if (!staged.stations.contains(id)) ready=false;
        if (!ready) continue;
        if (!g.automatic && !g.joint) continue;
        if (joinYards(staged,g)) g.automatic=false;
    }
    if (!appendOnly) {
        m_undoStacks.clear();
    }
    QString saveErr;
    if (!relations.save(m_config.projectFilePath,&staged,&saveErr)) {
        QMessageBox::critical(this, tpft::i18n::tr("保存项目文件失败", "Failed to Save Project File"),
                              tpft::i18n::tr(
                                  "无法将站场结构写入项目文件 (.tpft)：\n%1",
                                  "Could not write the yard layouts to the project file (.tpft):\n%1").arg(saveErr));
        return;
    }
    m_layoutLib = std::move(staged);
    emit stationRelationsChanged();
    const QFileInfo fiImp(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiImp.size()).arg(fiImp.lastModified().toMSecsSinceEpoch());

    // Stamp Cache 3 (stationStructures) as synced in .sav.lua; explicit cleanup is handled in the top cache bar
    QString stampErr;
    const bool stamped = stampSaveStationStructuresSynced(m_config.saveFilePath, &stampErr);
    emit saveCacheStatusChanged();

    rebuildMapDisplayModel();
    rebuildStationList();
    m_mapCanvas->fitMapToView();

    const QString cacheHint = stamped
        ? tpft::i18n::tr(
              "\n\n存档中的站场缓存已标记为「已同步」；确认无误后，可在窗口顶部缓存栏显式点击「清理站场」以瘦身 .sav.lua。",
              "\n\nThe yard cache in the save game has been marked as synced. After verifying the results, click “Clear Yard Cache” "
              "in the cache bar at the top of the window to reduce the size of the .sav.lua file.")
        : tpft::i18n::tr(
              "\n\n注意：站场数据已保存至项目文件，但写入同步标记失败：%1",
              "\n\nWarning: The yard data was saved to the project file, but the sync marker could not be written: %1").arg(stampErr);

    if (appendOnly) {
        QMessageBox::information(
            this, tpft::i18n::tr("站场结构已智能同步", "Smart Incremental Sync Complete"),
            tpft::i18n::tr(
                "已保留咽喉裁剪与合并关系，新增或更新 %1 座站场（当前共 %2 座，已自动保存至项目文件）。%3",
                "Throat crops and yard merges have been preserved. %1 yards were added or updated (%2 total). "
                "The changes have been automatically saved to the project file.%3")
                .arg(changedCount)
                .arg(m_layoutLib.stations.size())
                .arg(cacheHint));
    } else {
        QMessageBox::information(
            this, tpft::i18n::tr("站场结构已导入", "Yard Layouts Imported"),
            tpft::i18n::tr(
                "成功从存档全覆盖导入 %1 座铁路车站的站台与咽喉结构（咽喉半径 %2 m），已自动保存至项目文件。%3",
                "Force Full Overwrite successfully imported platform and throat layouts for %1 railway stations "
                "from the save game (throat radius: %2 m). The layouts have been automatically saved to the project file.%3")
                .arg(m_layoutLib.stations.size())
                .arg(m_layoutLib.throatRadiusM, 0, 'f', 0)
                .arg(cacheHint));
    }
}

void StationLayoutTab::onSyncMapClicked() {
    reloadFromProject();
    m_mapCanvas->fitMapToView();
}

void StationLayoutTab::onMapStationClicked(const QString& stationId) {
    if (!m_layoutLib.stations.contains(stationId)) {
        const QString stName = m_displayModel.nodes.contains(stationId)
            ? m_displayModel.nodes.value(stationId).name
            : stationId;
        QMessageBox::information(
            this, tpft::i18n::tr("暂无站场结构", "No Yard Layout Available"),
            tpft::i18n::tr("车站「%1」尚未导入站场结构数据。",
                           "No yard layout has been imported for station “%1” yet.").arg(stName));
        return;
    }
    openStationInspector(stationId);
}

void StationLayoutTab::onStationListDoubleClicked() {
    auto* item = m_stationList->currentItem();
    if (!item) return;
    const QString stId = item->data(Qt::UserRole).toString();
    if (m_layoutLib.stations.contains(stId)) {
        openStationInspector(stId);
    }
}

void StationLayoutTab::onFilterTextChanged(const QString&) {
    rebuildStationList();
}

void StationLayoutTab::openStationInspector(const QString& stationId) {
    if (!m_layoutLib.stations.contains(stationId)) return;
    m_currentStationId = stationId;
    const StationLayout& st = m_layoutLib.stations.value(stationId);

    m_stationCombo->blockSignals(true);
    const int idx = m_stationCombo->findData(stationId);
    if (idx >= 0) m_stationCombo->setCurrentIndex(idx);
    m_stationCombo->blockSignals(false);

    updateInspectorHeader(st);
    updateCropActionButtons();
    rebuildExitTable(st);
    m_stack->setCurrentIndex(1);
    m_geoCanvas->cancelCropMode();
    m_geoCanvas->setLayoutData(st, true);
}

void StationLayoutTab::rebuildExitTable(const StationLayout& st) {
    if (!m_exitTable) return;
    m_exitTable->blockSignals(true);
    m_exitTable->setRowCount(0);

    const QPointF axis = st.principalAxis();
    QHash<qint64, QPointF> nodeUV;
    for (const auto& nd : st.nodes) {
        const double dx = nd.x - st.x;
        const double dy = nd.y - st.y;
        nodeUV.insert(nd.id, QPointF(dx * axis.x() + dy * axis.y(), -(-dx * axis.y() + dy * axis.x())));
    }

    // Sort display order: West side top->bottom, then East side top->bottom
    QVector<int> order(st.exits.size());
    for (int i = 0; i < st.exits.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        const QPointF ua = nodeUV.value(st.exits[a].nodeId);
        const QPointF ub = nodeUV.value(st.exits[b].nodeId);
        const bool ea = (ua.x() >= 0.0);
        const bool eb = (ub.x() >= 0.0);
        if (ea != eb) return !ea;
        return ua.y() < ub.y();
    });

    m_exitTable->setRowCount(order.size());
    for (int row = 0; row < order.size(); ++row) {
        const int exIdx = order[row];
        const auto& ex = st.exits[exIdx];
        const QPointF uv = nodeUV.value(ex.nodeId);

        auto* enItem = new QTableWidgetItem();
        enItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        enItem->setCheckState(ex.enabled ? Qt::Checked : Qt::Unchecked);
        enItem->setData(Qt::UserRole, exIdx);
        m_exitTable->setItem(row, 0, enItem);

        auto* nameItem = new QTableWidgetItem(ex.toStationName);
        nameItem->setFlags(Qt::ItemIsEditable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        nameItem->setData(Qt::UserRole, exIdx);
        m_exitTable->setItem(row, 1, nameItem);

        const QString posStr = QStringLiteral("%1 y=%2")
                                   .arg(uv.x() >= 0.0 ? tpft::i18n::tr("东", "East") : tpft::i18n::tr("西", "West"))
                                   .arg(static_cast<int>(std::llround(uv.y())));
        auto* posItem = new QTableWidgetItem(posStr);
        posItem->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        posItem->setToolTip(tpft::i18n::tr("节点 #%1 (u=%2, y=%3)", "Node #%1 (u=%2, y=%3)")
                                .arg(ex.nodeId)
                                .arg(uv.x(), 0, 'f', 1)
                                .arg(uv.y(), 0, 'f', 1));
        m_exitTable->setItem(row, 2, posItem);

        auto* dirCombo = new QComboBox(m_exitTable);
        dirCombo->addItem(tpft::i18n::tr("自动", "Auto"), 0);
        dirCombo->addItem(tpft::i18n::tr("仅进", "Arrival Only"), 1);
        dirCombo->addItem(tpft::i18n::tr("仅出", "Departure Only"), 2);
        const int ci = dirCombo->findData(ex.directionOverride);
        dirCombo->setCurrentIndex(ci >= 0 ? ci : 0);
        connect(dirCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, exIdx, dirCombo](int) {
            if (m_currentStationId.isEmpty() || !m_layoutLib.stations.contains(m_currentStationId)) return;
            auto& curSt = m_layoutLib.stations[m_currentStationId];
            if (exIdx < 0 || exIdx >= curSt.exits.size()) return;
            const int newVal = dirCombo->currentData().toInt();
            if (curSt.exits[exIdx].directionOverride == newVal) return;
            curSt.exits[exIdx].directionOverride = newVal;
            saveStationLayoutsToProject(m_config.projectFilePath, m_layoutLib);
            m_geoCanvas->setLayoutData(curSt, false);
        });
        m_exitTable->setCellWidget(row, 3, dirCombo);
    }
    m_exitTable->blockSignals(false);
}

void StationLayoutTab::onExitTableItemChanged(QTableWidgetItem* item) {
    if (!item || m_currentStationId.isEmpty() || !m_layoutLib.stations.contains(m_currentStationId)) return;
    const int exIdx = item->data(Qt::UserRole).toInt();
    auto& curSt = m_layoutLib.stations[m_currentStationId];
    if (exIdx < 0 || exIdx >= curSt.exits.size()) return;

    bool changed = false;
    if (item->column() == 0) {
        const bool newEn = (item->checkState() == Qt::Checked);
        if (curSt.exits[exIdx].enabled != newEn) {
            curSt.exits[exIdx].enabled = newEn;
            changed = true;
        }
    } else if (item->column() == 1) {
        const QString newName = item->text().trimmed();
        if (curSt.exits[exIdx].toStationName != newName) {
            curSt.exits[exIdx].toStationName = newName;
            changed = true;
        }
    }
    if (!changed) return;

    saveStationLayoutsToProject(m_config.projectFilePath, m_layoutLib);
    const QFileInfo fiEx(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiEx.size()).arg(fiEx.lastModified().toMSecsSinceEpoch());
    updateInspectorHeader(curSt);
    m_geoCanvas->setLayoutData(curSt, false);
}

void StationLayoutTab::updateInspectorHeader(const StationLayout& st) {
    QStringList dirs;
    QSet<QString> seenDirs;
    for (const auto& ex : st.exits) {
        if (!ex.toStationName.isEmpty() && !seenDirs.contains(ex.toStationName)) {
            seenDirs.insert(ex.toStationName);
            dirs.push_back(ex.toStationName);
        }
    }
    const QString dirText = dirs.isEmpty() ? tpft::i18n::tr("无", "None") : dirs.join(QStringLiteral(" / "));
    const QString croppedBadge = m_layoutLib.originalStations.contains(st.stationId)
                                     ? tpft::i18n::tr(
                                           " <span style=\"color:#0284c7;\">[已裁剪]</span>",
                                           " <span style=\"color:#0284c7;\">[Cropped]</span>")
                                     : QString();
    const QString pfWarn =
        st.hasPlatformIndices()
            ? QString()
            : tpft::i18n::tr(
                  " &nbsp;|&nbsp; <span style=\"color:#b45309;\">⚠ 旧版扫描缺游戏站台号（暂标几何股道 1道~N道，请用新版Mod重扫存档）</span>",
                  " &nbsp;|&nbsp; <span style=\"color:#b45309;\">⚠ This older scan lacks in-game platform numbers. "
                  "Tracks are temporarily numbered 1–N by geometry. Rescan the save game with the latest mod.</span>");

    m_statsLabel->setText(
        tpft::i18n::tr(
            "<b>%1</b>%2 &nbsp;|&nbsp; 站台数: <b>%3</b> &nbsp;|&nbsp; 道岔: <b>%4</b> "
            "&nbsp;|&nbsp; 下一站方向: <b>%5</b>%6",
            "<b>%1</b>%2 &nbsp;|&nbsp; Platforms: <b>%3</b> &nbsp;|&nbsp; Switches: <b>%4</b> "
            "&nbsp;|&nbsp; Next Stations: <b>%5</b>%6")
            .arg(st.name, croppedBadge)
            .arg(st.platformCount)
            .arg(st.switchCount)
            .arg(dirText, pfWarn));
}

void StationLayoutTab::updateCropActionButtons() {
    const bool hasUndo = !m_currentStationId.isEmpty() && !m_undoStacks.value(m_currentStationId).isEmpty();
    m_undoCropBtn->setEnabled(hasUndo);

    const bool hasBackup = !m_currentStationId.isEmpty() && m_layoutLib.originalStations.contains(m_currentStationId);
    const bool isMerged = m_currentStationId.startsWith(QStringLiteral("merged_"));
    const bool canRecoverFromSave = !m_currentStationId.isEmpty() && !isMerged &&
                                    !m_config.saveFilePath.isEmpty() && QFileInfo::exists(m_config.saveFilePath);
    m_restoreOrigBtn->setEnabled(hasBackup || canRecoverFromSave);
    if (hasBackup) {
        m_restoreOrigBtn->setToolTip(tpft::i18n::tr(
            "将当前车站咽喉一键恢复为最初未裁剪的样子",
            "Restore the current station's throat to its original, uncropped layout"));
    } else if (canRecoverFromSave) {
        m_restoreOrigBtn->setToolTip(tpft::i18n::tr(
            "从关联存档 (.sav.lua) 重新还原该车站的最初扫描结构",
            "Restore the station's original scanned layout from the linked save game (.sav.lua)"));
    } else {
        m_restoreOrigBtn->setToolTip(tpft::i18n::tr(
            "当前车站尚未裁剪，且未找到原始存档文件",
            "The current station has not been cropped, and the original save game file was not found"));
    }
}

void StationLayoutTab::onBackToMapClicked() {
    m_geoCanvas->cancelCropMode();
    m_stack->setCurrentIndex(0);
}

void StationLayoutTab::onStationComboChanged(int index) {
    if (index < 0) return;
    const QString stId = m_stationCombo->itemData(index).toString();
    if (!stId.isEmpty() && stId != m_currentStationId && m_layoutLib.stations.contains(stId)) {
        openStationInspector(stId);
    }
}

void StationLayoutTab::onCropButtonToggled(bool checked) {
    m_geoCanvas->setCropMode(checked);
}

void StationLayoutTab::onPendingEraseChanged(bool hasPending,
                                             int directEdges,
                                             int cascadeEdges,
                                             int erasedSwitches,
                                             bool emptyHit) {
    m_confirmEraseBtn->setEnabled(hasPending);
    m_clearSelBtn->setEnabled(hasPending);
    if (hasPending) {
        if (cascadeEdges > 0) {
            m_cropBannerText->setText(
                tpft::i18n::tr(
                    "<b>已选中待删除区域</b>：<b>%1 条</b>圈内轨道（红虚线）+ <b>%2 条</b>因切断而与站台断连的悬空远端（橙虚线），"
                    "共含 %3 处道岔（远端通达方向将自动保留到新切口）。按 <b>Enter / Delete</b> 或点击「确认删除」执行。",
                    "<b>Selected for deletion</b>: <b>%1</b> track segments inside the selection (red dashes) + "
                    "<b>%2</b> outer segments that would be disconnected from the platforms (orange dashes), "
                    "including %3 switches in total. Exit destinations will be preserved at the new cut points. "
                    "Press <b>Enter / Delete</b> or click “Confirm Deletion” to proceed.")
                    .arg(directEdges)
                    .arg(cascadeEdges)
                    .arg(erasedSwitches));
        } else {
            m_cropBannerText->setText(
                tpft::i18n::tr(
                    "<b>已选中待删除区域</b>（红色闪烁虚线处）：<b>%1 条轨道段</b>（含 %2 处道岔）。"
                    "点击「确认删除」或按 <b>Enter / Delete</b> 仅删除这一小块；直接重画可重新圈选，<b>Esc</b> 取消。",
                    "<b>Selected for deletion</b> (flashing red dashes): <b>%1 track segments</b> including %2 switches. "
                    "Click “Confirm Deletion” or press <b>Enter / Delete</b> to delete only this area. "
                    "Draw again to change the selection or press <b>Esc</b> to cancel.")
                    .arg(directEdges)
                    .arg(erasedSwitches));
        }
    } else if (emptyHit) {
        m_cropBannerText->setText(
            tpft::i18n::tr(
                "<b>未选中可删除的咽喉轨道</b>（站内站台股道受保护，且圈内需包含咽喉/区间线路）。"
                "请重新按住左键画圈，松开后自动直线闭合；<b>Esc</b> 退出。",
                "<b>No removable throat tracks selected.</b> Platform tracks are protected. "
                "The selection must include throat tracks or tracks between stations. "
                "Hold the left mouse button to draw again. Release to close the selection with a straight line. "
                "Press <b>Esc</b> to exit."));
    } else {
        m_cropBannerText->setText(
            tpft::i18n::tr(
                "<b>自由圈选删除模式</b>：<b>按住左键</b>画轨迹框选咽喉区域，松开后自动直线闭合以闪烁虚线预览"
                "（滚轮缩放，右键/中键拖动画面）；<b>Esc</b> 退出。",
                "<b>Freehand Deletion Mode</b>: <b>Hold the left mouse button</b> to draw around the throat area. "
                "Release to close the selection with a straight line and preview it with flashing dashes. "
                "Scroll to zoom; drag with the right or middle mouse button to pan. Press <b>Esc</b> to exit."));
    }
}

void StationLayoutTab::onLayoutCropped(const StationLayout& cropped) {
    if (m_currentStationId.isEmpty()) return;
    if (m_layoutLib.stations.contains(m_currentStationId)) {
        const StationLayout prev = m_layoutLib.stations.value(m_currentStationId);
        // Copy-on-write snapshot of the untouched original layout on first edit
        if (!m_layoutLib.originalStations.contains(m_currentStationId)) {
            m_layoutLib.originalStations.insert(m_currentStationId, prev);
        }
        auto& stack = m_undoStacks[m_currentStationId];
        stack.push_back(prev);
        if (stack.size() > 30) {
            stack.removeFirst();
        }
    }
    m_layoutLib.stations.insert(m_currentStationId, cropped);
    saveStationLayoutsToProject(m_config.projectFilePath, m_layoutLib);
    const QFileInfo fiCrop(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiCrop.size()).arg(fiCrop.lastModified().toMSecsSinceEpoch());
    updateInspectorHeader(cropped);
    updateCropActionButtons();
    rebuildExitTable(cropped);
    rebuildStationList();
}

void StationLayoutTab::onUndoCropClicked() {
    if (m_currentStationId.isEmpty()) return;
    auto& stack = m_undoStacks[m_currentStationId];
    if (stack.isEmpty()) return;
    const StationLayout prev = stack.takeLast();
    m_layoutLib.stations.insert(m_currentStationId, prev);
    if (m_layoutLib.originalStations.contains(m_currentStationId)) {
        const auto& orig = m_layoutLib.originalStations.value(m_currentStationId);
        bool sameAsOrig = (prev.nodes.size() == orig.nodes.size() &&
                           prev.edges.size() == orig.edges.size() &&
                           prev.exits.size() == orig.exits.size());
        if (sameAsOrig) {
            for (int i = 0; i < prev.edges.size(); ++i) {
                if (prev.edges[i].id != orig.edges[i].id) {
                    sameAsOrig = false;
                    break;
                }
            }
        }
        if (sameAsOrig) {
            m_layoutLib.originalStations.remove(m_currentStationId);
        }
    }
    saveStationLayoutsToProject(m_config.projectFilePath, m_layoutLib);
    const QFileInfo fiUndo(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiUndo.size()).arg(fiUndo.lastModified().toMSecsSinceEpoch());

    m_geoCanvas->setLayoutData(prev, false);
    updateInspectorHeader(prev);
    updateCropActionButtons();
    rebuildExitTable(prev);
    rebuildStationList();
}

void StationLayoutTab::onRestoreOriginalClicked() {
    if (m_currentStationId.isEmpty() || !m_layoutLib.stations.contains(m_currentStationId)) return;
    const QString stName = m_layoutLib.stations.value(m_currentStationId).name;

    const auto ans = QMessageBox::question(
        this, tpft::i18n::tr("恢复咽喉原样", "Restore Original"),
        tpft::i18n::tr(
            "确定将「%1」的咽喉恢复为最初未裁剪的样子吗？",
            "Restore the throat at “%1” to its original, uncropped layout?").arg(stName));
    if (ans != QMessageBox::Yes) return;

    StationLayout restored;
    bool ok = false;
    if (m_layoutLib.originalStations.contains(m_currentStationId)) {
        restored = m_layoutLib.originalStations.value(m_currentStationId);
        ok = true;
    } else {
        // Fallback for stations cropped before originalStations snapshots existed: reload single station from .sav.lua
        if (m_currentStationId.startsWith(QStringLiteral("merged_"))) {
            QMessageBox::warning(this, tpft::i18n::tr("无法恢复原样", "Cannot Restore Original"),
                                 tpft::i18n::tr(
                                     "该合并站场尚无未裁剪快照，无法从存档还原。",
                                     "This merged yard has no uncropped snapshot and cannot be restored from the save game."));
            return;
        }
        StationLayoutLibrary saveLib;
        QString err;
        if (!loadStationLayoutsFromSave(m_config.saveFilePath, &saveLib, &err)) {
            QMessageBox::warning(this, tpft::i18n::tr("从存档恢复失败", "Failed to Restore from Save Game"), err);
            return;
        }
        if (!saveLib.stations.contains(m_currentStationId)) {
            QMessageBox::warning(
                this, tpft::i18n::tr("未找到该站原始数据", "Original Station Data Not Found"),
                tpft::i18n::tr(
                    "关联存档中未找到车站「%1」(ID:%2) 的原始扫描数据。",
                    "The linked save game contains no original scan data for station “%1” (ID: %2).")
                    .arg(stName, m_currentStationId));
            return;
        }
        restored = saveLib.stations.value(m_currentStationId);
        ok = true;
    }

    if (!ok) return;
    m_layoutLib.stations.insert(m_currentStationId, restored);
    m_layoutLib.originalStations.remove(m_currentStationId);
    m_undoStacks.remove(m_currentStationId);
    saveStationLayoutsToProject(m_config.projectFilePath, m_layoutLib);
    const QFileInfo fiRes(m_config.projectFilePath);
    m_lastProjectFileStamp = QStringLiteral("%1|%2").arg(fiRes.size()).arg(fiRes.lastModified().toMSecsSinceEpoch());

    m_geoCanvas->cancelCropMode();
    m_geoCanvas->setLayoutData(restored, true);
    updateInspectorHeader(restored);
    updateCropActionButtons();
    rebuildExitTable(restored);
    rebuildStationList();
}

}  // namespace tpft
