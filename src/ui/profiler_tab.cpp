#include "ui/profiler_tab.h"
#include "ui/station_manager.h"
#include "core/i18n.h"

#include <QAbstractScrollArea>
#include <QChildEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QEvent>
#include <QScrollBar>
#include <QTimer>
#include <QWheelEvent>

namespace {

class WheelGuardFilter final : public QObject {
public:
    explicit WheelGuardFilter(QWidget* panel)
        : QObject(panel), m_panel(panel) {
        installRecursively(panel);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::ChildAdded) {
            auto* childEvent = static_cast<QChildEvent*>(event);
            if (childEvent->child()->isWidgetType() && !m_installPending) {
                m_installPending = true;
                QTimer::singleShot(0, this, [this]() {
                    m_installPending = false;
                    installRecursively(m_panel);
                });
            }
            return false;
        }

        if (event->type() != QEvent::Wheel) return false;

        if (m_forwarding) {
            if (watched == m_panel) {
                event->accept();
                return true;
            }
            return false;
        }

        auto* widget = qobject_cast<QWidget*>(watched);
        if (!widget || widget == m_panel) return false;

        auto* combo = qobject_cast<QComboBox*>(widget);
        if (combo) {
            if (!combo->hasFocus()) {
                event->ignore();
                return true;
            }
            m_forwarding = true;
            QCoreApplication::sendEvent(combo, event);
            m_forwarding = false;
            event->accept();
            return true;
        }

        auto* area = qobject_cast<QAbstractScrollArea*>(widget);
        if (!area) {
            area = qobject_cast<QAbstractScrollArea*>(widget->parentWidget());
            if (!area || area->viewport() != widget) return false;
        }

        if (!m_panel->isAncestorOf(area)) return false;

        auto* wheel = static_cast<QWheelEvent*>(event);
        const QPoint delta = wheel->pixelDelta().isNull()
            ? wheel->angleDelta()
            : wheel->pixelDelta();

        QScrollBar* bar = qAbs(delta.x()) > qAbs(delta.y())
            ? area->horizontalScrollBar()
            : area->verticalScrollBar();

        // Deliver the native wheel event to the inner scrollbar only.
        // Consume boundary events even when the scrollbar cannot move.
        if (bar && bar->isEnabled() && bar->maximum() > bar->minimum()) {
            m_forwarding = true;
            QCoreApplication::sendEvent(bar, event);
            m_forwarding = false;
        }
        event->accept();
        return true;
    }

private:
    void installRecursively(QWidget* widget) {
        widget->installEventFilter(this);
        const auto children = widget->findChildren<QWidget*>(
            QString(), Qt::FindDirectChildrenOnly);
        for (QWidget* child : children) {
            installRecursively(child);
        }
    }

    QWidget* m_panel = nullptr;
    bool m_forwarding = false;
    bool m_installPending = false;
};

}  // namespace

#include "data/save_loader.h"
#include "data/save_sync_stamp.h"
#include "data/topology_builder.h"
#include "data/xlsx_exporter.h"
#include "ui/door_anim_tab.h"
#include "ui/import_review_dialog.h"
#include "ui/map_canvas.h"
#include "ui/theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <cmath>

namespace tpft {

ProfilerTab::ProfilerTab(const ProjectConfig& config,
                         const QJsonObject* preloadedRoot,
                         QWidget* parent)
    : QWidget(parent), m_config(config) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(0);

    m_stack = new QStackedWidget(this);
    rootLayout->addWidget(m_stack);

    // Page 0: Strict error screen when save lacks Mod / mapInfo
    auto* errorPage = new QWidget(m_stack);
    auto* errLayout = new QVBoxLayout(errorPage);
    errLayout->setAlignment(Qt::AlignCenter);
    errLayout->setSpacing(16);
    errLayout->setContentsMargins(40, 40, 40, 40);

    auto* errTitle = new QLabel(tpft::i18n::tr("无法加载地图数据", "Unable to Load Map Data"), errorPage);
    QFont errTitleFont = errTitle->font();
    errTitleFont.setPointSize(16);
    errTitleFont.setBold(true);
    errTitle->setFont(errTitleFont);
    errTitle->setAlignment(Qt::AlignCenter);

    m_errorLabel = new QLabel(errorPage);
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setAlignment(Qt::AlignCenter);
    m_errorLabel->setStyleSheet(QStringLiteral("color: #B44A3E; font-size: 13px;"));
    m_errorLabel->setMaximumWidth(560);

    auto* retryBtn = new QPushButton(tpft::i18n::tr("重新读取存档", "Reload Save"), errorPage);
    retryBtn->setMinimumHeight(36);
    retryBtn->setMinimumWidth(140);

    errLayout->addWidget(errTitle);
    errLayout->addWidget(m_errorLabel);
    errLayout->addWidget(retryBtn, 0, Qt::AlignCenter);
    m_stack->addWidget(errorPage);

    // Page 1: Interactive Map Workspace
    auto* mapPage = new QWidget(m_stack);
    auto* mapPageLayout = new QVBoxLayout(mapPage);
    mapPageLayout->setContentsMargins(8, 8, 8, 8);
    mapPageLayout->setSpacing(8);

    // Top Map Toolbar
    auto* toolbar = new QHBoxLayout();
    toolbar->setSpacing(8);

    m_normalToolsWidget = new QWidget(mapPage);

    auto* normalToolsLayout = new QHBoxLayout(m_normalToolsWidget);
    normalToolsLayout->setContentsMargins(0, 0, 0, 0);
    normalToolsLayout->setSpacing(10);

    auto* fitBtn = new QPushButton(tpft::i18n::tr("适应全图", "Fit All"), m_normalToolsWidget);
    auto* reloadBtn = new QPushButton(tpft::i18n::tr("导入/核验存档", "Import / Review Save"), m_normalToolsWidget);
    m_snapshotBtn = new QPushButton(tpft::i18n::tr("历史快照", "History Snapshots"), m_normalToolsWidget);
    m_snapshotBtn->setToolTip(tpft::i18n::tr(
        "查看并一键恢复历史 .tpft 自动备份快照",
        "View and restore automatic .tpft backup snapshots with a single click."));
    connect(m_snapshotBtn, &QPushButton::clicked, this, &ProfilerTab::onSnapshotsClicked);
    m_manageWaypointsBtn = new QPushButton(tpft::i18n::tr("管理路径点", "Manage Waypoints"), m_normalToolsWidget);
    m_manageWaypointsBtn->setToolTip(tpft::i18n::tr(
        "手动合并间距 >15m 的上下行分离路径点（保留各自真实3D坐标与上下行独立时分），或拆分已合并路径点",
        "Manually merge separated opposite-track waypoints (>15m apart, preserving exact 3D coordinates and directional timings), or split merged waypoints"));
    connect(m_manageWaypointsBtn, &QPushButton::clicked, this, &ProfilerTab::onManageWaypointsClicked);
    auto* thresholdBtn = new QPushButton(tpft::i18n::tr("核验阈值", "Thresholds"), m_normalToolsWidget);
    thresholdBtn->setToolTip(tpft::i18n::tr(
        "设置线路重合偏离的咽喉忽略距离与警告/报错阈值",
        "Set the distance to ignore near station throats and the warning and error thresholds for route overlap deviations."));

    m_gridCheck = new QCheckBox(tpft::i18n::tr("网格", "Grid"), m_normalToolsWidget);
    m_gridCheck->setChecked(true);
    m_stationCheck = new QCheckBox(tpft::i18n::tr("车站", "Stations"), m_normalToolsWidget);
    m_stationCheck->setChecked(true);
    m_labelCheck = new QCheckBox(tpft::i18n::tr("站名", "Labels"), m_normalToolsWidget);
    m_labelCheck->setChecked(true);

    normalToolsLayout->addWidget(fitBtn);
    normalToolsLayout->addWidget(reloadBtn);
    normalToolsLayout->addWidget(m_snapshotBtn);
    auto* stationsBtn = new QPushButton(i18n::tr("车站管理","Stations"),m_normalToolsWidget);
    normalToolsLayout->addWidget(stationsBtn);
    normalToolsLayout->addWidget(m_manageWaypointsBtn);
    normalToolsLayout->addWidget(thresholdBtn);
    normalToolsLayout->addSpacing(6);
    normalToolsLayout->addWidget(m_gridCheck);
    normalToolsLayout->addWidget(m_stationCheck);
    normalToolsLayout->addWidget(m_labelCheck);

    m_exportModeBtn = new QPushButton(tpft::i18n::tr("导出车次时刻表", "Export Train Timetable"), mapPage);
    m_exportModeBtn->setCheckable(true);
    m_exportModeBtn->setProperty("segmented", true);
    m_exportModeBtn->setToolTip(tpft::i18n::tr(
        "锁定当前标尺，通过地图或右侧线路顺序选站生成车次 XLSX 时刻表",
        "Lock the current ruler and select stations in order on the map or in the corridor panel "
        "to generate an XLSX train timetable."));

    m_deleteBtnsWidget = new QWidget(mapPage);
    auto* delBtnsLayout = new QHBoxLayout(m_deleteBtnsWidget);
    delBtnsLayout->setContentsMargins(0, 0, 0, 0);
    delBtnsLayout->setSpacing(6);

    m_delSegModeBtn = new QPushButton(tpft::i18n::tr("删除路段", "Delete Segment"), m_deleteBtnsWidget);
    m_delSegModeBtn->setCheckable(true);
    m_delSegModeBtn->setProperty("segmented", true);
    m_delSegModeBtn->setProperty("variant", QStringLiteral("danger"));
    m_delSegModeBtn->setToolTip(tpft::i18n::tr(
        "进入删除路段模式：在地图上点击错误路段，删除该路段及全部标尺数据",
        "Enter Delete Segment mode. Click an incorrect segment on the map to delete it "
        "and all associated ruler data."));

    m_delRulerModeBtn = new QPushButton(tpft::i18n::tr("删除标尺数据", "Delete Ruler Data"), m_deleteBtnsWidget);
    m_delRulerModeBtn->setCheckable(true);
    m_delRulerModeBtn->setProperty("segmented", true);
    m_delRulerModeBtn->setProperty("variant", QStringLiteral("danger"));
    m_delRulerModeBtn->setToolTip(tpft::i18n::tr(
        "进入删除标尺数据模式：仅删除当前标尺在选中路段上的数据",
        "Enter Delete Ruler Data mode. Delete only the current ruler's data for the selected segment."));

    delBtnsLayout->addWidget(m_delSegModeBtn);
    delBtnsLayout->addWidget(m_delRulerModeBtn);

    toolbar->addWidget(m_normalToolsWidget);
    toolbar->addStretch();
    toolbar->addWidget(m_exportModeBtn);
    toolbar->addWidget(m_deleteBtnsWidget);
    mapPageLayout->addLayout(toolbar);

    // Delete-Mode Warning Banner
    m_deleteBanner = new QFrame(mapPage);
    m_deleteBanner->setProperty("banner", QStringLiteral("danger"));
    auto* bannerLayout = new QHBoxLayout(m_deleteBanner);
    bannerLayout->setContentsMargins(12, 8, 12, 8);
    bannerLayout->setSpacing(12);

    m_deleteBannerLabel = new QLabel(m_deleteBanner);
    m_deleteBannerLabel->setWordWrap(true);

    auto* exitDelBtn = new QPushButton(tpft::i18n::tr("退出删除模式 (Esc)", "Exit Delete Mode (Esc)"), m_deleteBanner);
    exitDelBtn->setFixedHeight(28);

    bannerLayout->addWidget(m_deleteBannerLabel, 1);
    bannerLayout->addWidget(exitDelBtn);
    m_deleteBanner->setVisible(false);
    mapPageLayout->addWidget(m_deleteBanner);

    // Export-Mode Interactive Banner
    m_exportBanner = new QFrame(mapPage);
    m_exportBanner->setStyleSheet(QStringLiteral(
        "QFrame { background: #EFF6FF; border: 1px solid #93C5FD; border-radius: 5px; }"));
    auto* exportBannerLayout = new QHBoxLayout(m_exportBanner);
    exportBannerLayout->setContentsMargins(12, 8, 12, 8);
    exportBannerLayout->setSpacing(10);

    m_exportBannerLabel = new QLabel(m_exportBanner);
    m_exportBannerLabel->setWordWrap(true);
    m_exportBannerLabel->setStyleSheet(QStringLiteral("color: #1E3A8A; font-size: 12px; border: none;"));

    m_exportNextLegBtn = new QPushButton(tpft::i18n::tr("进入下一段", "Next Leg"), m_exportBanner);
    m_exportNextLegBtn->setFixedHeight(28);
    m_exportNextLegBtn->setToolTip(tpft::i18n::tr(
        "冻结当前段，以当前末站为起点继续选择下一段（用于折返、套跑或往返闭合）",
        "Lock the current leg and start the next leg at its final station for turnbacks, "
        "interlined services or round trips."));
    m_exportNextLegBtn->setEnabled(false);

    m_exportMirrorCloseBtn = new QPushButton(tpft::i18n::tr("原路折返闭合", "Mirror Return && Close"), m_exportBanner);
    m_exportMirrorCloseBtn->setFixedHeight(28);
    m_exportMirrorCloseBtn->setToolTip(tpft::i18n::tr(
        "按当前已选径路与停站方案自动反向折返回到起点站，严格区分上下行标尺",
        "Automatically return to the starting station by reversing the selected route and stopping pattern, "
        "using the correct ruler for each direction."));
    m_exportMirrorCloseBtn->setEnabled(false);

    m_exportUndoBtn = new QPushButton(tpft::i18n::tr("撤销一步", "Undo Step"), m_exportBanner);
    m_exportUndoBtn->setFixedHeight(28);
    m_exportUndoBtn->setEnabled(false);

    m_exportGenBtn = new QPushButton(tpft::i18n::tr("生成 XLSX", "Generate XLSX"), m_exportBanner);
    m_exportGenBtn->setFixedHeight(28);
    m_exportGenBtn->setEnabled(false);

    auto* exitExportBtn = new QPushButton(tpft::i18n::tr("退出导出 (Esc)", "Exit Export (Esc)"), m_exportBanner);
    exitExportBtn->setFixedHeight(28);

    exportBannerLayout->addWidget(m_exportBannerLabel, 1);
    exportBannerLayout->addWidget(m_exportNextLegBtn);
    exportBannerLayout->addWidget(m_exportMirrorCloseBtn);
    exportBannerLayout->addWidget(m_exportUndoBtn);
    exportBannerLayout->addWidget(m_exportGenBtn);
    exportBannerLayout->addWidget(exitExportBtn);
    m_exportBanner->setProperty("banner", QStringLiteral("info"));
    m_exportBanner->setStyleSheet(QString());
    m_exportBannerLabel->setStyleSheet(QString());
    m_exportBanner->setVisible(false);
    mapPageLayout->addWidget(m_exportBanner);

    // Splitter: MapCanvas (left) + Right Panel
    auto* splitter = new QSplitter(Qt::Horizontal, mapPage);
    splitter->setChildrenCollapsible(true);

    m_mapCanvas = new MapCanvas(splitter);
    splitter->addWidget(m_mapCanvas);

    // Right Panel inside a vertical QScrollArea so banners never crush the Global Corridors area
    auto* rightScroll = new QScrollArea(splitter);
    rightScroll->setWidgetResizable(true);
    rightScroll->setFrameShape(QFrame::NoFrame);
    rightScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rightScroll->setMinimumWidth(340);
    rightScroll->setMaximumWidth(500);

    m_rightPanel = new QWidget(rightScroll);
    m_rightPanel->setObjectName(QStringLiteral("profilerRightPanel"));
    m_rightPanel->setStyleSheet(QStringLiteral(
        "QWidget#profilerRightPanel QGroupBox {"
        "  background: transparent;"
        "  border: none;"
        "  border-top: 1px solid %1;"
        "  border-radius: 0px;"
        "  margin-top: 0.8em;"
        "  padding-top: 0.7em;"
        "}"
        "QWidget#profilerRightPanel QGroupBox::title {"
        "  subcontrol-origin: margin;"
        "  subcontrol-position: top left;"
        "  left: 6px;"
        "  padding: 0px 6px;"
        "  color: %2;"
        "  background-color: %3;"
        "  font-weight: bold;"
        "}")
        .arg(QColor(theme::kBorder).name(),
             QColor(theme::kTextPrimary).name(),
             QColor(theme::kSurface).name()));
    rightScroll->setWidget(m_rightPanel);

    // Include tables, lists, combo boxes and viewports created later.
    new WheelGuardFilter(m_rightPanel);

    auto* rightLayout = new QVBoxLayout(m_rightPanel);
    rightLayout->setContentsMargins(8, 2, 4, 2);
    rightLayout->setSpacing(10);

    // --- Top Section: Ruler Switcher & Status Map Toggle ---
    m_rulerGroup = new QGroupBox(tpft::i18n::tr("标尺与地图视图", "Ruler && Map View"), m_rightPanel);

    auto* rulerLayout = new QVBoxLayout(m_rulerGroup);
    rulerLayout->setContentsMargins(8, 8, 8, 8);
    rulerLayout->setSpacing(6);

    auto* rulerRow = new QHBoxLayout();
    rulerRow->setSpacing(6);
    m_rulerCombo = new QComboBox(m_rulerGroup);
    m_rulerCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_renameRulerBtn = new QPushButton(tpft::i18n::tr("重命名", "Rename"), m_rulerGroup);
    m_renameRulerBtn->setMinimumWidth(58);
    m_mergeRulersBtn = new QPushButton(tpft::i18n::tr("合并", "Merge"), m_rulerGroup);
    m_mergeRulersBtn->setMinimumWidth(52);
    m_mergeRulersBtn->setToolTip(tpft::i18n::tr(
        "按优先级合并多个标尺（冲突时服从高优先级）",
        "Merge multiple rulers by priority. Higher-priority rulers take precedence when data conflicts."));
    rulerRow->addWidget(m_rulerCombo, 1);
    rulerRow->addWidget(m_renameRulerBtn);
    rulerRow->addWidget(m_mergeRulersBtn);
    rulerLayout->addLayout(rulerRow);

    m_rulerHintLabel = new QLabel(m_rulerGroup);
    m_rulerHintLabel->setWordWrap(true);
    m_rulerHintLabel->setStyleSheet(QStringLiteral("color: #B45309; font-size: 11px;"));
    m_rulerHintLabel->setVisible(false);
    rulerLayout->addWidget(m_rulerHintLabel);

    m_statusModeCheck = new QCheckBox(tpft::i18n::tr(
        "显示当前标尺数据状态（冷色状态图）", "Show Current Ruler Data Status"), m_rulerGroup);
    m_statusModeCheck->setToolTip(tpft::i18n::tr(
        "关闭：暖色速度图（按实测最高速着色）\n"
        "开启：冷色信息状态图（灰虚线=未录入、蓝虚线=仅停站、紫虚线=仅跨站、翠绿实线=完整）",
        "Off: Warm-colored speed map based on measured maximum speeds.\n"
        "On: Cool-colored data status map (dashed gray = no data, dashed blue = stopping only, "
        "dashed purple = non-stop only, solid green = complete)."));
    rulerLayout->addWidget(m_statusModeCheck);

    rightLayout->addWidget(m_rulerGroup);

    // --- Export Mode Only: Cumulative Selected Route & Closure Status Panel ---
    m_exportHistoryGroup = new QGroupBox(tpft::i18n::tr(
        "已选交路（全部历史车站）", "Selected Route History"), m_rightPanel);
    m_exportHistoryGroup->setVisible(false);
    auto* histLayout = new QVBoxLayout(m_exportHistoryGroup);
    histLayout->setContentsMargins(8, 8, 8, 8);
    histLayout->setSpacing(6);

    m_exportClosureLabel = new QLabel(m_exportHistoryGroup);
    m_exportClosureLabel->setWordWrap(true);
    m_exportClosureLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #334155;"));
    histLayout->addWidget(m_exportClosureLabel);

    m_exportHistoryTable = new QTableWidget(0, 4, m_exportHistoryGroup);
    m_exportHistoryTable->setHorizontalHeaderLabels({
        QStringLiteral("#"),
        tpft::i18n::tr("段落", "Leg"),
        tpft::i18n::tr("车站", "Station"),
        tpft::i18n::tr("业务", "Service")
    });
    m_exportHistoryTable->verticalHeader()->setVisible(false);
    m_exportHistoryTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_exportHistoryTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_exportHistoryTable->setAlternatingRowColors(true);
    m_exportHistoryTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_exportHistoryTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_exportHistoryTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_exportHistoryTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_exportHistoryTable->setMinimumHeight(170);
    m_exportHistoryTable->setMaximumHeight(240);
    histLayout->addWidget(m_exportHistoryTable);

    rightLayout->addWidget(m_exportHistoryGroup);

    // --- Bottom Section: Global Corridors ---
    m_corridorGroup = new QGroupBox(tpft::i18n::tr(
        "全局线路（不受标尺影响）", "Global Corridors"), m_rightPanel);
    m_corridorGroup->setMinimumHeight(340);

    auto* corridorLayout = new QVBoxLayout(m_corridorGroup);
    corridorLayout->setSpacing(8);

    auto* corridorBtnRow = new QHBoxLayout();
    m_newCorridorBtn = new QPushButton(tpft::i18n::tr("＋ 新建线路", "+ New Corridor"), m_corridorGroup);
    m_delCorridorBtn = new QPushButton(tpft::i18n::tr("删除线路", "Delete Corridor"), m_corridorGroup);
    m_delCorridorBtn->setEnabled(false);
    corridorBtnRow->addWidget(m_newCorridorBtn, 1);
    corridorBtnRow->addWidget(m_delCorridorBtn);
    corridorLayout->addLayout(corridorBtnRow);

    // Inline builder box
    m_builderBox = new QGroupBox(tpft::i18n::tr("正在构建新线路", "Building a New Corridor"), m_corridorGroup);
    auto* builderLayout = new QVBoxLayout(m_builderBox);
    builderLayout->setSpacing(6);

    m_corridorNameEdit = new QLineEdit(m_builderBox);
    m_corridorNameEdit->setPlaceholderText(tpft::i18n::tr(
        "输入线路名，例如：沪宁线", "Enter a corridor name, e.g. Shanghai-Nanjing"));
    builderLayout->addWidget(m_corridorNameEdit);

    m_builderPreviewLabel = new QLabel(m_builderBox);
    m_builderPreviewLabel->setWordWrap(true);
    m_builderPreviewLabel->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px;"));
    builderLayout->addWidget(m_builderPreviewLabel);

    auto* builderBtnRow = new QHBoxLayout();
    auto* undoBtn = new QPushButton(tpft::i18n::tr("撤销", "Undo"), m_builderBox);
    auto* finishBtn = new QPushButton(tpft::i18n::tr("完成", "Finish"), m_builderBox);
    auto* cancelBtn = new QPushButton(tpft::i18n::tr("取消", "Cancel"), m_builderBox);
    builderBtnRow->addWidget(undoBtn);
    builderBtnRow->addWidget(finishBtn);
    builderBtnRow->addWidget(cancelBtn);
    builderLayout->addLayout(builderBtnRow);

    m_builderBox->setVisible(false);
    corridorLayout->addWidget(m_builderBox);

    // Two-column split: Left bordered sheet blocks | Right 2-col station & time table
    auto* sheetArea = new QHBoxLayout();
    sheetArea->setSpacing(6);

    m_corridorTabList = new QListWidget(m_corridorGroup);
    m_corridorTabList->setFixedWidth(122);
    m_corridorTabList->setSelectionMode(QAbstractItemView::NoSelection);
    m_corridorTabList->setSpacing(4);
    m_corridorTabList->setStyleSheet(QStringLiteral(
        "QListWidget { background: #E2E8F0; border: 1px solid #CBD5E1; border-radius: 5px; padding: 4px; }"
        "QListWidget::item { background: #FFFFFF; border: 1px solid #CBD5E1; border-radius: 4px; "
        "                    padding: 7px 8px; color: #334155; }"
        "QListWidget::item:hover { background: #F1F5F9; border-color: #94A3B8; }"));

    m_corridorStationTable = new QTableWidget(0, 2, m_corridorGroup);
    m_corridorStationTable->setHorizontalHeaderLabels({
        tpft::i18n::tr("沿途车站", "Stations"),
        tpft::i18n::tr("站间时间", "Travel Time")
    });
    m_corridorStationTable->verticalHeader()->setVisible(false);
    m_corridorStationTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_corridorStationTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_corridorStationTable->setAlternatingRowColors(true);
    m_corridorStationTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_corridorStationTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);

    sheetArea->addWidget(m_corridorTabList);
    sheetArea->addWidget(m_corridorStationTable, 1);
    corridorLayout->addLayout(sheetArea, 1);

    auto* hoverHint = new QLabel(
        tpft::i18n::tr(
            "提示：所有修改均自动保存至项目文件。导出模式下可交替点击地图或右侧线路车站顺序排图。",
            "Tip: All changes are automatically saved to the project file. In export mode, you can select stations "
            "in sequence using either the map or the corridor panel, switching between them as needed."),
        m_corridorGroup);
    hoverHint->setWordWrap(true);
    hoverHint->setStyleSheet(QStringLiteral("color: #64748B; font-size: 11px;"));
    corridorLayout->addWidget(hoverHint);

    rightLayout->addWidget(m_corridorGroup, 1);

    splitter->addWidget(rightScroll);
    splitter->setStretchFactor(0, 4);
    splitter->setStretchFactor(1, 1);
    mapPageLayout->addWidget(splitter, 1);
    m_stack->addWidget(mapPage);

    // Connections
    connect(retryBtn, &QPushButton::clicked, this, &ProfilerTab::importOrRefreshSave);
    connect(reloadBtn, &QPushButton::clicked, this, &ProfilerTab::importOrRefreshSave);
    connect(thresholdBtn, &QPushButton::clicked, this, &ProfilerTab::onThresholdSettingsClicked);
    connect(fitBtn, &QPushButton::clicked, m_mapCanvas, &MapCanvas::fitMapToView);
    connect(m_gridCheck, &QCheckBox::toggled, m_mapCanvas, &MapCanvas::setShowGrid);
    connect(m_stationCheck, &QCheckBox::toggled, m_mapCanvas, &MapCanvas::setShowStations);
    connect(m_labelCheck, &QCheckBox::toggled, m_mapCanvas, &MapCanvas::setShowStationLabels);

    connect(m_delSegModeBtn, &QPushButton::toggled, this, &ProfilerTab::onToggleDeleteSegmentMode);
    connect(m_delRulerModeBtn, &QPushButton::toggled, this, &ProfilerTab::onToggleDeleteRulerDataMode);
    connect(exitDelBtn, &QPushButton::clicked, this, &ProfilerTab::exitDeleteMode);

    connect(m_exportModeBtn, &QPushButton::toggled, this, &ProfilerTab::onToggleExportMode);
    connect(m_exportNextLegBtn, &QPushButton::clicked, this, &ProfilerTab::onCommitNextExportLeg);
    connect(m_exportMirrorCloseBtn, &QPushButton::clicked, this, &ProfilerTab::onMirrorCloseExportRoute);
    connect(m_exportUndoBtn, &QPushButton::clicked, this, &ProfilerTab::onUndoExportStep);
    connect(m_exportGenBtn, &QPushButton::clicked, this, &ProfilerTab::onGenerateXlsxClicked);
    connect(exitExportBtn, &QPushButton::clicked, this, &ProfilerTab::exitExportMode);

    connect(m_rulerCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &ProfilerTab::onRulerComboChanged);
    connect(m_renameRulerBtn, &QPushButton::clicked, this, &ProfilerTab::onRenameRulerClicked);
    connect(m_mergeRulersBtn, &QPushButton::clicked, this, &ProfilerTab::onMergeRulersClicked);
    connect(m_statusModeCheck, &QCheckBox::toggled, this, &ProfilerTab::onStatusModeToggled);

    auto manage = [this](const QString& id) {
        if (manageStations(this,m_config.projectFilePath,m_model,m_mapCanvas,id)) refreshStationRelations();
    };
    connect(stationsBtn,&QPushButton::clicked,this,[manage]{manage({});});
    connect(m_mapCanvas,&MapCanvas::manageStationRequested,this,manage);
    connect(m_mapCanvas, &MapCanvas::stationClicked, this, &ProfilerTab::onStationClicked);
    connect(m_mapCanvas, &MapCanvas::segmentClicked, this, &ProfilerTab::onSegmentClicked);
    connect(m_mapCanvas, &MapCanvas::emptyClicked, this, &ProfilerTab::onEmptyClicked);
    connect(m_mapCanvas, &MapCanvas::segmentDeleteRequested, this, &ProfilerTab::onDeleteSegmentRequested);

    connect(m_newCorridorBtn, &QPushButton::clicked, this, &ProfilerTab::onStartNewCorridor);
    connect(m_delCorridorBtn, &QPushButton::clicked, this, &ProfilerTab::onDeleteSelectedCorridor);
    connect(undoBtn, &QPushButton::clicked, this, &ProfilerTab::onUndoCorridorStep);
    connect(finishBtn, &QPushButton::clicked, this, &ProfilerTab::onFinishNewCorridor);
    connect(cancelBtn, &QPushButton::clicked, this, &ProfilerTab::onCancelNewCorridor);
    connect(m_corridorTabList, &QListWidget::itemClicked, this, &ProfilerTab::onCorridorTabClicked);
    connect(m_corridorStationTable, &QTableWidget::cellClicked,
            this, &ProfilerTab::onCorridorStationCellClicked);

    // Keep Escape available while focus is inside a child table or combo box.
    auto* escShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escShortcut, &QShortcut::activated, this, [this]() {
        if (m_deleteMode != MapDeleteMode::None) {
            exitDeleteMode();
        } else if (m_isExportMode) {
            exitExportMode();
        }
    });

    // Restore the user's layout after the initial splitter sizes are configured.
    const QString splitterStateKey = QStringLiteral("ProfilerTab/splitterState");
    {
        QSettings settings;
        if (settings.contains(splitterStateKey)) {
            splitter->restoreState(settings.value(splitterStateKey).toByteArray());
        }
    }
    connect(splitter, &QSplitter::splitterMoved, this,
            [splitter, splitterStateKey](int, int) {
                QSettings settings;
                settings.setValue(splitterStateKey, splitter->saveState());
            });

    loadProjectAndRefresh(preloadedRoot);
}

void ProfilerTab::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        if (m_deleteMode != MapDeleteMode::None) {
            exitDeleteMode();
            event->accept();
            return;
        }
        if (m_isExportMode) {
            exitExportMode();
            event->accept();
            return;
        }
    }
    QWidget::keyPressEvent(event);
}

void ProfilerTab::loadProjectAndRefresh(const QJsonObject* preloadedRoot) {
    if (preloadedRoot && !preloadedRoot->isEmpty()) {
        if (preloadedRoot->contains(QStringLiteral("profiler")) &&
            preloadedRoot->value(QStringLiteral("profiler")).isObject()) {
            m_model = ProfilerModel::fromJson(preloadedRoot->value(QStringLiteral("profiler")).toObject());
        } else {
            m_model = ProfilerModel();
        }
    } else {
        ProfilerModel::loadFromProjectFile(m_config.projectFilePath, &m_model);
    }

    // If this project already has saved data in .tpft, restore it directly without re-importing .sav.lua!
    if (m_model.hasValidMap()) {
        // Detect legacy .tpft saved before physics dynamics & junction passThroughPairs were persisted
        bool needsCalibrationUpgrade = false;
        for (const auto& r : m_model.rulers) {
            if (!r.segments.isEmpty() && !r.dynamics.valid) {
                needsCalibrationUpgrade = true;
                break;
            }
        }
        if (needsCalibrationUpgrade && !m_config.saveFilePath.isEmpty()) {
            SaveMapData saveData = loadSaveMapData(m_config.saveFilePath);
            if (saveData.ok && !saveData.tracks.isEmpty()) {
                auto rel = StationRelations::load(m_config.projectFilePath);
                const auto yards = loadStationLayoutsFromProject(m_config.projectFilePath);
                rel.discover(saveData.nodes, &yards);
                rel.resolveVisits(saveData);
                filterAndMergeSaveWaypoints(&saveData, QStringLiteral("#"), m_config.waypointMergeRadiusM);
    // Apply user's manually merged multi-anchor waypoints from m_model onto saveData so
    // preview, ImportReviewDialog, pruning, and staged.nodes all share the merged logical nodes.
    {
        QHash<QString, QString> absorbedToLogical;
        for (auto mit = m_model.nodes.constBegin(); mit != m_model.nodes.constEnd(); ++mit) {
            if (!mit->isMergedWaypoint()) continue;
            StationNode logical = mit.value();
            bool anyPresent = false;
            double sx = 0.0, sy = 0.0, sz = 0.0;
            for (auto& anc : logical.mergedAnchors) {
                if (saveData.nodes.contains(anc.sourceId)) {
                    const StationNode& fresh = saveData.nodes.value(anc.sourceId);
                    if (!fresh.isMergedWaypoint()) {
                        anc.x = fresh.x;
                        anc.y = fresh.y;
                        anc.z = fresh.z;
                    }
                    anyPresent = true;
                }
                sx += anc.x;
                sy += anc.y;
                sz += anc.z;
            }
            if (!anyPresent) continue;
            const double inv = 1.0 / static_cast<double>(logical.mergedAnchors.size());
            logical.x = sx * inv;
            logical.y = sy * inv;
            logical.z = sz * inv;
            for (const auto& anc : logical.mergedAnchors) {
                saveData.nodes.remove(anc.sourceId);
                absorbedToLogical.insert(anc.sourceId, logical.id);
            }
            saveData.nodes.insert(logical.id, logical);
        }
        if (!absorbedToLogical.isEmpty()) {
            for (auto lit = saveData.lines.begin(); lit != saveData.lines.end(); ++lit) {
                QVector<QString> remapped;
                for (const QString& sid : lit->stopNodeIds) {
                    const QString mapped = absorbedToLogical.value(sid, sid);
                    if (remapped.isEmpty() || remapped.back() != mapped) {
                        remapped.push_back(mapped);
                    }
                }
                lit->stopNodeIds = std::move(remapped);
            }
        }
    }
                MergeOptions opts;
                opts.allowDivergenceWarnings = true;
                opts.onlyUpdateExistingSegments = true;
                opts.onlyUpdateExistingRulers = true;
                mergeSaveDataIntoModel(saveData, m_model, opts);
                persistModel();
            }
        }

        if (m_model.pruneEmptyRulers() > 0) {
            persistModel();
        }
        refreshRulerCombo();
        m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
        refreshStationRelations();
        m_mapCanvas->setModel(&m_model);
        refreshCorridorTabs();
        applyActiveCorridorHighlight();
        m_stack->setCurrentIndex(1);
        return;
    }

    // Brand-new project: run initial .sav.lua import with per-train review wizard
    m_errorLabel->setText(tpft::i18n::tr("尚未导入地图数据，请点击「重新读取存档」。",
                                        "No map data has been imported. Click \"Reload Save\"."));
    runSaveImport();
}

void ProfilerTab::refreshStationRelations() {
    auto relations = StationRelations::load(m_config.projectFilePath);
    const auto yards = loadStationLayoutsFromProject(m_config.projectFilePath);
    relations.discover(m_model.nodes, &yards);
    m_mapCanvas->setRelations(relations);
    m_mapCanvas->refreshVisuals();
}

void ProfilerTab::importOrRefreshSave() {
    runSaveImport();
}

void ProfilerTab::runSaveImport() {
    // Reload latest waypointPrefix / mergeRadius from .tpft in case user changed it in TimetableTab
    ProjectConfig latestCfg;
    if (!m_config.projectFilePath.isEmpty() && ProjectConfig::loadFromFile(m_config.projectFilePath, &latestCfg)) {
        m_config.waypointPrefix = latestCfg.waypointPrefix;
        m_config.waypointMergeRadiusM = latestCfg.waypointMergeRadiusM;
    }

    SaveMapData saveData = loadSaveMapData(m_config.saveFilePath);
    if (!saveData.ok) {
        if (!m_model.hasValidMap()) {
            m_mapCanvas->clearMap();
            m_errorLabel->setText(saveData.errorMessage);
            m_stack->setCurrentIndex(0);
            return;
        }
        QMessageBox::warning(this, tpft::i18n::tr("存档读取失败", "Failed to Read Save"), saveData.errorMessage);
        return;
    }
    auto stationRelations = StationRelations::load(m_config.projectFilePath);
    const auto yards = loadStationLayoutsFromProject(m_config.projectFilePath);
    stationRelations.discover(saveData.nodes, &yards);
    stationRelations.resolveVisits(saveData);
    filterAndMergeSaveWaypoints(&saveData, QStringLiteral("#"), m_config.waypointMergeRadiusM);
    // Apply user's manually merged multi-anchor waypoints from m_model onto saveData so
    // preview, ImportReviewDialog, pruning, and staged.nodes all share the merged logical nodes.
    {
        QHash<QString, QString> absorbedToLogical;
        for (auto mit = m_model.nodes.constBegin(); mit != m_model.nodes.constEnd(); ++mit) {
            if (!mit->isMergedWaypoint()) continue;
            StationNode logical = mit.value();
            bool anyPresent = false;
            double sx = 0.0, sy = 0.0, sz = 0.0;
            for (auto& anc : logical.mergedAnchors) {
                if (saveData.nodes.contains(anc.sourceId)) {
                    const StationNode& fresh = saveData.nodes.value(anc.sourceId);
                    if (!fresh.isMergedWaypoint()) {
                        anc.x = fresh.x;
                        anc.y = fresh.y;
                        anc.z = fresh.z;
                    }
                    anyPresent = true;
                }
                sx += anc.x;
                sy += anc.y;
                sz += anc.z;
            }
            if (!anyPresent) continue;
            const double inv = 1.0 / static_cast<double>(logical.mergedAnchors.size());
            logical.x = sx * inv;
            logical.y = sy * inv;
            logical.z = sz * inv;
            for (const auto& anc : logical.mergedAnchors) {
                saveData.nodes.remove(anc.sourceId);
                absorbedToLogical.insert(anc.sourceId, logical.id);
            }
            saveData.nodes.insert(logical.id, logical);
        }
        if (!absorbedToLogical.isEmpty()) {
            for (auto lit = saveData.lines.begin(); lit != saveData.lines.end(); ++lit) {
                QVector<QString> remapped;
                for (const QString& sid : lit->stopNodeIds) {
                    const QString mapped = absorbedToLogical.value(sid, sid);
                    if (remapped.isEmpty() || remapped.back() != mapped) {
                        remapped.push_back(mapped);
                    }
                }
                lit->stopNodeIds = std::move(remapped);
            }
        }
    }

    const bool hadValidMap = m_model.hasValidMap();
    SaveMapData dataToImport = filterNewTracks(saveData, m_model);
    const auto currentSaveNodes = saveData.nodes.values();
    auto makePreview = [&]() {
        SaveImportPreview p = previewSaveImportChanges(m_model, currentSaveNodes, dataToImport.tracks);
        if (currentSaveNodes.isEmpty()) {
            p.removedNodeCount = p.removedSegmentCount = p.stitchedSegmentCount = 0;
            p.removedNodeNames.clear();
            p.removedSegmentDescriptions.clear();
        }
        return p;
    };
    SaveImportPreview preview = makePreview();
    bool cleanupOnly = false;
    if (dataToImport.tracks.isEmpty()) {
        if (hadValidMap && (preview.removedNodeCount > 0 || preview.splitSegmentCount > 0)) {
            QStringList parts;
            if (preview.removedNodeCount > 0) {
                parts.push_back(tpft::i18n::tr("待清理已删站：%1（预计缝合 %2 段、移除 %3 段）",
                                               "Deleted stations to clean up: %1 (estimated segments to stitch: %2; segments to remove: %3)")
                                    .arg(preview.removedNodeNames.join(tpft::i18n::tr("、", ", ")))
                                    .arg(preview.stitchedSegmentCount)
                                    .arg(preview.removedSegmentCount));
            }
            if (preview.splitSegmentCount > 0) {
                parts.push_back(tpft::i18n::tr("检测到新 # 路径点位于已有路段上，将自动无损切分 %1 段（保留全部标尺与全局线路，无需重跑）：\n• %2",
                                               "New # Waypoints were detected on existing segments. %1 segment(s) will be split automatically without data loss. All Rulers and Global Corridors will be preserved; no retesting is required:\n• %2")
                                    .arg(preview.splitSegmentCount)
                                    .arg(preview.splitSegmentDescriptions.join(QStringLiteral("\n• "))));
            }
            parts.push_back(tpft::i18n::tr("\n是否立即执行？点否将保持现状不做任何修改。",
                                           "\nApply these changes now? Select No to leave everything unchanged."));
            if (QMessageBox::question(this, tpft::i18n::tr("确认路网拓扑同步", "Confirm Network Topology Sync"),
                    parts.join(QStringLiteral("\n\n")),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes) return;
            cleanupOnly = true;
        } else if (hadValidMap && !saveData.tracks.isEmpty()) {
            QMessageBox box(QMessageBox::Question, tpft::i18n::tr("未检测到新录制车次", "No New Recorded Runs"),
                            tpft::i18n::tr("当前录制记录均已导入。是否重新核验全部轨迹？",
                                           "All recordings have already been imported. Review all recorded tracks again?"),
                            QMessageBox::Cancel, this);
            auto* force = box.addButton(tpft::i18n::tr("重新标定全部", "Recalibrate All"), QMessageBox::AcceptRole);
            box.exec();
            if (box.clickedButton() != force) return;
            dataToImport = saveData;
            preview = makePreview();
        } else if (QMessageBox::question(this, tpft::i18n::tr("暂无录制数据", "No Recorded Data"),
                       tpft::i18n::tr("当前没有待导入的轨迹。是否同步地图及站点信息？",
                                      "There are no recorded tracks to import. Sync map and station data?"),
                       QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
    }

    MergeSaveOptions mergeOpts;
    const bool shouldMergeTracks = !dataToImport.tracks.isEmpty();
    bool hasLegs = false;
    int syncedDoorAdded = 0;
    int syncedDoorUpdated = 0;
    if (shouldMergeTracks) {
        ImportReviewDialog reviewDlg(dataToImport, this);
        reviewDlg.setImportPreview(preview);
        if (reviewDlg.exec() != QDialog::Accepted) return;
        hasLegs = reviewDlg.hasPages();
        mergeOpts.overwriteMatchedSegments = reviewDlg.overwriteMatchedSegments();
        mergeOpts.obsoleteDirectSegmentIdsToRemove = reviewDlg.selectedObsoleteDirectSegmentIds();
    }

    // Keep even the divergence confirmation transactional; don't rotate a backup on cancel.
    ProfilerModel staged = m_model;
    staged.mapInfo = saveData.mapInfo;
    PruneObsoleteSummary pruned;
    WaypointSplitSummary splitSummary;
    if (!saveData.nodes.isEmpty()) {
        pruned = pruneObsoleteNodesAndSegments(staged, saveData.nodes);
        staged.nodes = saveData.nodes;
        // Preserve relation evidence from a newer project when a legacy save
        // still has nodes without construction/type metadata.
        for (auto it = staged.nodes.begin(); it != staged.nodes.end(); ++it) {
            const auto previous = m_model.nodes.constFind(it.key());
            if (previous == m_model.nodes.cend()) continue;
            if (it->constructionId.isEmpty()) it->constructionId = previous->constructionId;
            if (it->railKind.isEmpty() || it->railKind == QStringLiteral("unknown")) {
                it->railKind = previous->railKind;
            }
        }
        splitSummary = splitSegmentsByWaypoints(staged);
    }
    if (hasLegs) {
        ImportMergeSummary summary = mergeSaveDataIntoModel(dataToImport, staged, {false}, mergeOpts);

        if (summary.abortedForConfirmation) {
            QStringList warnLines;
            QSet<QString> seenWarn;
            for (const auto& w : summary.warnings) {
                const QString dedupKey = w.existingSegmentId + QLatin1Char('|') + w.trackLabel;
                if (seenWarn.contains(dedupKey)) continue;
                seenWarn.insert(dedupKey);
                warnLines.push_back(QStringLiteral("• %1").arg(w.message));
            }

            QDialog warnDlg(this);
            warnDlg.setWindowTitle(tpft::i18n::tr("检测到疑似较长咽喉 / 局部走线偏离",
                                                  "Possible Long Station Throat / Local Track Divergence"));
            warnDlg.resize(700, 440);
            auto* wl = new QVBoxLayout(&warnDlg);
            auto* wHeader = new QLabel(tpft::i18n::tr(
                "以下 %1 处区间与已有线路重合，但正线部分存在超过忽略阈值（%2 m）的局部偏离：\n"
                "若确认这属于正常分线/较长咽喉或可接受的局部股道差异，请点击「确认合并」；否则点击「取消」放弃本次导入。",
                "The following %1 segment(s) overlap existing routes, but local divergence on the main track exceeds the ignore threshold (%2 m):\n"
                "If this is due to normal track branching, a long station throat, or an acceptable local track difference, click \"Confirm Merge\". Otherwise, click \"Cancel\" to abort this import.")
                .arg(warnLines.size())
                .arg(m_model.throatIgnoreM, 0, 'f', 0), &warnDlg);
            wHeader->setWordWrap(true);
            wl->addWidget(wHeader);

            auto* wText = new QPlainTextEdit(&warnDlg);
            wText->setReadOnly(true);
            wText->setPlainText(warnLines.join(QStringLiteral("\n\n")));
            wl->addWidget(wText, 1);

            auto* wBtns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &warnDlg);
            wBtns->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("确认合并", "Confirm Merge"));
            wBtns->button(QDialogButtonBox::Cancel)->setText(tpft::i18n::tr("取消", "Cancel"));
            connect(wBtns, &QDialogButtonBox::accepted, &warnDlg, &QDialog::accept);
            connect(wBtns, &QDialogButtonBox::rejected, &warnDlg, &QDialog::reject);
            wl->addWidget(wBtns);

            if (warnDlg.exec() == QDialog::Accepted) {
                summary = mergeSaveDataIntoModel(dataToImport, staged, {true}, mergeOpts);
            } else {
                return;
            }
        }

        if (shouldMergeTracks && !summary.errors.isEmpty()) {
            QStringList errLines;
            QSet<QString> seenErr;
            for (const auto& e : summary.errors) {
                const QString dedupKey = e.existingSegmentId + QLatin1Char('|') + e.trackLabel;
                if (seenErr.contains(dedupKey)) continue;
                seenErr.insert(dedupKey);
                errLines.push_back(QStringLiteral("• %1").arg(e.message));
            }

            QDialog errDlg(this);
            errDlg.setWindowTitle(tpft::i18n::tr("线路走线冲突（已拒绝合并）", "Track Alignment Conflict (Merge Rejected)"));
            errDlg.resize(700, 440);
            auto* el = new QVBoxLayout(&errDlg);
            auto* eHeader = new QLabel(tpft::i18n::tr(
                "检测到以下 %1 处区间与已有线路大幅重合但正线局部走线偏离超过上限（%2 m），已拒绝合并：",
                "The following %1 segment(s) substantially overlap existing routes, but local divergence on the main track exceeds the maximum allowed (%2 m). Their merge was rejected:")
                .arg(errLines.size())
                .arg(m_model.divergenceWarnMaxM, 0, 'f', 0), &errDlg);
            eHeader->setWordWrap(true);
            eHeader->setStyleSheet(QStringLiteral("color: #991B1B; font-weight: bold;"));
            el->addWidget(eHeader);

            auto* eText = new QPlainTextEdit(&errDlg);
            eText->setReadOnly(true);
            eText->setPlainText(errLines.join(QStringLiteral("\n\n")));
            el->addWidget(eText, 1);

            auto* eBtns = new QDialogButtonBox(QDialogButtonBox::Ok, &errDlg);
            eBtns->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("知道了", "OK"));
            connect(eBtns, &QDialogButtonBox::accepted, &errDlg, &QDialog::accept);
            el->addWidget(eBtns);
            errDlg.exec();
        }

        // Safety net: ensure any newly imported segment crossing a # waypoint is split & deduplicated.
        if (!staged.nodes.isEmpty()) {
            const WaypointSplitSummary postSplit = splitSegmentsByWaypoints(staged);
            splitSummary.splitCount += postSplit.splitCount;
            splitSummary.descriptions.append(postSplit.descriptions);
        }
    } else if (shouldMergeTracks) {
        // User confirmed reviewing tracks that had 0 complete station-to-station legs:
        // mark their track keys as imported so the session gets stamped synced in .sav.lua
        // instead of staying stuck as "未同步" forever.
        for (const RecordedTrack& t : dataToImport.tracks) {
            const QString key = makeTrackKey(t);
            if (!key.isEmpty()) staged.importedTrackKeys.insert(key);
        }
    }

    QString snapReason;
    if (cleanupOnly) {
        QStringList parts;
        if (pruned.removedNodeNames.size() > 0) {
            parts.push_back(tpft::i18n::tr("删%1站", "Del%1St").arg(pruned.removedNodeNames.size()));
        }
        if (splitSummary.splitCount > 0) {
            parts.push_back(tpft::i18n::tr("切%1段", "Split%1Seg").arg(splitSummary.splitCount));
        }
        snapReason = parts.isEmpty()
                         ? tpft::i18n::tr("同步路网前", "Before Syncing Network")
                         : tpft::i18n::tr("同步路网前_%1", "Before Syncing Network (%1)").arg(parts.join(QLatin1Char('_')));
    } else if (shouldMergeTracks && !dataToImport.tracks.isEmpty()) {
        QStringList trainNames;
        for (const auto& t : dataToImport.tracks) {
            const QString nm = !t.firstCoachName.trimmed().isEmpty() ? t.firstCoachName.trimmed() : t.vehicleName.trimmed();
            if (!nm.isEmpty() && !trainNames.contains(nm)) trainNames.push_back(nm);
            if (trainNames.size() >= 2) break;
        }
        const QString who = trainNames.isEmpty()
                                ? tpft::i18n::tr("%1趟", "%1trains").arg(dataToImport.tracks.size())
                                : tpft::i18n::tr("%1等%2趟", "%1_%2trains").arg(trainNames.join(QLatin1Char('+'))).arg(dataToImport.tracks.size());
        const int segDelta = std::max(0, static_cast<int>(staged.segments.size()) - static_cast<int>(m_model.segments.size()));
        snapReason = tpft::i18n::tr("导入前_%1_+%2段", "Before Import (%1, +%2 segs)")
                         .arg(who)
                         .arg(segDelta);
    } else {
        snapReason = tpft::i18n::tr("同步存档前", "Before Syncing Save");
    }
    if (!snapshotBeforeChange(snapReason)) return;
    qSwap(m_model, staged);
    const bool persisted = persistModel();
    if (!persisted) {
        qSwap(m_model, staged);
        QMessageBox::warning(this, tpft::i18n::tr("同步失败", "Sync Failed"),
                             tpft::i18n::tr("无法保存项目，未应用本次同步。",
                                            "Could not save the project. No sync changes were applied."));
        return;
    }

    // Also sync any valid door open/close animations from imported tracks into doorAnimLibrary
    if (persisted && shouldMergeTracks &&
        !dataToImport.tracks.isEmpty() && !m_config.projectFilePath.isEmpty()) {
        if (DoorAnimTab::collectDoorAnimsFromTracks(
                m_config.projectFilePath, dataToImport.tracks, &syncedDoorAdded, &syncedDoorUpdated) &&
            (syncedDoorAdded > 0 || syncedDoorUpdated > 0)) {
            emit doorAnimLibraryUpdated();
        }
    }

    // Stamp synced recording sessions in .sav.lua (do NOT auto-delete; user cleans explicitly via top cache bar)
    if (persisted && !saveData.tracks.isEmpty() && !m_config.saveFilePath.isEmpty()) {
        QMap<int, bool> sessionAllSynced;
        for (const RecordedTrack& t : saveData.tracks) {
            if (t.sessionIndex <= 0) continue;
            const QString key = makeTrackKey(t);
            const bool synced = !key.isEmpty() && m_model.importedTrackKeys.contains(key);
            if (!sessionAllSynced.contains(t.sessionIndex)) {
                sessionAllSynced.insert(t.sessionIndex, synced);
            } else if (!synced) {
                sessionAllSynced[t.sessionIndex] = false;
            }
        }
        QSet<int> syncedSessionIndices;
        for (auto it = sessionAllSynced.constBegin(); it != sessionAllSynced.constEnd(); ++it) {
            if (it.value()) syncedSessionIndices.insert(it.key());
        }
        if (!syncedSessionIndices.isEmpty()) {
            stampSaveSessionsSynced(m_config.saveFilePath, syncedSessionIndices);
            emit saveCacheStatusChanged();
        }
    }

    if (shouldMergeTracks && !hasLegs) {
        QMessageBox::information(this, tpft::i18n::tr("无完整跨站区间", "No Complete Station-to-Station Segments"),
            tpft::i18n::tr("未生成站间标尺数据。开关门动画库新增 %1 款，更新 %2 款；轨迹缓存已保留。",
                           "No station-to-station Ruler data was generated. Door Animation Library: %1 added, %2 updated. The recorded track cache has been retained.")
                .arg(syncedDoorAdded).arg(syncedDoorUpdated));
    } else if (persisted && shouldMergeTracks && (syncedDoorAdded > 0 || syncedDoorUpdated > 0)) {
        QMessageBox::information(
            this, tpft::i18n::tr("标尺与开关门动画已同步", "Rulers and Door Animations Synced"),
            tpft::i18n::tr("标尺数据已成功入库，并顺带更新了「开关门动画库」（新增 %1 款，更新 %2 款）。\n"
                           "存档轨迹已标记为「已同步」；如需瘦身 .sav.lua，请在窗口顶部缓存栏手动点击「清理轨迹」。",
                           "Ruler data was saved successfully. The Door Animation Library was also updated (%1 added, %2 updated).\n"
                           "Recorded tracks in the save have been marked as \"Synced\". To reduce the size of the .sav.lua file, click \"Clear Tracks\" in the cache bar at the top of the window.")
                .arg(syncedDoorAdded)
                .arg(syncedDoorUpdated));
    }

    refreshAfterImport();
    if (cleanupOnly && pruned.removedSegmentCount > 0 && !saveData.tracks.isEmpty()) {
        QMessageBox box(QMessageBox::Question, tpft::i18n::tr("已清理历史站点", "Obsolete Stations Removed"),
                        tpft::i18n::tr("若仍有未缝合的区间，可使用存档轨迹重新标定。",
                                       "If any segments remain unstitched, you can recalibrate them using recorded tracks from the save."),
                        QMessageBox::Close, this);
        auto* recal = box.addButton(tpft::i18n::tr("立即重新标定", "Recalibrate Now"), QMessageBox::AcceptRole);
        box.exec();
        if (box.clickedButton() == recal) importOrRefreshSave();
    }
}

void ProfilerTab::refreshAfterImport() {
    if (m_isBuildingCorridor) onCancelNewCorridor();
    if (m_isExportMode) exitExportMode();
    exitDeleteMode();
    m_mapCanvas->clearTransientSelection();
    m_mapCanvas->setHighlightedPassStations({});
    refreshRulerCombo();
    m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
    refreshStationRelations();
    m_mapCanvas->setModel(&m_model);
    refreshCorridorTabs();
    applyActiveCorridorHighlight();
    if (!m_model.hasValidMap()) {
        m_mapCanvas->clearMap();
        m_errorLabel->setText(tpft::i18n::tr("当前项目暂无地图数据，请重新读取存档。",
                                            "This project has no map data. Please reload the save."));
    }
    m_stack->setCurrentIndex(m_model.hasValidMap() ? 1 : 0);
}

bool ProfilerTab::snapshotBeforeChange(const QString& reason) {
    QString err;
    if (createProjectSnapshot(m_config.projectFilePath, reason, 20, nullptr, &err)) return true;
    QMessageBox::warning(this, tpft::i18n::tr("无法创建历史快照", "Failed to Create History Snapshot"), err);
    return false;
}

void ProfilerTab::onSnapshotsClicked() {
    const auto snapshots = listProjectSnapshots(m_config.projectFilePath);
    if (snapshots.isEmpty()) {
        QMessageBox::information(this, tpft::i18n::tr("历史快照", "History Snapshots"),
            tpft::i18n::tr("当前项目暂无历史快照（执行导入、删除或合并操作前会自动创建备份）。",
                           "This project has no History Snapshots. A backup is created automatically before each import, deletion, or merge."));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("历史快照恢复", "Restore History Snapshot"));
    dlg.resize(620, 380);
    auto* layout = new QVBoxLayout(&dlg);
    auto* hint = new QLabel(tpft::i18n::tr("每次导入存档、删除路段/线路或合并标尺前均会自动保存快照（最多保留 20 份）。恢复前也会自动备份当前状态。",
                                           "A History Snapshot is saved automatically before importing a save, deleting a segment or Global Corridor, or merging Rulers. Up to 20 snapshots are retained. The current state is also backed up automatically before restoring a snapshot."), &dlg);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* table = new QTableWidget(static_cast<int>(snapshots.size()), 3, &dlg);
    table->setHorizontalHeaderLabels({tpft::i18n::tr("时间", "Time"),
                                      tpft::i18n::tr("操作说明", "Operation"),
                                      tpft::i18n::tr("大小", "Size")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    for (int i = 0; i < table->rowCount(); ++i) {
        const auto& s = snapshots.at(i);
        table->setItem(i, 0, new QTableWidgetItem(s.timestamp.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))));
        table->setItem(i, 1, new QTableWidgetItem(s.reason));
        table->setItem(i, 2, new QTableWidgetItem(QStringLiteral("%1 B").arg(s.sizeBytes)));
    }
    table->selectRow(0);
    layout->addWidget(table);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Close, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("恢复选中快照", "Restore Selected Snapshot"));
    buttons->button(QDialogButtonBox::Close)->setText(tpft::i18n::tr("关闭", "Close"));
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
        const int row = table->currentRow();
        if (row < 0) return;
        const auto& chosen = snapshots.at(row);
        if (QMessageBox::question(&dlg, tpft::i18n::tr("确认恢复快照", "Confirm Snapshot Restore"),
                tpft::i18n::tr("确定用快照「%1」替换当前项目吗？",
                               "Replace the current project with the snapshot \"%1\"?").arg(chosen.fileName),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
        QString err;
        if (!restoreProjectSnapshot(m_config.projectFilePath, chosen.filePath, &err)) {
            QMessageBox::warning(&dlg, tpft::i18n::tr("恢复失败", "Restore Failed"), err);
            return;
        }
        if (!ProfilerModel::loadFromProjectFile(m_config.projectFilePath, &m_model, &err)) {
            m_mapCanvas->clearMap();
            m_errorLabel->setText(err);
            m_stack->setCurrentIndex(0);
            QMessageBox::critical(&dlg, tpft::i18n::tr("快照已恢复，但项目读取失败",
                                                     "Snapshot Restored, but Project Could Not Be Loaded"), err);
            dlg.reject();
            return;
        }
        m_activeCorridorId.clear();
        refreshAfterImport();
        // Revert synced stamps in .sav.lua for any recording session no longer present in restored .tpft
        if (!m_config.saveFilePath.isEmpty() && QFileInfo::exists(m_config.saveFilePath)) {
            const SaveMapData curSave = loadSaveMapData(m_config.saveFilePath);
            if (curSave.ok) {
                QSet<int> sessionsWithImportedTrack;
                QSet<int> allSessionIndices;
                for (const RecordedTrack& t : curSave.tracks) {
                    if (t.sessionIndex <= 0) continue;
                    allSessionIndices.insert(t.sessionIndex);
                    const QString key = makeTrackKey(t);
                    if (!key.isEmpty() && m_model.importedTrackKeys.contains(key)) {
                        sessionsWithImportedTrack.insert(t.sessionIndex);
                    }
                }
                const QSet<int> toUnstamp = allSessionIndices - sessionsWithImportedTrack;
                if (!toUnstamp.isEmpty()) {
                    unstampSaveSessionsSynced(m_config.saveFilePath, toUnstamp);
                }
            }
        }
        emit doorAnimLibraryUpdated();
        emit saveCacheStatusChanged();
        dlg.accept();
    });
    layout->addWidget(buttons);
    if (dlg.exec() == QDialog::Accepted)
        QMessageBox::information(this, tpft::i18n::tr("恢复成功", "Restore Successful"),
                                 tpft::i18n::tr("已恢复选中的历史快照。", "The selected History Snapshot has been restored."));
}

void ProfilerTab::onManageWaypointsClicked() {
    QVector<StationNode> waypoints;
    for (auto it = m_model.nodes.constBegin(); it != m_model.nodes.constEnd(); ++it) {
        if (it->isWaypoint) waypoints.push_back(it.value());
    }
    if (waypoints.isEmpty()) {
        QMessageBox::information(
            this, tpft::i18n::tr("管理路径点", "Manage Waypoints"),
            tpft::i18n::tr("当前项目中尚无识别到的 # 路径点（线路所）。请先在游戏内「更新站线」并点击「导入/核验存档」。",
                           "No # Waypoints (junctions) have been detected in this project. First use \"Update Stations and Lines\" in the game, then click \"Import / Review Save\"."));
        return;
    }

    std::sort(waypoints.begin(), waypoints.end(), [](const StationNode& a, const StationNode& b) {
        return a.name < b.name;
    });

    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("路径点（线路所）手动合并与拆分", "Manually Merge and Split Waypoints (Junctions)"));
    dlg.resize(560, 420);

    auto* layout = new QVBoxLayout(&dlg);
    auto* desc = new QLabel(
        tpft::i18n::tr("≤15m 的同名路径点会在导入时自动合并；对于立体疏解、上下行间距 >15m 的分离线路所（如安亭北上行/下行），\n"
                       "可勾选多个路径点手动合并为 1 个逻辑线路所：运行图与全局线路中显示为 1 个节点，底层保留各自真实 3D 坐标，上下行仍按各自真实里程与运行时间计算。",
                       "Waypoints with the same name within 15 m of each other are merged automatically during import. For grade-separated junctions or junctions with up and down tracks more than 15 m apart (e.g. Anting North Up/Down),\n"
                       "select multiple Waypoints to merge them manually into one logical junction. It appears as a single node in the timetable diagram and Global Corridors. Each Waypoint retains its actual 3D coordinates, and distances and running times are still calculated separately for each direction."),
        &dlg);
    desc->setWordWrap(true);
    desc->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));
    layout->addWidget(desc);

    auto* list = new QListWidget(&dlg);
    for (const auto& wp : waypoints) {
        QString label = QStringLiteral("%1   (%.0f, %.0f, z=%.1f)").arg(wp.name);
        label = QStringLiteral("%1   (%2, %3, z=%4)")
                    .arg(wp.name)
                    .arg(wp.x, 0, 'f', 0)
                    .arg(wp.y, 0, 'f', 0)
                    .arg(wp.z, 0, 'f', 1);
        if (wp.isMergedWaypoint()) {
            QStringList srcNames;
            for (const auto& anc : wp.mergedAnchors) {
                srcNames.push_back(anc.sourceName.isEmpty() ? anc.sourceId : anc.sourceName);
            }
            label += tpft::i18n::tr("  [已合并 %1 个锚点: %2]", "  [Merged %1 anchors: %2]")
                         .arg(wp.mergedAnchors.size())
                         .arg(srcNames.join(QStringLiteral(" + ")));
        }
        auto* item = new QListWidgetItem(label, list);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
        item->setData(Qt::UserRole, wp.id);
    }
    layout->addWidget(list, 1);

    auto* nameRow = new QHBoxLayout();
    nameRow->addWidget(new QLabel(tpft::i18n::tr("合并后名称：", "Merged name:"), &dlg));
    auto* nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(tpft::i18n::tr("例如：安亭北线路所（勾选 ≥2 个路径点后自动建议）",
                                                "e.g. Anting North Junction (suggested when you select 2 or more Waypoints)"));
    nameRow->addWidget(nameEdit, 1);
    layout->addLayout(nameRow);

    auto* btnRow = new QHBoxLayout();
    auto* mergeBtn = new QPushButton(tpft::i18n::tr("合并所选路径点", "Merge Selected Waypoints"), &dlg);
    auto* splitBtn = new QPushButton(tpft::i18n::tr("拆分选中已合并路径点", "Split Selected Merged Waypoint"), &dlg);
    auto* closeBtn = new QPushButton(tpft::i18n::tr("关闭", "Close"), &dlg);
    mergeBtn->setEnabled(false);
    splitBtn->setEnabled(false);
    btnRow->addWidget(mergeBtn);
    btnRow->addWidget(splitBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    layout->addLayout(btnRow);

    auto suggestMergedName = [](const QStringList& names) -> QString {
        if (names.isEmpty()) return QString();
        QStringList cleaned;
        for (QString s : names) {
            s.replace(QStringLiteral("上行"), QString());
            s.replace(QStringLiteral("下行"), QString());
            s = s.trimmed();
            if (!s.isEmpty()) cleaned.push_back(s);
        }
        if (!cleaned.isEmpty()) {
            bool allSame = true;
            for (int i = 1; i < cleaned.size(); ++i) {
                if (cleaned[i] != cleaned[0]) { allSame = false; break; }
            }
            if (allSame) return cleaned[0];
        }
        return names.front();
    };

    auto updateButtons = [&]() {
        QStringList checkedIds;
        QStringList checkedNames;
        bool singleMergedChecked = false;
        for (int i = 0; i < list->count(); ++i) {
            auto* it = list->item(i);
            if (it->checkState() != Qt::Checked) continue;
            const QString id = it->data(Qt::UserRole).toString();
            checkedIds.push_back(id);
            if (m_model.nodes.contains(id)) {
                checkedNames.push_back(m_model.nodes.value(id).name);
            }
        }
        if (checkedIds.size() == 1 && m_model.nodes.contains(checkedIds.front()) &&
            m_model.nodes.value(checkedIds.front()).isMergedWaypoint()) {
            singleMergedChecked = true;
        }
        mergeBtn->setEnabled(checkedIds.size() >= 2);
        splitBtn->setEnabled(singleMergedChecked);
        if (checkedIds.size() >= 2 && nameEdit->text().trimmed().isEmpty()) {
            nameEdit->setText(suggestMergedName(checkedNames));
        }
    };
    connect(list, &QListWidget::itemChanged, &dlg, [&](QListWidgetItem*) { updateButtons(); });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::reject);

    connect(mergeBtn, &QPushButton::clicked, &dlg, [&]() {
        QStringList checkedIds;
        for (int i = 0; i < list->count(); ++i) {
            auto* it = list->item(i);
            if (it->checkState() == Qt::Checked) {
                checkedIds.push_back(it->data(Qt::UserRole).toString());
            }
        }
        if (checkedIds.size() < 2) return;
        const QString mergedName = nameEdit->text().trimmed();
        if (mergedName.isEmpty()) {
            QMessageBox::warning(&dlg, tpft::i18n::tr("名称为空", "Missing Name"),
                                 tpft::i18n::tr("请输入合并后的路径点名称。", "Enter a name for the merged Waypoint."));
            return;
        }

        if (!snapshotBeforeChange(
                tpft::i18n::tr("合并路径点前_%1", "Before Merging Waypoints (%1)").arg(mergedName))) return;

        // Collect all physical 3D anchors from the selected waypoints
        QVector<WaypointAnchor> anchors;
        QSet<QString> seenAnchorIds;
        for (const QString& id : checkedIds) {
            if (!m_model.nodes.contains(id)) continue;
            const StationNode& n = m_model.nodes.value(id);
            if (n.isMergedWaypoint()) {
                for (const auto& anc : n.mergedAnchors) {
                    if (!seenAnchorIds.contains(anc.sourceId)) {
                        seenAnchorIds.insert(anc.sourceId);
                        anchors.push_back(anc);
                    }
                }
            } else if (!seenAnchorIds.contains(n.id)) {
                seenAnchorIds.insert(n.id);
                anchors.push_back({n.id, n.name, n.x, n.y, n.z});
            }
        }
        if (anchors.size() < 2) return;

        std::sort(anchors.begin(), anchors.end(), [](const WaypointAnchor& a, const WaypointAnchor& b) {
            return a.sourceId < b.sourceId;
        });

        const QString canonicalId = anchors.front().sourceId;
        double sx = 0.0, sy = 0.0, sz = 0.0;
        for (const auto& anc : anchors) {
            sx += anc.x;
            sy += anc.y;
            sz += anc.z;
        }
        const double inv = 1.0 / static_cast<double>(anchors.size());

        StationNode merged;
        merged.id = canonicalId;
        merged.name = mergedName;
        merged.x = sx * inv;
        merged.y = sy * inv;
        merged.z = sz * inv;
        merged.isWaypoint = true;
        merged.mergedAnchors = anchors;

        QSet<QString> mergedIdSet(checkedIds.begin(), checkedIds.end());
        for (const QString& oldId : checkedIds) {
            m_model.nodes.remove(oldId);
        }
        m_model.nodes.insert(canonicalId, merged);

        // Remove stale segments touching any merged waypoint IDs so re-importing rebuilds clean directional data
        QStringList removedSegIds;
        for (auto sit = m_model.segments.constBegin(); sit != m_model.segments.constEnd(); ++sit) {
            if (mergedIdSet.contains(sit->fromNodeId) || mergedIdSet.contains(sit->toNodeId)) {
                removedSegIds.push_back(sit.key());
            }
        }
        for (const QString& sid : removedSegIds) {
            m_model.segments.remove(sid);
            for (auto& ruler : m_model.rulers) {
                ruler.segments.remove(sid);
            }
        }
        m_model.pruneEmptyRulers();

        // Update corridor references to canonicalId and collapse adjacent duplicates
        for (auto& cor : m_model.corridors) {
            QStringList updated;
            for (const QString& nid : cor.nodeIds) {
                const QString mapped = mergedIdSet.contains(nid) ? canonicalId : nid;
                if (updated.isEmpty() || updated.back() != mapped) {
                    updated.push_back(mapped);
                }
            }
            cor.nodeIds = updated;
        }

        // Clear importedTrackKeys if stale segments were removed so user can immediately re-import
        if (!removedSegIds.isEmpty()) {
            m_model.importedTrackKeys.clear();
        }

        persistModel();
        refreshAfterImport();
        QMessageBox::information(
            &dlg, tpft::i18n::tr("合并完成", "Merge Complete"),
            removedSegIds.isEmpty()
                ? tpft::i18n::tr("已合并为逻辑路径点「%1」（保留 %2 个独立物理 3D 锚点）。",
                                 "Merged into logical waypoint \"%1\", retaining %2 independent physical 3D anchors.")
                      .arg(mergedName).arg(anchors.size())
                : tpft::i18n::tr("已合并为逻辑路径点「%1」（保留 %2 个独立物理 3D 锚点），并清理了 %3 条旧关联路段。\n\n"
                                 "请点击「导入/核验存档」按新的双锚点重新导入轨迹。",
                                 "Merged into logical waypoint \"%1\", retaining %2 independent physical 3D anchors "
                                 "and removing %3 previously linked segments.\n\n"
                                 "Click \"Import/Verify Savegame\" to re-import the tracks using the new dual anchors.")
                      .arg(mergedName).arg(anchors.size()).arg(removedSegIds.size()));
        dlg.accept();
    });

    connect(splitBtn, &QPushButton::clicked, &dlg, [&]() {
        QString targetId;
        for (int i = 0; i < list->count(); ++i) {
            if (list->item(i)->checkState() == Qt::Checked) {
                targetId = list->item(i)->data(Qt::UserRole).toString();
                break;
            }
        }
        if (targetId.isEmpty() || !m_model.nodes.contains(targetId)) return;
        const StationNode target = m_model.nodes.value(targetId);
        if (!target.isMergedWaypoint()) return;

        if (!snapshotBeforeChange(
                tpft::i18n::tr("拆分路径点前_%1", "Before Splitting Waypoint (%1)").arg(target.name))) return;

        m_model.nodes.remove(targetId);
        for (const auto& anc : target.mergedAnchors) {
            StationNode restored;
            restored.id = anc.sourceId;
            restored.name = anc.sourceName.isEmpty() ? anc.sourceId : anc.sourceName;
            restored.x = anc.x;
            restored.y = anc.y;
            restored.z = anc.z;
            restored.isWaypoint = true;
            m_model.nodes.insert(restored.id, restored);
        }

        QStringList removedSegIds;
        for (auto sit = m_model.segments.constBegin(); sit != m_model.segments.constEnd(); ++sit) {
            if (sit->fromNodeId == targetId || sit->toNodeId == targetId) {
                removedSegIds.push_back(sit.key());
            }
        }
        for (const QString& sid : removedSegIds) {
            m_model.segments.remove(sid);
            for (auto& ruler : m_model.rulers) {
                ruler.segments.remove(sid);
            }
        }
        m_model.pruneEmptyRulers();
        if (!removedSegIds.isEmpty()) {
            m_model.importedTrackKeys.clear();
        }

        persistModel();
        refreshAfterImport();
        QMessageBox::information(
            &dlg, tpft::i18n::tr("拆分完成", "Split Complete"),
            tpft::i18n::tr("已将「%1」拆分为 %2 个独立路径点。",
                           "Split \"%1\" into %2 independent waypoints.")
                .arg(target.name).arg(target.mergedAnchors.size()));
        dlg.accept();
    });

    dlg.exec();
}

void ProfilerTab::onThresholdSettingsClicked() {
    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("线路重合偏离核验阈值", "Route Overlap and Divergence Thresholds"));
    dlg.setMinimumWidth(420);

    auto* layout = new QVBoxLayout(&dlg);
    auto* desc = new QLabel(
        tpft::i18n::tr("当新导入的车次与已有线路大幅重合（≥15%）但局部走线不一致时，按以下三级规则处理：\n"
                       "1. 偏离 ≤ 咽喉忽略上限：视为正常站场咽喉，自动合并\n"
                       "2. 咽喉忽略上限 < 偏离 ≤ 警告上限：弹窗提醒玩家确认\n"
                       "3. 偏离 > 警告上限：直接报错并拒绝合并",
                       "When an imported train route overlaps an existing route by at least 15% but diverges "
                       "locally, the following rules apply:\n"
                       "1. Divergence ≤ station throat tolerance: treat as normal station throat variation "
                       "and merge automatically.\n"
                       "2. Station throat tolerance < divergence ≤ warning limit: ask for confirmation.\n"
                       "3. Divergence > warning limit: report an error and reject the merge."),
        &dlg);
    desc->setWordWrap(true);
    desc->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));
    layout->addWidget(desc);

    auto* form = new QFormLayout();
    auto* throatSpin = new QDoubleSpinBox(&dlg);
    throatSpin->setRange(50.0, 1000.0);
    throatSpin->setSingleStep(25.0);
    throatSpin->setDecimals(0);
    throatSpin->setSuffix(QStringLiteral(" m"));
    throatSpin->setValue(m_model.throatIgnoreM);

    auto* warnSpin = new QDoubleSpinBox(&dlg);
    warnSpin->setRange(150.0, 2000.0);
    warnSpin->setSingleStep(50.0);
    warnSpin->setDecimals(0);
    warnSpin->setSuffix(QStringLiteral(" m"));
    warnSpin->setValue(m_model.divergenceWarnMaxM);

    form->addRow(tpft::i18n::tr("咽喉忽略上限：", "Station throat tolerance:"), throatSpin);
    form->addRow(tpft::i18n::tr("偏离警告上限（超过则报错）：",
                               "Divergence warning limit (error if exceeded):"), warnSpin);
    layout->addLayout(form);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("保存", "Save"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tpft::i18n::tr("取消", "Cancel"));
    connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(buttons);

    if (dlg.exec() == QDialog::Accepted) {
        const double throat = throatSpin->value();
        const double warnMax = std::max(throat + 50.0, warnSpin->value());
        m_model.throatIgnoreM = throat;
        m_model.divergenceWarnMaxM = warnMax;
        persistModel();
    }
}

bool ProfilerTab::persistModel() {
    if (m_config.projectFilePath.isEmpty()) {
        return false;
    }
    return ProfilerModel::saveToProjectFile(m_config.projectFilePath, m_model);
}

void ProfilerTab::setDeleteMode(MapDeleteMode mode) {
    if (mode != MapDeleteMode::None) {
        if (m_isExportMode) setExportMode(false);
        if (m_isBuildingCorridor) onCancelNewCorridor();
    }

    if (mode == MapDeleteMode::DeleteRulerData && m_model.activeRulerId.isEmpty()) {
        QMessageBox::information(this, tpft::i18n::tr("无可用标尺", "No Ruler Available"),
                                 tpft::i18n::tr("当前没有可删除数据的标尺。",
                                                "There is no ruler with data available to delete."));
        mode = MapDeleteMode::None;
    }

    m_deleteMode = mode;

    m_delSegModeBtn->blockSignals(true);
    m_delRulerModeBtn->blockSignals(true);
    m_delSegModeBtn->setChecked(mode == MapDeleteMode::DeleteSegment);
    m_delRulerModeBtn->setChecked(mode == MapDeleteMode::DeleteRulerData);
    m_delSegModeBtn->blockSignals(false);
    m_delRulerModeBtn->blockSignals(false);

    const bool active = (mode != MapDeleteMode::None);

    if (m_mapCanvas) m_mapCanvas->setDeleteMode(active);

    m_rulerGroup->setEnabled(!active);
    m_corridorGroup->setEnabled(!active);
    m_normalToolsWidget->setEnabled(!active);
    m_exportModeBtn->setEnabled(!active);

    if (mode == MapDeleteMode::DeleteSegment) {
        m_deleteBannerLabel->setText(tpft::i18n::tr(
            "【删除路段模式】请在地图上单击要删除的错误路段（将同时删除经过该路段的全部标尺数据）。\n"
            "请谨慎仅删除错误部分，并在游戏内 Mod 中点击「清空缓存」后再重新录制！",
            "[Delete Segment] Click the incorrect segment on the map to delete it. "
            "All ruler data for this segment will also be deleted.\n"
            "Delete only incorrect segments, then click \"Clear Cache\" in the in-game mod before recording again!"));
        m_deleteBanner->setVisible(true);
    } else if (mode == MapDeleteMode::DeleteRulerData) {
        const RulerProfile* r = m_model.findRuler(m_model.activeRulerId);
        const QString rName = r ? r->name : m_model.activeRulerId;
        m_deleteBannerLabel->setText(tpft::i18n::tr(
            "【删除标尺数据模式】请在地图上单击要清理的路段（仅清除当前标尺「%1」在该路段的数据，保留拓扑与其他标尺）。\n"
            "请谨慎仅删除错误部分，并在游戏内 Mod 中点击「清空缓存」后再重新录制！",
            "[Delete Ruler Data] Click a segment on the map to clear only the data for the current ruler "
            "\"%1\" on that segment. The network topology and other rulers will be preserved.\n"
            "Delete only incorrect data, then click \"Clear Cache\" in the in-game mod before recording again!").arg(rName));
        m_deleteBanner->setVisible(true);
        if (!m_statusModeCheck->isChecked()) {
            m_statusModeCheck->setChecked(true);
        }
    } else {
        m_deleteBanner->setVisible(false);
    }
}

void ProfilerTab::onToggleDeleteSegmentMode(bool checked) {
    setDeleteMode(checked ? MapDeleteMode::DeleteSegment : MapDeleteMode::None);
}

void ProfilerTab::onToggleDeleteRulerDataMode(bool checked) {
    setDeleteMode(checked ? MapDeleteMode::DeleteRulerData : MapDeleteMode::None);
}

void ProfilerTab::exitDeleteMode() {
    setDeleteMode(MapDeleteMode::None);
}

void ProfilerTab::setExportMode(bool enabled) {
    if (enabled) {
        if (m_model.activeRulerId.isEmpty() || !m_model.findRuler(m_model.activeRulerId)) {
            QMessageBox::warning(this, tpft::i18n::tr("无可用标尺", "No Ruler Available"),
                                 tpft::i18n::tr("请先导入至少一套标尺数据后再使用导出功能。",
                                                "Import at least one set of ruler data before exporting a train timetable."));
            m_exportModeBtn->blockSignals(true);
            m_exportModeBtn->setChecked(false);
            m_exportModeBtn->blockSignals(false);
            return;
        }
        if (m_deleteMode != MapDeleteMode::None) setDeleteMode(MapDeleteMode::None);
        if (m_isBuildingCorridor) onCancelNewCorridor();
    }

    m_isExportMode = enabled;
    m_rulerGroup->setVisible(!enabled);
    m_exportModeBtn->blockSignals(true);
    m_exportModeBtn->setChecked(enabled);
    m_exportModeBtn->blockSignals(false);

    // Disable ruler controls and unrelated toolbar controls during export.
    m_rulerGroup->setEnabled(!enabled);
    m_normalToolsWidget->setEnabled(!enabled);
    m_deleteBtnsWidget->setEnabled(!enabled);

    m_newCorridorBtn->setEnabled(!enabled);
    m_delCorridorBtn->setEnabled(!enabled && !m_activeCorridorId.isEmpty());

    m_exportState = ExportRouteState();
    m_exportHistory.clear();
    m_exportBanner->setVisible(enabled);
    if (m_exportHistoryGroup) {
        m_exportHistoryGroup->setVisible(enabled);
    }

    if (enabled) {
        if (m_activeCorridorId.isEmpty() && !m_model.corridors.isEmpty()) {
            m_activeCorridorId = m_model.corridors.first().id;
            refreshCorridorTabs();
        }
        m_mapCanvas->clearTransientSelection();
        updateExportRouteVisuals();
    } else {
        m_mapCanvas->setHighlightedPassStations({});
        m_mapCanvas->clearTransientSelection();
        applyActiveCorridorHighlight();
    }
}

void ProfilerTab::onToggleExportMode(bool checked) {
    setExportMode(checked);
}

void ProfilerTab::exitExportMode() {
    setExportMode(false);
}

void ProfilerTab::onUndoExportStep() {
    if (!m_isExportMode || m_exportHistory.isEmpty()) return;
    m_exportState = m_exportHistory.takeLast();
    updateExportRouteVisuals();
}

ExportRoutePlan ProfilerTab::buildCombinedExportPlan() const {
    ExportRoutePlan plan;
    plan.rulerId = m_model.activeRulerId;

    auto appendLeg = [&](const QStringList& nodes, const QSet<QString>& stops, const QStringList& segs) {
        if (nodes.size() < 2 || segs.size() != nodes.size() - 1) return;
        for (int i = 0; i < nodes.size(); ++i) {
            const QString& nid = nodes[i];
            const bool legStop = (i == 0 || i == nodes.size() - 1) || stops.contains(nid);
            if (i == 0 && !plan.fullNodeIds.isEmpty() && plan.fullNodeIds.back() == nid) {
                // Stitch at turnaround/continuation station: force turnaround station to be a STOP
                plan.stopFlags.back() = true;
                plan.stopNodeIds.insert(nid);
                continue;
            }
            plan.fullNodeIds.push_back(nid);
            plan.stopFlags.push_back(legStop);
            if (legStop) plan.stopNodeIds.insert(nid);
        }
        for (const QString& sid : segs) {
            plan.segmentIds.push_back(sid);
        }
    };

    for (const ExportRouteLeg& leg : m_exportState.committedLegs) {
        appendLeg(leg.fullNodeIds, leg.stopNodeIds, leg.segmentIds);
    }
    if (m_exportState.fullNodeIds.size() >= 2 &&
        m_exportState.segmentIds.size() == m_exportState.fullNodeIds.size() - 1) {
        appendLeg(m_exportState.fullNodeIds, m_exportState.stopNodeIds, m_exportState.segmentIds);
    }
    return plan;
}

void ProfilerTab::onCommitNextExportLeg() {
    if (!m_isExportMode) return;
    if (m_exportState.fullNodeIds.size() < 2 ||
        m_exportState.segmentIds.size() != m_exportState.fullNodeIds.size() - 1) {
        return;
    }
    const QString endNode = m_exportState.fullNodeIds.back();
    if (m_model.nodes.value(endNode).isWaypoint) {
        QMessageBox::information(this, tpft::i18n::tr("无法在此进入下一段", "Cannot Start Next Leg Here"),
                                 tpft::i18n::tr("路径点（线路所）「%1」不能作为折返/分段终点，请先继续延伸到一个实体车站。",
                                                "Waypoint \"%1\" cannot be used as a turnaround point or the end of a leg. "
                                                "Extend the route to a station first.")
                                     .arg(m_model.nodes.value(endNode).name));
        return;
    }

    m_exportHistory.push_back(m_exportState);
    ExportRouteLeg finished;
    finished.fullNodeIds = m_exportState.fullNodeIds;
    finished.stopNodeIds = m_exportState.stopNodeIds;
    finished.stopNodeIds.insert(finished.fullNodeIds.first());
    finished.stopNodeIds.insert(finished.fullNodeIds.back());
    finished.segmentIds = m_exportState.segmentIds;
    m_exportState.committedLegs.push_back(std::move(finished));

    // Start fresh active leg from endNode (map clears previous leg highlight cleanly)
    m_exportState.fullNodeIds = {endNode};
    m_exportState.stopNodeIds = {endNode};
    m_exportState.segmentIds.clear();
    m_exportState.lastCorridorId.clear();
    updateExportRouteVisuals();
}

void ProfilerTab::onMirrorCloseExportRoute() {
    if (!m_isExportMode) return;
    const ExportRoutePlan currentCombined = buildCombinedExportPlan();
    if (currentCombined.fullNodeIds.size() < 2 ||
        currentCombined.segmentIds.size() != currentCombined.fullNodeIds.size() - 1) {
        return;
    }
    if (currentCombined.fullNodeIds.first() == currentCombined.fullNodeIds.last()) {
        return;  // Already closed
    }
    const QString endNode = currentCombined.fullNodeIds.back();
    if (m_model.nodes.value(endNode).isWaypoint) {
        QMessageBox::information(this, tpft::i18n::tr("无法在此折返闭合", "Cannot Mirror Return & Close Here"),
                                 tpft::i18n::tr("当前末站「%1」是路径点（线路所），不能作为折返站，请先延伸至实体车站。",
                                                "The current endpoint \"%1\" is a waypoint and cannot be used as a "
                                                "turnaround station. Extend the route to a station first.")
                                     .arg(m_model.nodes.value(endNode).name));
        return;
    }

    m_exportHistory.push_back(m_exportState);

    // Commit current active leg first if it has >= 2 nodes
    if (m_exportState.fullNodeIds.size() >= 2 &&
        m_exportState.segmentIds.size() == m_exportState.fullNodeIds.size() - 1) {
        ExportRouteLeg finished;
        finished.fullNodeIds = m_exportState.fullNodeIds;
        finished.stopNodeIds = m_exportState.stopNodeIds;
        finished.stopNodeIds.insert(finished.fullNodeIds.first());
        finished.stopNodeIds.insert(finished.fullNodeIds.back());
        finished.segmentIds = m_exportState.segmentIds;
        m_exportState.committedLegs.push_back(std::move(finished));
    }

    // Build reverse return leg(s) mirroring each committed leg in reverse order so per-stop flags stay exact
    const int nCommitted = m_exportState.committedLegs.size();
    for (int li = nCommitted - 1; li >= 0; --li) {
        const ExportRouteLeg& src = m_exportState.committedLegs[li];
        ExportRouteLeg rev;
        for (int i = src.fullNodeIds.size() - 1; i >= 0; --i) {
            rev.fullNodeIds.push_back(src.fullNodeIds[i]);
        }
        for (int i = src.segmentIds.size() - 1; i >= 0; --i) {
            rev.segmentIds.push_back(src.segmentIds[i]);
        }
        rev.stopNodeIds = src.stopNodeIds;
        rev.stopNodeIds.insert(rev.fullNodeIds.first());
        rev.stopNodeIds.insert(rev.fullNodeIds.back());
        m_exportState.committedLegs.push_back(std::move(rev));
    }

    const QString originNode = currentCombined.fullNodeIds.first();
    m_exportState.fullNodeIds = {originNode};
    m_exportState.stopNodeIds = {originNode};
    m_exportState.segmentIds.clear();
    m_exportState.lastCorridorId.clear();
    updateExportRouteVisuals();
}

void ProfilerTab::refreshExportHistoryPanel() {
    if (!m_exportHistoryTable || !m_exportClosureLabel) return;

    struct HistRow {
        int legNo = 1;
        QString nodeId;
        QString role;
        bool isCurrentLeg = false;
        bool isStop = false;
    };
    QVector<HistRow> rows;
    int legIdx = 0;

    auto appendRowsFromLeg = [&](const QStringList& nodes, const QSet<QString>& stops, bool isCur) {
        if (nodes.isEmpty()) return;
        ++legIdx;
        for (int i = 0; i < nodes.size(); ++i) {
            const QString& nid = nodes[i];
            if (i == 0 && !rows.isEmpty() && rows.back().nodeId == nid) {
                rows.back().role = tpft::i18n::tr("折返/停站", "Turnaround/Stop");
                rows.back().isStop = true;
                continue;
            }
            const bool isStop = (i == 0) || stops.contains(nid) || (!isCur && i == nodes.size() - 1);
            HistRow r;
            r.legNo = legIdx;
            r.nodeId = nid;
            r.isCurrentLeg = isCur;
            r.isStop = isStop;
            if (rows.isEmpty()) {
                r.role = tpft::i18n::tr("始发", "Origin");
                r.isStop = true;
            } else {
                r.role = isStop ? tpft::i18n::tr("停站", "Stop") : tpft::i18n::tr("通过", "[Pass]");
            }
            rows.push_back(r);
        }
    };

    for (const ExportRouteLeg& leg : m_exportState.committedLegs) {
        appendRowsFromLeg(leg.fullNodeIds, leg.stopNodeIds, false);
    }
    if (!m_exportState.fullNodeIds.isEmpty()) {
        // Show active leg if it's the first leg OR has extended beyond the stitched start node
        if (m_exportState.committedLegs.isEmpty() || m_exportState.fullNodeIds.size() >= 2) {
            appendRowsFromLeg(m_exportState.fullNodeIds, m_exportState.stopNodeIds, true);
        }
    }

    if (rows.size() >= 2) {
        rows.back().isStop = true;
        if (rows.back().nodeId == rows.first().nodeId) {
            rows.back().role = tpft::i18n::tr("终到(闭合)", "Destination (Closed)");
        } else {
            rows.back().role = tpft::i18n::tr("当前末站", "Current Endpoint");
        }
    }

    m_exportHistoryTable->setRowCount(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        const HistRow& r = rows[i];
        const QString stName = m_model.nodes.contains(r.nodeId) ? m_model.nodes[r.nodeId].name : r.nodeId;
        auto* idxItem = new QTableWidgetItem(QString::number(i + 1));
        auto* legItem = new QTableWidgetItem(tpft::i18n::tr("第%1段", "Leg %1").arg(r.legNo));
        auto* nameItem = new QTableWidgetItem(stName);
        auto* roleItem = new QTableWidgetItem(r.role);
        idxItem->setTextAlignment(Qt::AlignCenter);
        legItem->setTextAlignment(Qt::AlignCenter);
        roleItem->setTextAlignment(Qt::AlignCenter);

        if (r.isCurrentLeg) {
            const QColor bg = r.isStop ? QColor(QStringLiteral("#EDE9FE")) : QColor(QStringLiteral("#EFF6FF"));
            const QColor fg = r.isStop ? QColor(QStringLiteral("#5B21B6")) : QColor(QStringLiteral("#1D4ED8"));
            for (auto* it : {idxItem, legItem, nameItem, roleItem}) {
                it->setBackground(bg);
                it->setForeground(fg);
            }
        } else if (!r.isStop) {
            for (auto* it : {idxItem, legItem, nameItem, roleItem}) {
                it->setForeground(QColor(QStringLiteral("#64748B")));
            }
        }
        if (r.isStop) {
            QFont f = nameItem->font();
            f.setBold(true);
            nameItem->setFont(f);
        }

        m_exportHistoryTable->setItem(i, 0, idxItem);
        m_exportHistoryTable->setItem(i, 1, legItem);
        m_exportHistoryTable->setItem(i, 2, nameItem);
        m_exportHistoryTable->setItem(i, 3, roleItem);
    }
    if (!rows.isEmpty()) {
        m_exportHistoryTable->scrollToBottom();
    }

    if (rows.isEmpty()) {
        m_exportClosureLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #64748B;"));
        m_exportClosureLabel->setText(tpft::i18n::tr(
            "尚未选站：请在地图或下方线路表点击起点站。",
            "No station selected. Click the origin station on the map or in the corridor table below."));
    } else if (rows.size() == 1) {
        const QString oName = m_model.nodes.value(rows.first().nodeId).name;
        m_exportClosureLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #1E40AF;"));
        m_exportClosureLabel->setText(
            tpft::i18n::tr("起点：%1 · 请继续选择下一站", "Origin: %1 · Select the next station").arg(oName));
    } else {
        const QString oName = m_model.nodes.value(rows.first().nodeId).name;
        const QString eName = m_model.nodes.value(rows.back().nodeId).name;
        const bool isClosed = (rows.first().nodeId == rows.back().nodeId);
        if (isClosed) {
            m_exportClosureLabel->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: bold; color: #15803D;"));
            m_exportClosureLabel->setText(
                tpft::i18n::tr("✅ 已闭合回到「%1」 · 共 %2 段 · %3 站（上下行严格区分）",
                               "✅ Route Closed at \"%1\" · %2 legs · %3 stations "
                               "(outbound and return directions tracked separately)")
                    .arg(oName).arg(legIdx).arg(rows.size()));
        } else {
            m_exportClosureLabel->setStyleSheet(QStringLiteral("font-size: 11px; color: #B45309;"));
            m_exportClosureLabel->setText(
                tpft::i18n::tr("⏳ 未闭合（%1 → %2）· 共 %3 段 · %4 站 · 可点「进入下一段」折返或「原路折返闭合」",
                               "⏳ Route Not Closed (%1 → %2) · %3 legs · %4 stations · "
                               "Click \"Next Leg\" to turn around or \"Mirror Return & Close\".")
                    .arg(oName, eName).arg(legIdx).arg(rows.size()));
        }
    }
}

QString ProfilerTab::findCorridorSegmentBetween(const NamedCorridor& corridor,
                                                const QString& nodeA,
                                                const QString& nodeB) const {
    for (const QString& sid : corridor.segmentIds) {
        const auto it = m_model.segments.constFind(sid);
        if (it == m_model.segments.constEnd()) continue;
        if ((it->fromNodeId == nodeA && it->toNodeId == nodeB) ||
            (it->fromNodeId == nodeB && it->toNodeId == nodeA)) {
            return sid;
        }
    }
    // Fallback: unique physical segment between nodeA and nodeB
    QStringList direct;
    for (auto it = m_model.segments.constBegin(); it != m_model.segments.constEnd(); ++it) {
        if ((it->fromNodeId == nodeA && it->toNodeId == nodeB) ||
            (it->fromNodeId == nodeB && it->toNodeId == nodeA)) {
            direct.push_back(it.key());
        }
    }
    return (direct.size() == 1) ? direct.first() : QString();
}

void ProfilerTab::handleExportStationPickOnMap(const QString& stationId) {
    // Always clear transient click-selection so rejected clicks never leave a stray highlight on the map
    m_mapCanvas->clearTransientSelection();

    const bool isWaypoint = m_model.nodes.value(stationId).isWaypoint;
    if (m_exportState.fullNodeIds.isEmpty()) {
        if (isWaypoint) {
            QMessageBox::information(this, tpft::i18n::tr("起点限制", "Invalid Origin"),
                                     tpft::i18n::tr("路径点仅允许通过，不能作为始发站。",
                                                    "Waypoints are pass-through only and cannot be used as origin stations."));
            return;
        }
        m_exportHistory.push_back(m_exportState);
        m_exportState.fullNodeIds.push_back(stationId);
        m_exportState.stopNodeIds.insert(stationId);
        m_exportState.lastCorridorId.clear();
        updateExportRouteVisuals();
        return;
    }

    const QString lastNode = m_exportState.fullNodeIds.back();
    const int existingIdx = m_exportState.fullNodeIds.indexOf(stationId);
    if (existingIdx > 0) {
        if (isWaypoint) {
            QMessageBox::information(this, tpft::i18n::tr("停站限制", "Invalid Stop"),
                                     tpft::i18n::tr("路径点仅允许通过，不能设为停站。",
                                                    "Waypoints are pass-through only and cannot be set as stops."));
            return;
        }
        // Clicking an already-selected non-origin station toggles STOP <-> PASS-THROUGH.
        m_exportHistory.push_back(m_exportState);
        if (m_exportState.stopNodeIds.contains(stationId)) {
            m_exportState.stopNodeIds.remove(stationId);
        } else {
            m_exportState.stopNodeIds.insert(stationId);
        }
        updateExportRouteVisuals();
        return;
    }
    if (existingIdx == 0) {
        QMessageBox::warning(this, tpft::i18n::tr("顺序限制", "Route Order Restriction"),
                             tpft::i18n::tr("起点站固定为始发站，且不允许中途回头重复经过起点站！",
                                            "The origin station is fixed. You cannot double back through it during this leg."));
        updateExportRouteVisuals();
        return;
    }

    QStringList matches;
    for (auto it = m_model.segments.constBegin(); it != m_model.segments.constEnd(); ++it) {
        if ((it->fromNodeId == lastNode && it->toNodeId == stationId) ||
            (it->fromNodeId == stationId && it->toNodeId == lastNode)) {
            matches.push_back(it.key());
        }
    }

    if (matches.size() == 1) {
        m_exportHistory.push_back(m_exportState);
        m_exportState.segmentIds.push_back(matches.first());
        m_exportState.fullNodeIds.push_back(stationId);
        if (!isWaypoint) {
            m_exportState.stopNodeIds.insert(stationId);
        }
        m_exportState.lastCorridorId.clear();
        updateExportRouteVisuals();
    } else if (matches.size() > 1) {
        QMessageBox::information(
            this,
            tpft::i18n::tr("存在平行路段", "Parallel Segments"),
            tpft::i18n::tr("两站之间有 %1 条平行路段，请直接在地图上点击你要走的那一条路段！",
                           "There are %1 parallel segments between these stations. "
                           "Click the segment you want to use directly on the map.").arg(matches.size()));
        updateExportRouteVisuals();
    } else {
        QMessageBox::warning(
            this,
            tpft::i18n::tr("不相邻车站", "Non-Adjacent Station"),
            tpft::i18n::tr("该车站与当前末端站不直接相连！\n"
                           "若要跨越中间站，请在地图上依次点击相连的路段，或在右侧全局线路表中直接点击目标车站。",
                           "This station is not directly connected to the current endpoint.\n"
                           "To pass through intermediate stations, click the connecting segments in order on the map "
                           "or click the destination station in the Global Corridor table on the right."));
        updateExportRouteVisuals();
    }
}

void ProfilerTab::handleExportSegmentPickOnMap(const QString& segmentId) {
    // Always clear transient click-selection so rejected clicks never leave a stray highlight on the map
    m_mapCanvas->clearTransientSelection();

    const auto it = m_model.segments.constFind(segmentId);
    if (it == m_model.segments.constEnd()) return;
    const PhysicalSegment& seg = it.value();

    if (m_exportState.fullNodeIds.isEmpty()) {
        QMessageBox::information(this, tpft::i18n::tr("请先选起点站", "Select an Origin Station First"),
                                 tpft::i18n::tr("请先在地图或右侧线路中点击车次的起点站，再依次选择后续路段或车站。",
                                                "Click the train's origin station on the map or in the corridor on the right, "
                                                "then select the following segments or stations in order."));
        updateExportRouteVisuals();
        return;
    }

    if (m_exportState.segmentIds.contains(segmentId)) {
        QMessageBox::warning(this, tpft::i18n::tr("顺序限制", "Route Order Restriction"),
                             tpft::i18n::tr("该路段已在当前交路中，不允许回头重复选择！",
                                            "This segment is already part of the current leg. "
                                            "You cannot double back and select it again."));
        updateExportRouteVisuals();
        return;
    }

    const QString lastNode = m_exportState.fullNodeIds.back();
    QString nextNode;
    if (seg.fromNodeId == lastNode) nextNode = seg.toNodeId;
    else if (seg.toNodeId == lastNode) nextNode = seg.fromNodeId;
    else {
        QMessageBox::warning(this, tpft::i18n::tr("路段未衔接", "Disconnected Segment"),
                             tpft::i18n::tr("请点击与当前末端站相连的下一条路段！",
                                            "Click the next segment connected to the current endpoint."));
        updateExportRouteVisuals();
        return;
    }

    if (m_exportState.fullNodeIds.contains(nextNode)) {
        QMessageBox::warning(this, tpft::i18n::tr("顺序限制", "Route Order Restriction"),
                             tpft::i18n::tr("仅支持顺向选择，不允许回头绕回已选车站！",
                                            "Select stations in order. You cannot double back to a station already selected."));
        updateExportRouteVisuals();
        return;
    }

    m_exportHistory.push_back(m_exportState);
    m_exportState.segmentIds.push_back(segmentId);
    m_exportState.fullNodeIds.push_back(nextNode);
    m_exportState.lastCorridorId.clear();
    updateExportRouteVisuals();
}

void ProfilerTab::onCorridorStationCellClicked(int row, int) {
    if (!m_isExportMode || m_activeCorridorId.isEmpty()) return;
    m_mapCanvas->clearTransientSelection();

    const NamedCorridor* curCorr = nullptr;
    for (const auto& c : m_model.corridors) {
        if (c.id == m_activeCorridorId) {
            curCorr = &c;
            break;
        }
    }
    if (!curCorr || row < 0 || row >= curCorr->nodeIds.size()) return;

    const QString pickedNodeId = curCorr->nodeIds[row];
    const bool isWaypoint = m_model.nodes.value(pickedNodeId).isWaypoint;
    const auto nodeName = [&](const QString& id) {
        return m_model.nodes.contains(id) ? m_model.nodes[id].name : id;
    };

    // Case 1: Empty draft -> pick Origin station
    if (m_exportState.fullNodeIds.isEmpty()) {
        if (isWaypoint) {
            QMessageBox::information(this, tpft::i18n::tr("起点限制", "Invalid Origin"),
                                     tpft::i18n::tr("路径点仅允许通过，不能作为始发站。",
                                                    "Waypoints are pass-through only and cannot be used as origin stations."));
            return;
        }
        m_exportHistory.push_back(m_exportState);
        m_exportState.fullNodeIds.push_back(pickedNodeId);
        m_exportState.stopNodeIds.insert(pickedNodeId);
        m_exportState.lastCorridorId = curCorr->id;
        updateExportRouteVisuals();
        return;
    }

    const QString lastNodeId = m_exportState.fullNodeIds.back();

    // Toggle STOP <-> PASS-THROUGH only for regular non-origin stations.
    const int existingRouteIdx = m_exportState.fullNodeIds.indexOf(pickedNodeId);
    if (existingRouteIdx > 0) {
        if (isWaypoint) {
            QMessageBox::information(this, tpft::i18n::tr("停站限制", "Invalid Stop"),
                                     tpft::i18n::tr("路径点仅允许通过，不能设为停站。",
                                                    "Waypoints are pass-through only and cannot be set as stops."));
            return;
        }
        m_exportHistory.push_back(m_exportState);
        if (m_exportState.stopNodeIds.contains(pickedNodeId)) {
            m_exportState.stopNodeIds.remove(pickedNodeId);
        } else {
            m_exportState.stopNodeIds.insert(pickedNodeId);
        }
        m_exportState.lastCorridorId = curCorr->id;
        updateExportRouteVisuals();
        return;
    }

    // Case 2: Check whether the current end station exists on the viewed corridor!
    // If it DOES (whether same corridor OR cross-corridor transfer!), seamlessly continue directly from it!
    const int prevIdx = curCorr->nodeIds.indexOf(lastNodeId);
    if (prevIdx < 0) {
        QMessageBox::warning(
            this,
            tpft::i18n::tr("无法跨线衔接", "Cannot Connect to Corridor"),
            tpft::i18n::tr("当前末端站「%1」不在「%2」上，无法直接跨到该线路继续选站！\n"
                           "请先选择包含「%1」的线路，或在地图上直接连接。",
                           "The current endpoint \"%1\" is not on \"%2\". "
                           "You cannot continue directly on this corridor.\n"
                           "Select a corridor containing \"%1\" or connect the route directly on the map.")
                .arg(nodeName(lastNodeId), curCorr->name));
        updateExportRouteVisuals();
        return;
    }

    if (row == prevIdx) {
        return;
    }

    // Walk strictly forward along curCorr from prevIdx -> row (intermediate stations become PASS-THROUGH)
    const int step = (row > prevIdx) ? 1 : -1;
    QStringList newNodes;
    QStringList newSegs;
    for (int idx = prevIdx; idx != row; idx += step) {
        const QString& nA = curCorr->nodeIds[idx];
        const QString& nB = curCorr->nodeIds[idx + step];
        if (m_exportState.fullNodeIds.contains(nB)) {
            QMessageBox::warning(
                this,
                tpft::i18n::tr("顺序限制", "Route Order Restriction"),
                tpft::i18n::tr("仅支持顺向选择，不能沿线路回头经过已选车站「%1」！",
                               "Select stations in order. You cannot double back along the corridor "
                               "through the previously selected station \"%1\".").arg(nodeName(nB)));
            updateExportRouteVisuals();
            return;
        }
        const QString segId = findCorridorSegmentBetween(*curCorr, nA, nB);
        if (segId.isEmpty()) {
            QMessageBox::warning(
                this,
                tpft::i18n::tr("线路路段缺失", "Missing Corridor Segment"),
                tpft::i18n::tr("全局线路「%1」中缺少「%2 ↔ %3」的物理路段，无法自动连贯经由。",
                               "Global Corridor \"%1\" is missing the physical segment \"%2 ↔ %3\". "
                               "The route cannot be connected automatically.")
                    .arg(curCorr->name, nodeName(nA), nodeName(nB)));
            updateExportRouteVisuals();
            return;
        }
        if (m_exportState.segmentIds.contains(segId)) {
            QMessageBox::warning(this, tpft::i18n::tr("顺序限制", "Route Order Restriction"),
                                 tpft::i18n::tr("不能回头重复经过已选路段！",
                                                "You cannot double back through a previously selected segment."));
            updateExportRouteVisuals();
            return;
        }
        newNodes.push_back(nB);
        newSegs.push_back(segId);
    }

    m_exportHistory.push_back(m_exportState);
    for (const QString& nid : newNodes) m_exportState.fullNodeIds.push_back(nid);
    for (const QString& sid : newSegs) m_exportState.segmentIds.push_back(sid);
    m_exportState.stopNodeIds.insert(pickedNodeId);
    m_exportState.lastCorridorId = curCorr->id;
    updateExportRouteVisuals();
}

void ProfilerTab::updateExportRouteVisuals() {
    const RulerProfile* ruler = m_model.findRuler(m_model.activeRulerId);
    const QString rName = ruler ? ruler->name : m_model.activeRulerId;

    // 1. Update MapCanvas highlights: distinguish STOP stations (solid purple) vs PASS-THROUGH stations (hollow blue)
    QSet<QString> hlSegs;
    for (const QString& sid : m_exportState.segmentIds) hlSegs.insert(sid);

    QSet<QString> hlStopStations;
    QSet<QString> hlPassStations;
    for (int i = 0; i < m_exportState.fullNodeIds.size(); ++i) {
        const QString& nid = m_exportState.fullNodeIds[i];
        const bool isStop = (i == 0) || m_exportState.stopNodeIds.contains(nid);
        if (isStop) hlStopStations.insert(nid);
        else hlPassStations.insert(nid);
    }

    m_mapCanvas->setHighlightedSegments(hlSegs);
    m_mapCanvas->setHighlightedStations(hlStopStations);
    m_mapCanvas->setHighlightedPassStations(hlPassStations);

    // 2. Update Top Banner text & button enable states
    QStringList routeTokens;
    for (int i = 0; i < m_exportState.fullNodeIds.size(); ++i) {
        const QString& nid = m_exportState.fullNodeIds[i];
        const QString name = m_model.nodes.contains(nid) ? m_model.nodes[nid].name : nid;
        const bool isStop = (i == 0) || m_exportState.stopNodeIds.contains(nid);
        if (i == 0) {
            routeTokens.push_back(tpft::i18n::tr("%1(始发)", "%1 (Origin)").arg(name));
        } else if (isStop) {
            routeTokens.push_back(tpft::i18n::tr("%1(停)", "%1 (Stop)").arg(name));
        } else {
            routeTokens.push_back(tpft::i18n::tr("[%1(过)]", "%1 [Pass]").arg(name));
        }
    }

    const QString routeStr = routeTokens.isEmpty()
        ? tpft::i18n::tr("请在左侧地图或右侧线路表中点击「起点站」开始按顺序排图（可跨站、可跨线换乘）。",
                         "Click the origin station on the map on the left or in the corridor table on the right "
                         "to start building the timetable in order. You can skip stations and switch corridors.")
        : routeTokens.join(QStringLiteral(" → "));

    const int curLegNum = m_exportState.committedLegs.size() + 1;
    m_exportBannerLabel->setText(
        tpft::i18n::tr("【导出车次 · 锁定标尺：%1 · 当前第 %2 段】\n%3",
                       "[Export Train Timetable · Locked Ruler: %1 · Current Leg: %2]\n%3")
            .arg(rName).arg(curLegNum).arg(routeStr));

    const ExportRoutePlan combined = buildCombinedExportPlan();
    const bool hasActiveLeg = (m_exportState.fullNodeIds.size() >= 2 &&
                               m_exportState.segmentIds.size() == m_exportState.fullNodeIds.size() - 1);
    const bool activeEndIsWp = !m_exportState.fullNodeIds.isEmpty()
        && m_model.nodes.value(m_exportState.fullNodeIds.back()).isWaypoint;
    const bool hasCombined = (combined.fullNodeIds.size() >= 2 &&
                              combined.segmentIds.size() == combined.fullNodeIds.size() - 1);
    const bool alreadyClosed = hasCombined && (combined.fullNodeIds.first() == combined.fullNodeIds.last());
    const bool combinedEndIsWp = hasCombined && m_model.nodes.value(combined.fullNodeIds.back()).isWaypoint;

    m_exportNextLegBtn->setEnabled(hasActiveLeg && !activeEndIsWp);
    m_exportMirrorCloseBtn->setEnabled(hasCombined && !alreadyClosed && !combinedEndIsWp);
    m_exportUndoBtn->setEnabled(!m_exportHistory.isEmpty());
    m_exportGenBtn->setEnabled(hasCombined);

    // 3. Refresh cumulative history panel & right corridor table
    refreshExportHistoryPanel();
    applyActiveCorridorHighlight();
}

void ProfilerTab::onGenerateXlsxClicked() {
    if (!m_isExportMode) return;

    ExportRoutePlan plan = buildCombinedExportPlan();
    if (plan.fullNodeIds.size() < 2 || plan.segmentIds.size() != plan.fullNodeIds.size() - 1) {
        return;
    }

    if (plan.fullNodeIds.first() != plan.fullNodeIds.last()) {
        const QString oName = m_model.nodes.value(plan.fullNodeIds.first()).name;
        const QString eName = m_model.nodes.value(plan.fullNodeIds.last()).name;
        const auto reply = QMessageBox::question(
            this,
            tpft::i18n::tr("交路尚未闭合", "Route Not Closed"),
            tpft::i18n::tr("当前交路从「%1」到「%2」尚未闭合回到起点站。\n\n"
                           "若需要完整往返/折返交路，请点「否」返回，使用「进入下一段」或「原路折返闭合」继续排图。\n"
                           "是否仍按当前单程交路直接导出？",
                           "The current route from \"%1\" to \"%2\" does not return to the origin station.\n\n"
                           "For a full round-trip or turn-back loop, click No and use Next Leg or Mirror Return & Close.\n"
                           "Export this one-way route anyway?")
                .arg(oName, eName),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No);
        if (reply != QMessageBox::Yes) return;
    }

    // 1. Strict data completeness check FIRST!
    const ExportResult check = validateExportRoute(m_model, plan);
    if (!check.ok) {
        const QString detail = check.missingItems.isEmpty()
            ? check.errorSummary
            : (check.errorSummary + QStringLiteral("\n\n• ") + check.missingItems.join(QStringLiteral("\n• ")));
        QMessageBox::warning(this, tpft::i18n::tr("数据不足，无法生成", "Insufficient Data"), detail);
        return;
    }

    // 2. Show train naming + vehicle door-animation selector dialog
    const RulerProfile* ruler = m_model.findRuler(plan.rulerId);
    const QVector<DoorAnimEntry> animLib = ProfilerModel::loadDoorAnimLibrary(m_config.projectFilePath);

    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("生成车次时刻表", "Export Train Timetable"));
    dlg.setMinimumWidth(440);
    auto* dlgLayout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(tpft::i18n::tr("例如：G123、T109、K27", "e.g. G123, T109, K27"));

    auto* animCombo = new QComboBox(&dlg);
    const double rulerOpen = ruler ? ruler->effectiveDoorOpenSec() : 0.0;
    const double rulerClose = ruler ? ruler->effectiveDoorCloseSec() : 0.0;
    animCombo->addItem(
        tpft::i18n::tr("默认：沿用标尺实测动画（开 %1s · 关 %2s）",
                       "Default: Ruler measured animation (Open %1s · Close %2s)")
            .arg(rulerOpen, 0, 'f', 1)
            .arg(rulerClose, 0, 'f', 1),
        QStringLiteral("__ruler__"));
    for (int i = 0; i < animLib.size(); ++i) {
        animCombo->addItem(
            tpft::i18n::tr("%1（开 %2s · 关 %3s）", "%1 (Open %2s · Close %3s)")
                .arg(animLib[i].vehicleName)
                .arg(animLib[i].doorOpenSec, 0, 'f', 1)
                .arg(animLib[i].doorCloseSec, 0, 'f', 1),
            i);
    }
    animCombo->addItem(tpft::i18n::tr("手动输入起停开关门动画时长...", "Enter door animation durations manually..."), QStringLiteral("__manual__"));

    auto* openSpin = new QDoubleSpinBox(&dlg);
    openSpin->setRange(0.0, 60.0); openSpin->setDecimals(1); openSpin->setSingleStep(0.5);
    openSpin->setSuffix(tpft::i18n::tr(" 秒", " s"));
    openSpin->setValue(rulerOpen);
    openSpin->setEnabled(false);

    auto* closeSpin = new QDoubleSpinBox(&dlg);
    closeSpin->setRange(0.0, 60.0); closeSpin->setDecimals(1); closeSpin->setSingleStep(0.5);
    closeSpin->setSuffix(tpft::i18n::tr(" 秒", " s"));
    closeSpin->setValue(rulerClose);
    closeSpin->setEnabled(false);

    connect(animCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg,
            [animCombo, openSpin, closeSpin, &animLib, rulerOpen, rulerClose](int idx) {
                const QVariant data = animCombo->itemData(idx);
                if (data.toString() == QStringLiteral("__ruler__")) {
                    openSpin->setValue(rulerOpen);
                    closeSpin->setValue(rulerClose);
                    openSpin->setEnabled(false);
                    closeSpin->setEnabled(false);
                } else if (data.toString() == QStringLiteral("__manual__")) {
                    openSpin->setEnabled(true);
                    closeSpin->setEnabled(true);
                } else {
                    const int libIdx = data.toInt();
                    if (libIdx >= 0 && libIdx < animLib.size()) {
                        openSpin->setValue(animLib[libIdx].doorOpenSec);
                        closeSpin->setValue(animLib[libIdx].doorCloseSec);
                    }
                    openSpin->setEnabled(false);
                    closeSpin->setEnabled(false);
                }
            });

    form->addRow(tpft::i18n::tr("车次名称：", "Train Name:"), nameEdit);
    form->addRow(tpft::i18n::tr("车型 / 开关门动画：", "Vehicle / Door Anim:"), animCombo);
    form->addRow(tpft::i18n::tr("开门动画时长：", "Door Open Time:"), openSpin);
    form->addRow(tpft::i18n::tr("关门动画时长：", "Door Close Time:"), closeSpin);
    dlgLayout->addLayout(form);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    btns->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("生成 XLSX", "Generate XLSX"));
    btns->button(QDialogButtonBox::Cancel)->setText(tpft::i18n::tr("取消", "Cancel"));
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlgLayout->addWidget(btns);

    if (dlg.exec() != QDialog::Accepted) return;
    const QString trainName = nameEdit->text().trimmed();
    if (trainName.isEmpty()) return;

    static const QRegularExpression kBadChars(QStringLiteral(R"([<>:"/\\|?*\x00-\x1F])"));
    if (kBadChars.match(trainName).hasMatch()) {
        QMessageBox::warning(this, tpft::i18n::tr("名称无效", "Invalid Name"),
                             tpft::i18n::tr("文件名不能包含 < > : \" / \\ | ? * 等特殊字符。",
                                            "File name cannot contain special characters such as < > : \" / \\ | ? *."));
        return;
    }

    plan.trainName = trainName;
    const QVariant selData = animCombo->currentData();
    if (selData.toString() == QStringLiteral("__manual__")) {
        plan.overrideDoorOpenSec = openSpin->value();
        plan.overrideDoorCloseSec = closeSpin->value();
        plan.vehicleAnimLabel = tpft::i18n::tr("手动输入", "Manual");
    } else if (selData.toString() != QStringLiteral("__ruler__")) {
        const int libIdx = selData.toInt();
        if (libIdx >= 0 && libIdx < animLib.size()) {
            plan.overrideDoorOpenSec = animLib[libIdx].doorOpenSec;
            plan.overrideDoorCloseSec = animLib[libIdx].doorCloseSec;
            plan.vehicleAnimLabel = animLib[libIdx].vehicleName;
        }
    }
    const QString outPath = QDir(m_config.projectDir).filePath(trainName + QStringLiteral(".xlsx"));
    const ExportResult exp = exportRouteToXlsx(m_model, plan, outPath);
    if (!exp.ok) {
        QMessageBox::critical(this, tpft::i18n::tr("导出失败", "Export Failed"), exp.errorSummary);
        return;
    }

    QMessageBox::information(
        this,
        tpft::i18n::tr("导出成功", "Export Succeeded"),
        tpft::i18n::tr("已成功生成车次时刻表 XLSX 文件：\n\n%1", "Train timetable XLSX generated:\n\n%1").arg(exp.outputPath));
}

void ProfilerTab::refreshRulerCombo() {
    m_rulerCombo->blockSignals(true);
    m_rulerCombo->clear();

    int selectIdx = -1;
    for (int i = 0; i < m_model.rulers.size(); ++i) {
        const RulerProfile& r = m_model.rulers[i];
        const QString display = r.isAutoNamed
            ? tpft::i18n::tr("%1 (建议重命名)", "%1 (Rename Recommended)").arg(r.name)
            : r.name;
        m_rulerCombo->addItem(display, r.id);
        if (r.id == m_model.activeRulerId) {
            selectIdx = i;
        }
    }

    if (m_model.rulers.isEmpty()) {
        m_rulerCombo->addItem(tpft::i18n::tr("（暂无标尺数据，请先在游戏中录制）", "(No rulers yet — record in-game first)"), QString());
        m_renameRulerBtn->setEnabled(false);
        m_mergeRulersBtn->setEnabled(false);
        m_rulerHintLabel->setVisible(false);
    } else {
        if (selectIdx < 0) selectIdx = 0;
        m_rulerCombo->setCurrentIndex(selectIdx);
        m_model.activeRulerId = m_model.rulers[selectIdx].id;
        m_renameRulerBtn->setEnabled(true);
        m_mergeRulersBtn->setEnabled(m_model.rulers.size() >= 2);
        const bool isAuto = m_model.rulers[selectIdx].isAutoNamed;
        m_rulerHintLabel->setText(tpft::i18n::tr(
            "提示：当前标尺为自动命名（速度等级 + 首节车厢/动车组名），建议点击「重命名」改为易记名称。",
            "Tip: This ruler uses an auto-generated name (speed tier + lead vehicle). Click Rename to give it a memorable name."));
        m_rulerHintLabel->setVisible(isAuto);
    }
    m_rulerCombo->blockSignals(false);
}

void ProfilerTab::onRulerComboChanged(int index) {
    if (index < 0 || index >= m_model.rulers.size()) return;
    const auto& curR = m_model.rulers[index];
    m_model.activeRulerId = curR.id;
    m_rulerHintLabel->setVisible(curR.isAutoNamed);
    m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
    applyActiveCorridorHighlight();
    persistModel();
}

void ProfilerTab::onRenameRulerClicked() {
    RulerProfile* r = m_model.findRuler(m_model.activeRulerId);
    if (!r) return;

    bool ok = false;
    const QString newName = QInputDialog::getText(
        this,
        tpft::i18n::tr("重命名标尺", "Rename Ruler"),
        tpft::i18n::tr("请输入新的标尺名称（例如：160普速25G、300复兴号）：",
                       "Enter a new ruler name (e.g. 160km/h Express, 300km/h HSR):"),
        QLineEdit::Normal,
        r->name,
        &ok);
    if (ok && !newName.trimmed().isEmpty()) {
        r->name = newName.trimmed();
        r->isAutoNamed = false;
        persistModel();
        refreshRulerCombo();
    }
}

void ProfilerTab::onMergeRulersClicked() {
    if (m_model.rulers.size() < 2) {
        QMessageBox::information(this, tpft::i18n::tr("无法合并", "Cannot Merge"),
                                 tpft::i18n::tr("至少需要 2 个标尺才能进行合并。", "At least 2 rulers are required to merge."));
        return;
    }

    QDialog dlg(this);
    dlg.setWindowTitle(tpft::i18n::tr("合并标尺（按优先级排列）", "Merge Rulers (Ordered by Priority)"));
    dlg.setMinimumWidth(460);

    auto* layout = new QVBoxLayout(&dlg);
    auto* desc = new QLabel(
        tpft::i18n::tr("勾选要合并的标尺，并用右侧「上移/下移」调整优先级顺序（越靠上优先级越高）：\n"
                       "• 当同一区间/动力学存在冲突时，严格服从高优先级标尺的数据；\n"
                       "• 高优先级缺失的区间、过站或咽喉数据将由低优先级标尺补齐。",
                       "Check rulers to merge and use Move Up / Move Down to set priority (top = highest):\n"
                       "• When segment or dynamics data conflict, the higher-priority ruler wins.\n"
                       "• Missing segments, pass-throughs, or junction boxes are filled from lower-priority rulers."),
        &dlg);
    desc->setWordWrap(true);
    desc->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));
    layout->addWidget(desc);

    auto* midRow = new QHBoxLayout();
    auto* list = new QListWidget(&dlg);
    list->setMinimumHeight(180);
    for (const auto& r : m_model.rulers) {
        auto* item = new QListWidgetItem(
            tpft::i18n::tr("%1  [%2km/h · %3个区间]", "%1  [%2 km/h · %3 segs]").arg(r.name).arg(r.speedTierKmh).arg(r.segments.size()),
            list);
        item->setData(Qt::UserRole, r.id);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Unchecked);
    }
    midRow->addWidget(list, 1);

    auto* moveCol = new QVBoxLayout();
    auto* upBtn = new QPushButton(tpft::i18n::tr("↑ 上移", "↑ Move Up"), &dlg);
    auto* downBtn = new QPushButton(tpft::i18n::tr("↓ 下移", "↓ Move Down"), &dlg);
    moveCol->addWidget(upBtn);
    moveCol->addWidget(downBtn);
    moveCol->addStretch();
    midRow->addLayout(moveCol);
    layout->addLayout(midRow);

    auto* nameForm = new QFormLayout();
    auto* nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(tpft::i18n::tr("留空则沿用最高优先级标尺的名称", "Leave blank to keep the highest-priority ruler name"));
    nameForm->addRow(tpft::i18n::tr("合并后名称：", "Merged Name:"), nameEdit);
    layout->addLayout(nameForm);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("执行合并", "Merge"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tpft::i18n::tr("取消", "Cancel"));
    layout->addWidget(buttons);

    connect(upBtn, &QPushButton::clicked, &dlg, [list]() {
        const int r = list->currentRow();
        if (r > 0) {
            QListWidgetItem* it = list->takeItem(r);
            list->insertItem(r - 1, it);
            list->setCurrentRow(r - 1);
        }
    });
    connect(downBtn, &QPushButton::clicked, &dlg, [list]() {
        const int r = list->currentRow();
        if (r >= 0 && r + 1 < list->count()) {
            QListWidgetItem* it = list->takeItem(r);
            list->insertItem(r + 1, it);
            list->setCurrentRow(r + 1);
        }
    });
    connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dlg, [&]() {
        QStringList checkedIds;
        QSet<int> tiers;
        for (int i = 0; i < list->count(); ++i) {
            QListWidgetItem* it = list->item(i);
            if (it->checkState() == Qt::Checked) {
                const QString rid = it->data(Qt::UserRole).toString();
                checkedIds.push_back(rid);
                if (const RulerProfile* rp = m_model.findRuler(rid)) {
                    tiers.insert(rp->speedTierKmh);
                }
            }
        }
        if (checkedIds.size() < 2) {
            QMessageBox::warning(&dlg, tpft::i18n::tr("选择不足", "Not Enough Selected"),
                                 tpft::i18n::tr("请至少勾选 2 个要合并的标尺。", "Please check at least 2 rulers to merge."));
            return;
        }
        if (tiers.size() > 1) {
            QStringList tierStrs;
            for (int t : tiers) tierStrs.push_back(QStringLiteral("%1km/h").arg(t));
            const auto ans = QMessageBox::warning(
                &dlg,
                tpft::i18n::tr("速度等级不一致提醒", "Mismatched Speed Tiers"),
                tpft::i18n::tr("检测到所选标尺包含不同速度等级（%1）！\n\n"
                               "不同速度等级的车次动力学特征差异较大，强行合并可能导致推演偏差。\n"
                               "确定要按当前优先级合并这些标尺吗？",
                               "Selected rulers have different speed tiers (%1).\n\n"
                               "Trains in different speed tiers have different dynamics; merging may cause inaccurate estimates.\n"
                               "Proceed with merging in the current priority order?")
                    .arg(tierStrs.join(QStringLiteral(", "))),
                QMessageBox::Yes | QMessageBox::No,
                QMessageBox::No);
            if (ans != QMessageBox::Yes) return;
        }
        if (!snapshotBeforeChange(tpft::i18n::tr("合并标尺前", "BeforeMergeRulers"))) return;
        if (m_model.mergeRulers(checkedIds, nameEdit->text().trimmed())) {
            persistModel();
            refreshRulerCombo();
            m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
            m_mapCanvas->refreshVisuals();
            applyActiveCorridorHighlight();
            dlg.accept();
        }
    });

    dlg.exec();
}

void ProfilerTab::onStatusModeToggled(bool checked) {
    m_mapCanvas->setDisplayMode(checked ? MapDisplayMode::RulerStatus : MapDisplayMode::Speed);
}

void ProfilerTab::onStationClicked(const QString& stationId) {
    if (m_deleteMode != MapDeleteMode::None) return;
    if (!m_model.nodes.value(stationId).isWaypoint) {
        bool connected = false;
        for (const auto& seg : std::as_const(m_model.segments))
            if (seg.fromNodeId == stationId || seg.toNodeId == stationId) {connected=true; break;}
        if (!connected && (m_isExportMode || m_isBuildingCorridor)) {
            QMessageBox::information(this,i18n::tr("暂无路段","No segments"),
                i18n::tr("「%1」还没有已测路段，请先导入经过该站的轨迹。","Import a recording through %1 first.").arg(m_model.nodes.value(stationId).name));
            return;
        }
        if (!m_isExportMode && !m_isBuildingCorridor) {
            if (manageStations(this,m_config.projectFilePath,m_model,m_mapCanvas,stationId)) refreshStationRelations();
            return;
        }
    }
    if (m_isExportMode) {
        handleExportStationPickOnMap(stationId);
        return;
    }
    if (!m_isBuildingCorridor) return;

    if (m_draftNodeIds.isEmpty()) {
        m_draftNodeIds.push_back(stationId);
        updateCorridorBuilderPreview();
        return;
    }

    const QString prevNode = m_draftNodeIds.back();
    if (prevNode == stationId) {
        updateCorridorBuilderPreview();
        return;
    }

    QStringList matches;
    for (auto it = m_model.segments.constBegin(); it != m_model.segments.constEnd(); ++it) {
        const PhysicalSegment& s = it.value();
        if ((s.fromNodeId == prevNode && s.toNodeId == stationId) ||
            (s.fromNodeId == stationId && s.toNodeId == prevNode)) {
            matches.push_back(s.id);
        }
    }

    if (matches.size() == 1) {
        if (!m_draftSegmentIds.contains(matches.first())) {
            m_draftSegmentIds.push_back(matches.first());
        }
        m_draftNodeIds.push_back(stationId);
    } else if (matches.size() > 1) {
        updateCorridorBuilderPreview();
        QMessageBox::information(
            this,
            tpft::i18n::tr("存在平行线路", "Parallel Segments Detected"),
            tpft::i18n::tr("这两座车站之间有 %1 条平行路段，请直接在地图上点击你要走的那一条路段！",
                           "There are %1 parallel segments between these stations. Click the exact segment on the map.")
                .arg(matches.size()));
    } else {
        m_draftNodeIds.push_back(stationId);
    }

    updateCorridorBuilderPreview();
}

void ProfilerTab::onSegmentClicked(const QString& segmentId) {
    if (m_deleteMode == MapDeleteMode::DeleteSegment) {
        onDeleteSegmentRequested(segmentId);
        return;
    }
    if (m_deleteMode == MapDeleteMode::DeleteRulerData) {
        deleteRulerDataOnSegment(segmentId);
        return;
    }
    if (m_isExportMode) {
        handleExportSegmentPickOnMap(segmentId);
        return;
    }

    if (!m_isBuildingCorridor) return;

    if (!m_model.segments.contains(segmentId)) return;
    const PhysicalSegment& seg = m_model.segments[segmentId];

    if (!m_draftSegmentIds.contains(segmentId)) {
        m_draftSegmentIds.push_back(segmentId);
    }

    if (m_draftNodeIds.isEmpty()) {
        m_draftNodeIds.push_back(seg.fromNodeId);
        m_draftNodeIds.push_back(seg.toNodeId);
    } else {
        const QString last = m_draftNodeIds.back();
        if (last == seg.fromNodeId) {
            m_draftNodeIds.push_back(seg.toNodeId);
        } else if (last == seg.toNodeId) {
            m_draftNodeIds.push_back(seg.fromNodeId);
        } else {
            if (!m_draftNodeIds.contains(seg.fromNodeId)) m_draftNodeIds.push_back(seg.fromNodeId);
            if (!m_draftNodeIds.contains(seg.toNodeId)) m_draftNodeIds.push_back(seg.toNodeId);
        }
    }

    updateCorridorBuilderPreview();
}

void ProfilerTab::onEmptyClicked() {
    if (m_isBuildingCorridor) {
        updateCorridorBuilderPreview();
    } else if (m_isExportMode) {
        updateExportRouteVisuals();
    }
}

void ProfilerTab::onDeleteSegmentRequested(const QString& segmentId) {
    if (m_isExportMode) return;
    if (!m_model.segments.contains(segmentId)) return;
    const PhysicalSegment& seg = m_model.segments[segmentId];
    const QString fromName = m_model.nodes.contains(seg.fromNodeId)
        ? m_model.nodes[seg.fromNodeId].name : seg.fromNodeId;
    const QString toName = m_model.nodes.contains(seg.toNodeId)
        ? m_model.nodes[seg.toNodeId].name : seg.toNodeId;

    const auto ans = QMessageBox::warning(
        this,
        tpft::i18n::tr("确认删除路段", "Confirm Delete Segment"),
        tpft::i18n::tr("确定要删除路段「%1 ↔ %2 (#%3)」吗？\n\n"
                       "• 将同时删除经过该路段的【全部标尺数据】及全局线路引用。\n"
                       "• 请谨慎仅删除错误部分，并在游戏内 Mod 中点击「清空缓存」后再重新录制！",
                       "Delete segment \"%1 ↔ %2 (#%3)\"?\n\n"
                       "• All ruler data and global corridor references using this segment will also be removed.\n"
                       "• Clear old recording cache in-game before re-recording if needed.")
            .arg(fromName, toName)
            .arg(seg.parallelIndex),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (ans != QMessageBox::Yes) return;

    if (!snapshotBeforeChange(tpft::i18n::tr("删物理段前_%1-%2", "BeforeDelSeg_%1-%2").arg(fromName, toName))) return;
    m_model.deleteSegmentCascade(segmentId);
    persistModel();
    refreshRulerCombo();
    m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
    m_mapCanvas->setSelectedSegmentId(QString());
    m_mapCanvas->refreshVisuals();
    refreshCorridorTabs();
    applyActiveCorridorHighlight();
}

void ProfilerTab::deleteRulerDataOnSegment(const QString& segmentId) {
    if (!m_model.segments.contains(segmentId)) return;
    const RulerProfile* r = m_model.findRuler(m_model.activeRulerId);
    if (!r) return;

    if (!r->segments.contains(segmentId)) {
        QMessageBox::information(this, tpft::i18n::tr("无需删除", "Nothing to Delete"),
                                 tpft::i18n::tr("当前标尺「%1」在该路段上原本就没有录入数据。",
                                                "The active ruler \"%1\" has no data on this segment.").arg(r->name));
        return;
    }

    const PhysicalSegment& seg = m_model.segments[segmentId];
    const QString fromName = m_model.nodes.contains(seg.fromNodeId)
        ? m_model.nodes[seg.fromNodeId].name : seg.fromNodeId;
    const QString toName = m_model.nodes.contains(seg.toNodeId)
        ? m_model.nodes[seg.toNodeId].name : seg.toNodeId;

    const auto ans = QMessageBox::warning(
        this,
        tpft::i18n::tr("确认删除当前标尺数据", "Confirm Delete Ruler Data"),
        tpft::i18n::tr("确定要清除标尺「%1」在路段「%2 ↔ %3 (#%4)」上的数据吗？\n\n"
                       "• 仅清除该标尺的数据，保留路段拓扑及其他标尺数据（若该标尺已无任何路段，将一并删除该空标尺）。\n"
                       "• 请谨慎仅删除错误部分，并在游戏内 Mod 中点击「清空缓存」后再重新录制！",
                       "Clear ruler \"%1\" data on segment \"%2 ↔ %3 (#%4)\"?\n\n"
                       "• Only this ruler's data is removed; segment topology and other rulers are preserved (empty rulers are pruned automatically).\n"
                       "• Clear old recording cache in-game before re-recording if needed.")
            .arg(r->name, fromName, toName)
            .arg(seg.parallelIndex),
        QMessageBox::Yes | QMessageBox::No,
        QMessageBox::No);

    if (ans != QMessageBox::Yes) return;

    if (!snapshotBeforeChange(tpft::i18n::tr("删标尺段前_%1", "BeforeDelRulerSeg_%1").arg(r->name))) return;
    m_model.deleteRulerSegmentData(m_model.activeRulerId, segmentId);
    persistModel();
    refreshRulerCombo();
    m_mapCanvas->setActiveRulerId(m_model.activeRulerId);
    if (m_model.activeRulerId.isEmpty() && m_deleteMode == MapDeleteMode::DeleteRulerData) {
        setDeleteMode(MapDeleteMode::None);
    }
    m_mapCanvas->setSelectedSegmentId(QString());
    m_mapCanvas->refreshVisuals();
}

void ProfilerTab::onStartNewCorridor() {
    m_isBuildingCorridor = true;
    m_activeCorridorId.clear();
    m_draftNodeIds.clear();
    m_draftSegmentIds.clear();
    m_corridorNameEdit->clear();
    m_builderBox->setVisible(true);
    m_newCorridorBtn->setEnabled(false);
    m_delCorridorBtn->setEnabled(false);
    refreshCorridorTabs();
    m_corridorStationTable->setRowCount(0);
    m_corridorNameEdit->setFocus();
    updateCorridorBuilderPreview();
}

void ProfilerTab::onUndoCorridorStep() {
    if (!m_draftSegmentIds.isEmpty()) m_draftSegmentIds.removeLast();
    if (!m_draftNodeIds.isEmpty()) m_draftNodeIds.removeLast();
    updateCorridorBuilderPreview();
}

void ProfilerTab::onFinishNewCorridor() {
    const QString name = m_corridorNameEdit->text().trimmed();
    if (name.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("请输入线路名", "Corridor Name Required"),
                             tpft::i18n::tr("请先输入全局线路名称（例如：沪宁线）。", "Please enter a Global Corridor name first."));
        updateCorridorBuilderPreview();
        m_corridorNameEdit->setFocus();
        return;
    }
    if (m_draftSegmentIds.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("未选择路段", "No Segments Selected"),
                             tpft::i18n::tr("请在地图上依次点击车站或路段来组成该线路。", "Click stations or segments in order on the map to build the corridor."));
        updateCorridorBuilderPreview();
        return;
    }

    NamedCorridor c;
    c.id = QStringLiteral("corridor_%1").arg(m_model.corridors.size() + 1);
    c.name = name;
    c.nodeIds = m_draftNodeIds;
    c.segmentIds = m_draftSegmentIds;
    m_model.corridors.push_back(c);

    m_isBuildingCorridor = false;
    m_draftNodeIds.clear();
    m_draftSegmentIds.clear();
    m_builderBox->setVisible(false);
    m_newCorridorBtn->setEnabled(true);

    m_activeCorridorId = c.id;
    persistModel();
    refreshCorridorTabs();
    applyActiveCorridorHighlight();
}

void ProfilerTab::onCancelNewCorridor() {
    m_isBuildingCorridor = false;
    m_draftNodeIds.clear();
    m_draftSegmentIds.clear();
    m_builderBox->setVisible(false);
    m_newCorridorBtn->setEnabled(true);
    applyActiveCorridorHighlight();
}

void ProfilerTab::updateCorridorBuilderPreview() {
    QSet<QString> hlSegs;
    for (const QString& sid : m_draftSegmentIds) hlSegs.insert(sid);
    QSet<QString> hlStations;
    for (const QString& nid : m_draftNodeIds) hlStations.insert(nid);

    m_mapCanvas->setHighlightedSegments(hlSegs);
    m_mapCanvas->setHighlightedStations(hlStations);

    if (m_draftNodeIds.isEmpty() && m_draftSegmentIds.isEmpty()) {
        m_builderPreviewLabel->setText(
            tpft::i18n::tr("请在左侧地图上依次点击沿途车站或路段（平行线请直接点具体路段）。",
                           "Click stations or segments in order on the map (click specific segments for parallel tracks)."));
        return;
    }

    QStringList stationNames;
    for (const QString& nid : m_draftNodeIds) {
        stationNames.push_back(m_model.nodes.contains(nid) ? m_model.nodes[nid].name : nid);
    }
    m_builderPreviewLabel->setText(
        tpft::i18n::tr("已选 %1 站 / %2 路段：\n%3", "Selected %1 stations / %2 segments:\n%3")
            .arg(m_draftNodeIds.size())
            .arg(m_draftSegmentIds.size())
            .arg(stationNames.join(QStringLiteral(" → "))));
}

void ProfilerTab::refreshCorridorTabs() {
    m_corridorTabList->clear();

    bool activeStillExists = false;
    for (const auto& c : m_model.corridors) {
        if (c.id == m_activeCorridorId) {
            activeStillExists = true;
            break;
        }
    }
    if (!activeStillExists) m_activeCorridorId.clear();

    for (const NamedCorridor& c : m_model.corridors) {
        auto* item = new QListWidgetItem(c.name);
        item->setData(Qt::UserRole, c.id);
        const bool isActive = (c.id == m_activeCorridorId);
        if (isActive) {
            item->setBackground(QColor(QStringLiteral("#7C3AED")));
            item->setForeground(Qt::white);
            QFont f = item->font();
            f.setBold(true);
            item->setFont(f);
        }
        m_corridorTabList->addItem(item);
    }

    m_delCorridorBtn->setEnabled(!m_isBuildingCorridor && !m_isExportMode && !m_activeCorridorId.isEmpty());
}

void ProfilerTab::applyActiveCorridorHighlight() {
    m_corridorStationTable->setRowCount(0);

    if (m_activeCorridorId.isEmpty()) {
        if (!m_isExportMode) {
            m_mapCanvas->setHighlightedSegments({});
            m_mapCanvas->setHighlightedStations({});
        }
        return;
    }

    const NamedCorridor* target = nullptr;
    for (const auto& c : m_model.corridors) {
        if (c.id == m_activeCorridorId) {
            target = &c;
            break;
        }
    }
    if (!target) {
        if (!m_isExportMode) {
            m_mapCanvas->setHighlightedSegments({});
            m_mapCanvas->setHighlightedStations({});
        }
        return;
    }

    const RulerProfile* activeRuler = m_model.findRuler(m_model.activeRulerId);

    auto formatMmSs = [](double sec) -> QString {
        const int total = static_cast<int>(std::llround(sec));
        const int mins = total / 60;
        const int rem = total % 60;
        return (mins > 0)
            ? tpft::i18n::tr("%1分%2秒", "%1m%2s").arg(mins).arg(rem, 2, 10, QLatin1Char('0'))
            : tpft::i18n::tr("%1秒", "%1s").arg(rem);
    };

    // Determine per-station stop/pass capability along this corridor under activeRuler,
    // and compute directional leg times using the exact same physics engine as XLSX export.
    const int nNodes = target->nodeIds.size();
    QVector<bool> nodeHasStop(nNodes, false);
    QVector<bool> nodeHasPass(nNodes, false);
    QStringList corrSegIds;
    bool allSegsMatched = (nNodes >= 2);
    for (int i = 1; i < nNodes; ++i) {
        const QString& prevNid = target->nodeIds[i - 1];
        const QString& nid = target->nodeIds[i];
        const QString matchedSegId = findCorridorSegmentBetween(*target, prevNid, nid);
        corrSegIds.push_back(matchedSegId);
        if (matchedSegId.isEmpty() || !m_model.segments.contains(matchedSegId)) {
            allSegsMatched = false;
            continue;
        }
        if (activeRuler && activeRuler->segments.contains(matchedSegId)) {
            const PhysicalSegment& seg = m_model.segments[matchedSegId];
            const RulerSegmentData& rsd = activeRuler->segments[matchedSegId];
            const bool prevIsFrom = (seg.fromNodeId == prevNid);
            if (prevIsFrom ? rsd.fromHasStop : rsd.toHasStop) nodeHasStop[i - 1] = true;
            if (prevIsFrom ? rsd.fromHasPassThrough : rsd.toHasPassThrough) nodeHasPass[i - 1] = true;
            if (prevIsFrom ? rsd.toHasStop : rsd.fromHasStop) nodeHasStop[i] = true;
            if (prevIsFrom ? rsd.toHasPassThrough : rsd.fromHasPassThrough) nodeHasPass[i] = true;
        }
    }

    QVector<double> estLegTimes(nNodes, -1.0);
    if (activeRuler && allSegsMatched && nNodes >= 2) {
        ExportRoutePlan corrPlan;
        corrPlan.rulerId = activeRuler->id;
        corrPlan.fullNodeIds = target->nodeIds;
        corrPlan.segmentIds = corrSegIds;
        corrPlan.stopFlags.resize(nNodes);
        for (int i = 0; i < nNodes; ++i) {
            const bool isWp = m_model.nodes.value(target->nodeIds[i]).isWaypoint;
            const bool isStop = !isWp && (i == 0 || i == nNodes - 1 || nodeHasStop[i]);
            corrPlan.stopFlags[i] = isStop;
            if (isStop) corrPlan.stopNodeIds.insert(target->nodeIds[i]);
        }
        estLegTimes = estimatePlanLegTimesSec(m_model, corrPlan);
    }

    m_corridorStationTable->setRowCount(nNodes);
    for (int i = 0; i < nNodes; ++i) {
        const QString& nid = target->nodeIds[i];
        const bool isWp = m_model.nodes.value(nid).isWaypoint;
        const QString stName = m_model.nodes.contains(nid) ? m_model.nodes[nid].name : nid;
        const QString prefix = (i == 0)
            ? QStringLiteral("● ")
            : ((i == nNodes - 1) ? QStringLiteral("■ ") : QStringLiteral("│ "));

        QString roleTag;
        bool inExportRoute = false;
        bool isExportStop = false;
        if (m_isExportMode && m_exportState.fullNodeIds.contains(nid)) {
            inExportRoute = true;
            if (!m_exportState.fullNodeIds.isEmpty() && m_exportState.fullNodeIds.first() == nid) {
                roleTag = m_exportState.committedLegs.isEmpty()
                    ? tpft::i18n::tr(" [始发]", " [Origin]") : tpft::i18n::tr(" [本段起点]", " [Leg Start]");
                isExportStop = true;
            } else if (m_exportState.stopNodeIds.contains(nid)) {
                roleTag = tpft::i18n::tr(" [停站]", " [Stop]");
                isExportStop = true;
            } else {
                roleTag = tpft::i18n::tr(" [通过]", " [Pass]");
            }
        } else if (!m_isExportMode) {
            if (isWp) {
                roleTag = tpft::i18n::tr(" [线路所]", " [Waypoint]");
            } else if (activeRuler && !nodeHasStop[i] && nodeHasPass[i]) {
                roleTag = tpft::i18n::tr(" [直通]", " [Pass]");
            }
        }

        auto* nameItem = new QTableWidgetItem(
            QStringLiteral("%1%2. %3%4").arg(prefix).arg(i + 1).arg(stName, roleTag));
        if (!m_isExportMode && !isWp && activeRuler && !nodeHasStop[i] && nodeHasPass[i]) {
            nameItem->setForeground(QColor(QStringLiteral("#64748B")));
        }

        QString timeText;
        bool isCollected = false;
        if (i >= 1) {
            if (estLegTimes[i] > 0.5) {
                timeText = formatMmSs(estLegTimes[i]);
                isCollected = true;
            } else {
                const QString& prevNid = target->nodeIds[i - 1];
                const QString& matchedSegId = corrSegIds[i - 1];
                if (activeRuler && !matchedSegId.isEmpty() && activeRuler->segments.contains(matchedSegId)) {
                    const RulerSegmentData& rsd = activeRuler->segments[matchedSegId];
                    const bool prevIsWaypoint = m_model.nodes.value(prevNid).isWaypoint;
                    if (prevIsWaypoint || isWp) {
                        const auto segIt = m_model.segments.constFind(matchedSegId);
                        if (segIt != m_model.segments.constEnd() && rsd.hasBodyData && rsd.minRunTimeSec > 0.5) {
                            const bool prevIsFrom = segIt->fromNodeId == prevNid;
                            const bool prevHasPass = prevIsFrom ? rsd.fromHasPassThrough : rsd.toHasPassThrough;
                            const bool currHasPass = prevIsFrom ? rsd.toHasPassThrough : rsd.fromHasPassThrough;
                            if ((!prevIsWaypoint || prevHasPass) && (!isWp || currHasPass)) {
                                timeText = formatMmSs(rsd.minRunTimeSec);
                                isCollected = true;
                            }
                        }
                    } else if (rsd.hasBodyData && rsd.fromHasStop && rsd.toHasStop && rsd.stopToStopTimeSec > 0.5) {
                        timeText = formatMmSs(rsd.stopToStopTimeSec);
                        isCollected = true;
                    } else if (rsd.hasBodyData && rsd.minRunTimeSec > 0.5) {
                        timeText = formatMmSs(rsd.minRunTimeSec);
                        isCollected = true;
                    }
                }
            }
            if (!isCollected) {
                timeText = tpft::i18n::tr("未采集", "No Data");
            }
        }

        auto* timeItem = new QTableWidgetItem(timeText);
        timeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        if (i >= 1 && !isCollected) {
            timeItem->setForeground(QColor(QStringLiteral("#94A3B8")));
        }

        // Synchronized highlight on corridor table rows when in Export Mode
        if (inExportRoute) {
            const QColor bg = isExportStop ? QColor(QStringLiteral("#EDE9FE")) : QColor(QStringLiteral("#EFF6FF"));
            const QColor fg = isExportStop ? QColor(QStringLiteral("#5B21B6")) : QColor(QStringLiteral("#1D4ED8"));
            nameItem->setBackground(bg);
            nameItem->setForeground(fg);
            timeItem->setBackground(bg);
            if (isExportStop) {
                QFont f = nameItem->font();
                f.setBold(true);
                nameItem->setFont(f);
            }
        }

        m_corridorStationTable->setItem(i, 0, nameItem);
        m_corridorStationTable->setItem(i, 1, timeItem);
    }

    // In normal mode, selecting a corridor highlights the corridor on the map;
    // In export mode, MapCanvas stays synced to the export route draft!
    if (!m_isExportMode) {
        QSet<QString> hlSegs;
        QSet<QString> hlStations;
        for (const QString& sid : target->segmentIds) {
            if (m_model.segments.contains(sid)) {
                hlSegs.insert(sid);
                hlStations.insert(m_model.segments[sid].fromNodeId);
                hlStations.insert(m_model.segments[sid].toNodeId);
            }
        }
        for (const QString& nid : target->nodeIds) {
            hlStations.insert(nid);
        }
        m_mapCanvas->setHighlightedSegments(hlSegs);
        m_mapCanvas->setHighlightedStations(hlStations);
    }
}

void ProfilerTab::onCorridorTabClicked(QListWidgetItem* item) {
    if (m_isBuildingCorridor || !item) return;
    const QString clickedId = item->data(Qt::UserRole).toString();

    if (m_isExportMode) {
        // In export mode, clicking a corridor tab switches the station table to that corridor
        // (supports cross-corridor transfer without toggling off!)
        m_activeCorridorId = clickedId;
        refreshCorridorTabs();
        applyActiveCorridorHighlight();
        return;
    }

    if (m_activeCorridorId == clickedId) {
        m_activeCorridorId.clear();
    } else {
        m_activeCorridorId = clickedId;
    }

    refreshCorridorTabs();
    applyActiveCorridorHighlight();
}

void ProfilerTab::onDeleteSelectedCorridor() {
    if (m_activeCorridorId.isEmpty() || m_isExportMode) return;
    for (int i = 0; i < m_model.corridors.size(); ++i) {
        if (m_model.corridors[i].id == m_activeCorridorId) {
            const QString name = m_model.corridors.at(i).name;
            if (QMessageBox::question(this, tpft::i18n::tr("确认删除全局线路", "Confirm Delete Global Corridor"),
                    tpft::i18n::tr("确定删除全局线路「%1」吗？不会删除底层物理路段和标尺数据。",
                                   "Delete Global Corridor \"%1\"? Underlying physical segments and ruler data will not be deleted.").arg(name),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return;
            if (!snapshotBeforeChange(tpft::i18n::tr("删全局线路前_%1", "BeforeDelCorridor_%1").arg(name))) return;
            m_model.corridors.removeAt(i);
            break;
        }
    }
    m_activeCorridorId.clear();
    persistModel();
    refreshCorridorTabs();
    applyActiveCorridorHighlight();
}

}  // namespace tpft
