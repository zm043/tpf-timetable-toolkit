#include "ui/door_anim_tab.h"

#include "core/i18n.h"
#include "data/save_loader.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <vector>

namespace tpft {

namespace {

enum DoorAnimColumn : int {
    VehicleColumn = 0,
    OpenColumn,
    CloseColumn,
    TotalColumn,
    SourceColumn,
    DoorAnimColumnCount
};

class DoorDurationItem final : public QTableWidgetItem {
public:
    explicit DoorDurationItem(double seconds)
        : QTableWidgetItem(QString::number(seconds, 'f', 1)) {
        setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }

    bool operator<(const QTableWidgetItem& other) const override {
        return text().toDouble() < other.text().toDouble();
    }
};

struct MeasuredDoorTimes {
    bool valid = false;
    double doorOpenSec = 0.0;
    double doorCloseSec = 0.0;
    double peakSpeedKmh = 0.0;
    int stopSamples = 0;
};

MeasuredDoorTimes measureTrackDoorAnimations(const RecordedTrack& track) {
    MeasuredDoorTimes res;
    const auto& pts = track.points;
    if (pts.size() < 4) return res;

    for (const auto& p : pts) {
        res.peakSpeedKmh = std::max(res.peakSpeedKmh, p.speedMs * 3.6);
    }

    std::vector<double> openDurs;
    std::vector<double> closeDurs;

    int i = 0;
    while (i < pts.size()) {
        if (pts[i].state != 2) {
            ++i;
            continue;
        }
        int j = i;
        while (j < pts.size() && pts[j].state == 2) ++j;
        const int stopStart = i;
        const int stopEnd = j - 1;  // last AT_TERMINAL frame
        const bool hadArrival = (stopStart > 0 && pts[stopStart - 1].state == 1);
        const bool hadDeparture = (j < pts.size() && pts[j].state == 1);

        // Check if any frame during this AT_TERMINAL block had boarding/alighting or Timetables hold.
        bool stopDoorDirty = false;
        for (int k = stopStart; k <= stopEnd; ++k) {
            if (pts[k].doorDirty) {
                stopDoorDirty = true;
                break;
            }
        }

        // Find doorsOpen true -> false inside this AT_TERMINAL block
        int doorCloseIdx = -1;
        for (int k = stopStart + 1; k <= std::min(static_cast<int>(pts.size()) - 1, stopEnd + 1); ++k) {
            if (pts[k - 1].doorsOpen && !pts[k].doorsOpen) {
                doorCloseIdx = k;
                break;
            }
        }

        if (doorCloseIdx >= 0) {
            if (hadArrival && !stopDoorDirty) {
                const double od = pts[doorCloseIdx].timeSec - pts[stopStart].timeSec;
                if (od > 0.1 && od < 60.0) openDurs.push_back(od);
            }
            if (hadDeparture) {
                const double cd = pts[j].timeSec - pts[doorCloseIdx].timeSec;
                if (cd >= 0.0 && cd < 60.0) closeDurs.push_back(cd);
            }
            ++res.stopSamples;
        } else if (hadArrival && hadDeparture && !stopDoorDirty) {
            // Vehicle had 0s doorClose or doorsOpen wasn't flagged; total AT_TERMINAL time = open+close
            const double tot = pts[j].timeSec - pts[stopStart].timeSec;
            if (tot >= 0.0 && tot < 60.0) {
                openDurs.push_back(tot);
                closeDurs.push_back(0.0);
                ++res.stopSamples;
            }
        }
        i = j;
    }

    if (!openDurs.empty()) {
        std::sort(openDurs.begin(), openDurs.end());
        // Pure door-open animation is the lower bound (passenger boarding only inflates it).
        res.doorOpenSec = openDurs.front();
        res.valid = true;
    }
    if (!closeDurs.empty()) {
        std::sort(closeDurs.begin(), closeDurs.end());
        res.doorCloseSec = closeDurs[closeDurs.size() / 2];
        res.valid = true;
    }
    return res;
}

int findMatchingDoorEntry(const QVector<DoorAnimEntry>& entries, const QString& rawSourceName) {
    const QString key = rawSourceName.trimmed();
    if (key.isEmpty()) return -1;
    // 1. Primary match: preserved original sourceVehicleName (survives user renames!)
    for (int i = 0; i < entries.size(); ++i) {
        if (!entries[i].sourceVehicleName.trimmed().isEmpty() &&
            entries[i].sourceVehicleName.trimmed() == key) {
            return i;
        }
    }
    // 2. Fallback match: display vehicleName (for legacy entries or manual entries)
    for (int i = 0; i < entries.size(); ++i) {
        if (entries[i].vehicleName.trimmed() == key) {
            return i;
        }
    }
    return -1;
}

}  // namespace

DoorAnimTab::DoorAnimTab(const ProjectConfig& config,
                         const QJsonObject* preloadedRoot,
                         QWidget* parent)
    : QWidget(parent), m_config(config) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 14);
    root->setSpacing(12);

    // Top instruction banner
    auto* guideFrame = new QFrame(this);
    guideFrame->setObjectName(QStringLiteral("doorAnimGuideFrame"));
    guideFrame->setStyleSheet(QStringLiteral(
        "QFrame { background: #F0F9FF; border: 1px solid #BAE6FD; border-radius: 6px; }"));
    auto* guideLayout = new QVBoxLayout(guideFrame);
    guideLayout->setContentsMargins(14, 10, 14, 10);
    guideLayout->setSpacing(4);

    auto* guideTitle = new QLabel(
        tpft::i18n::tr("车型开关门动画批量测定指南",
                       "Door Animation Library - Batch Measurement Guide"),
        guideFrame);
    guideTitle->setStyleSheet(QStringLiteral("color: #0369A1; font-weight: bold; font-size: 13px; border: none;"));

    auto* guideText = new QLabel(
        tpft::i18n::tr(
            "1. 建议在游戏内建一条超短站间距（如 300 ~ 500 m）的测试线，在车库里买好全部待测车型；\n"
            "2. 在 Mod 中勾选该测试线并点「开始录制」，依次让每辆车跑完一次完整的「1 站起步 → 2 站停稳」（或往返一次），卖掉车再换下一辆；\n"
            "3. 全部测完点「停止录制」并保存游戏，回到这里点击下方「采集车型动画（存档 + 项目标尺）」，即可一次性列出全部车型的开门与关门动画时长；\n"
            "4. 在「标尺测算 → 导出车次时刻表」生成车次时，可直接从本列表选择任意车型（或手动输入起停动画时长），所有修改自动保存。",
            "1. Create a test line in the game with very short distances between stops (e.g. 300-500 m). "
            "Buy all the vehicles you want to test at the depot.\n"
            "2. Select the test line in the mod and click \"Start Recording\". Run each vehicle from departure "
            "at Stop 1 to a complete stop at Stop 2 (or make one round trip). Sell it before testing the next vehicle.\n"
            "3. Once all tests are complete, click \"Stop Recording\" and save the game. Return here and click "
            "\"Collect Vehicle Animations (Save Game + Project Rulers)\" below to list the Door Open and Door Close "
            "animation durations for all vehicle types.\n"
            "4. When generating services under \"Ruler Calculation → Export Service Timetable\", select any vehicle "
            "type from this list or enter the animation durations manually. All changes are saved automatically."),
        guideFrame);
    guideText->setWordWrap(true);
    guideText->setStyleSheet(QStringLiteral("color: #334155; font-size: 12px; border: none;"));

    guideLayout->addWidget(guideTitle);
    guideLayout->addWidget(guideText);
    root->addWidget(guideFrame);

    // Action toolbar
    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(8);

    auto* scanBtn = new QPushButton(
        tpft::i18n::tr("采集车型动画（存档 + 项目标尺）",
                       "Collect Vehicle Animations (Save Game + Project Rulers)"),
        this);
    scanBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #2563EB; color: white; font-weight: bold; padding: 6px 14px; border-radius: 4px; }"
        "QPushButton:hover { background: #1D4ED8; }"));
    auto* addBtn = new QPushButton(
        tpft::i18n::tr("＋ 手动添加车型", "+ Add Vehicle Type Manually"), this);
    auto* delBtn = new QPushButton(
        tpft::i18n::tr("删除选中", "Delete Selected"), this);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));

    btnRow->addWidget(scanBtn);
    btnRow->addWidget(addBtn);
    btnRow->addWidget(delBtn);
    btnRow->addSpacing(12);
    btnRow->addWidget(m_statusLabel, 1);
    root->addLayout(btnRow);

    // The source vehicle name remains exclusively in the project model.
    m_table = new QTableWidget(0, DoorAnimColumnCount, this);
    m_table->setHorizontalHeaderLabels({
        tpft::i18n::tr("车型", "Vehicle Type"),
        tpft::i18n::tr("开门时长 (秒)", "Door Open (s)"),
        tpft::i18n::tr("关门时长 (秒)", "Door Close (s)"),
        tpft::i18n::tr("合计 (秒)", "Total (s)"),
        tpft::i18n::tr("来源", "Source"),
    });
    const QString editHint = tpft::i18n::tr(
        "可双击修改车型名或开关门秒数",
        "Double-click to edit the vehicle type name or Door Open/Close durations in seconds.");
    for (int col = 0; col < DoorAnimColumnCount; ++col) {
        m_table->horizontalHeaderItem(col)->setToolTip(editHint);
    }
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setSectionResizeMode(VehicleColumn, QHeaderView::Stretch);
    for (int col = OpenColumn; col < DoorAnimColumnCount; ++col) {
        m_table->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    }
    m_table->horizontalHeader()->setSortIndicator(VehicleColumn, Qt::AscendingOrder);
    m_table->setSortingEnabled(true);
    root->addWidget(m_table, 1);

    connect(scanBtn, &QPushButton::clicked, this, &DoorAnimTab::onScanFromSaveClicked);
    connect(addBtn, &QPushButton::clicked, this, &DoorAnimTab::onAddManualClicked);
    connect(delBtn, &QPushButton::clicked, this, &DoorAnimTab::onDeleteSelectedClicked);
    connect(m_table, &QTableWidget::itemChanged, this, &DoorAnimTab::onTableItemChanged);

    loadLibrary(preloadedRoot);
}

void DoorAnimTab::loadLibrary(const QJsonObject* preloadedRoot) {
    if (preloadedRoot && !preloadedRoot->isEmpty()) {
        m_entries.clear();
        const QJsonArray arr = preloadedRoot->value(QStringLiteral("doorAnimLibrary")).toArray();
        for (const QJsonValue& v : arr) {
            const QJsonObject o = v.toObject();
            DoorAnimEntry e;
            e.vehicleName = o.value(QStringLiteral("vehicleName")).toString();
            if (e.vehicleName.isEmpty()) continue;
            e.sourceVehicleName = o.value(QStringLiteral("sourceVehicleName")).toString().trimmed();
            e.peakSpeedKmh = o.value(QStringLiteral("peakSpeedKmh")).toDouble(0.0);
            e.doorOpenSec = o.value(QStringLiteral("doorOpenSec")).toDouble(0.0);
            e.doorCloseSec = o.value(QStringLiteral("doorCloseSec")).toDouble(0.0);
            e.isManual = o.value(QStringLiteral("isManual")).toBool(false);
            if (e.sourceVehicleName.isEmpty() && !e.isManual) {
                e.sourceVehicleName = e.vehicleName;
            }
            m_entries.push_back(e);
        }
    } else {
        m_entries = ProfilerModel::loadDoorAnimLibrary(m_config.projectFilePath);
    }
    refreshTable();
}

void DoorAnimTab::persistLibrary() {
    ProfilerModel::saveDoorAnimLibrary(m_config.projectFilePath, m_entries);
}

void DoorAnimTab::refreshTable() {
    m_updatingTable = true;
    const QSignalBlocker blocker(m_table);
    const bool sortingEnabled = m_table->isSortingEnabled();
    const int entryCount = static_cast<int>(m_entries.size());

    m_table->setSortingEnabled(false);
    m_table->clearContents();
    m_table->setRowCount(entryCount);

    for (int i = 0; i < entryCount; ++i) {
        const auto& e = m_entries[i];

        auto* nameItem = new QTableWidgetItem(e.vehicleName);
        auto* openItem = new DoorDurationItem(e.doorOpenSec);
        auto* closeItem = new DoorDurationItem(e.doorCloseSec);
        auto* sumItem = new DoorDurationItem(e.doorOpenSec + e.doorCloseSec);
        sumItem->setFlags(sumItem->flags() & ~Qt::ItemIsEditable);

        auto* srcItem = new QTableWidgetItem(
            e.isManual ? tpft::i18n::tr("手动", "Manual")
                       : tpft::i18n::tr("实测", "Measured"));
        srcItem->setFlags(srcItem->flags() & ~Qt::ItemIsEditable);
        srcItem->setTextAlignment(Qt::AlignCenter);

        m_table->setItem(i, VehicleColumn, nameItem);
        m_table->setItem(i, OpenColumn, openItem);
        m_table->setItem(i, CloseColumn, closeItem);
        m_table->setItem(i, TotalColumn, sumItem);
        m_table->setItem(i, SourceColumn, srcItem);

        // Sorting changes visual rows independently of the model order.
        for (int col = 0; col < DoorAnimColumnCount; ++col) {
            m_table->item(i, col)->setData(Qt::UserRole, i);
        }
    }

    m_table->setSortingEnabled(sortingEnabled);

    // Keep guide expanded by default so users can always see collection steps unless manually collapsed.

    m_statusLabel->setText(
        tpft::i18n::tr("已收录 %1 款车型", "Vehicle types in library: %1").arg(entryCount));
    m_updatingTable = false;
}

void DoorAnimTab::reloadFromProject() {
    loadLibrary(nullptr);
}

bool DoorAnimTab::collectDoorAnimsFromTracks(const QString& projectFilePath,
                                             const QVector<RecordedTrack>& tracks,
                                             int* outAdded,
                                             int* outUpdated,
                                             int* outSkippedExisting) {
    if (outAdded) *outAdded = 0;
    if (outUpdated) *outUpdated = 0;
    if (outSkippedExisting) *outSkippedExisting = 0;
    if (projectFilePath.isEmpty() || tracks.isEmpty()) return true;

    QVector<DoorAnimEntry> entries = ProfilerModel::loadDoorAnimLibrary(projectFilePath);
    int addedCount = 0;
    int updatedCount = 0;
    int skippedCount = 0;

    for (const RecordedTrack& track : tracks) {
        const MeasuredDoorTimes mt = measureTrackDoorAnimations(track);
        if (!mt.valid) continue;

        const QString rawName = !track.firstCoachName.trimmed().isEmpty()
            ? track.firstCoachName.trimmed()
            : (!track.vehicleName.trimmed().isEmpty() ? track.vehicleName.trimmed() : track.vehicleId.trimmed());
        if (rawName.isEmpty()) continue;

        const int existingIdx = findMatchingDoorEntry(entries, rawName);
        if (existingIdx >= 0) {
            if (entries[existingIdx].sourceVehicleName.trimmed().isEmpty()) {
                entries[existingIdx].sourceVehicleName = rawName;
            }
            if (entries[existingIdx].isManual) {
                ++skippedCount;
                continue;
            }
            if (mt.doorOpenSec > 0.1) {
                entries[existingIdx].doorOpenSec = (entries[existingIdx].doorOpenSec > 0.1)
                    ? std::min(entries[existingIdx].doorOpenSec, mt.doorOpenSec)
                    : mt.doorOpenSec;
            }
            if (mt.doorCloseSec > 0.1) {
                entries[existingIdx].doorCloseSec = mt.doorCloseSec;
            }
            entries[existingIdx].peakSpeedKmh = std::max(entries[existingIdx].peakSpeedKmh, mt.peakSpeedKmh);
            ++updatedCount;
        } else {
            DoorAnimEntry e;
            e.vehicleName = rawName;
            e.sourceVehicleName = rawName;
            e.peakSpeedKmh = mt.peakSpeedKmh;
            e.doorOpenSec = mt.doorOpenSec;
            e.doorCloseSec = mt.doorCloseSec;
            e.isManual = false;
            entries.push_back(e);
            ++addedCount;
        }
    }

    if (outAdded) *outAdded = addedCount;
    if (outUpdated) *outUpdated = updatedCount;
    if (outSkippedExisting) *outSkippedExisting = skippedCount;
    if (addedCount == 0 && updatedCount == 0) return true;

    return ProfilerModel::saveDoorAnimLibrary(projectFilePath, entries);
}

bool DoorAnimTab::collectDoorAnimsFromProjectRulers(const QString& projectFilePath,
                                                   int* outAdded,
                                                   int* outUpdated,
                                                   int* outSkippedExisting) {
    if (outAdded) *outAdded = 0;
    if (outUpdated) *outUpdated = 0;
    if (outSkippedExisting) *outSkippedExisting = 0;
    if (projectFilePath.isEmpty()) return true;

    ProfilerModel model;
    if (!ProfilerModel::loadFromProjectFile(projectFilePath, &model)) {
        return true;
    }

    QVector<DoorAnimEntry> entries = ProfilerModel::loadDoorAnimLibrary(projectFilePath);
    int addedCount = 0;
    int updatedCount = 0;
    int skippedCount = 0;

    for (const RulerProfile& r : model.rulers) {
        if (r.measuredDoorOpenSec <= 0.05 && r.measuredDoorCloseSec <= 0.05) continue;
        const QString rawName = !r.coachHint.trimmed().isEmpty()
            ? r.coachHint.trimmed()
            : r.name.trimmed();
        if (rawName.isEmpty()) continue;

        const int existingIdx = findMatchingDoorEntry(entries, rawName);
        if (existingIdx >= 0) {
            if (entries[existingIdx].sourceVehicleName.trimmed().isEmpty()) {
                entries[existingIdx].sourceVehicleName = rawName;
            }
            if (entries[existingIdx].isManual ||
                entries[existingIdx].doorOpenSec > 0.05 ||
                entries[existingIdx].doorCloseSec > 0.05) {
                ++skippedCount;
                continue;
            }
            entries[existingIdx].doorOpenSec = r.measuredDoorOpenSec;
            entries[existingIdx].doorCloseSec = r.measuredDoorCloseSec;
            entries[existingIdx].peakSpeedKmh =
                std::max(entries[existingIdx].peakSpeedKmh, static_cast<double>(r.speedTierKmh));
            ++updatedCount;
        } else {
            DoorAnimEntry e;
            e.vehicleName = rawName;
            e.sourceVehicleName = rawName;
            e.peakSpeedKmh = static_cast<double>(r.speedTierKmh);
            e.doorOpenSec = r.measuredDoorOpenSec;
            e.doorCloseSec = r.measuredDoorCloseSec;
            e.isManual = false;
            entries.push_back(e);
            ++addedCount;
        }
    }

    if (outAdded) *outAdded = addedCount;
    if (outUpdated) *outUpdated = updatedCount;
    if (outSkippedExisting) *outSkippedExisting = skippedCount;
    if (addedCount == 0 && updatedCount == 0) return true;

    return ProfilerModel::saveDoorAnimLibrary(projectFilePath, entries);
}

void DoorAnimTab::onScanFromSaveClicked() {
    int luaAdded = 0, luaUpdated = 0, luaSkipped = 0;
    int tpftAdded = 0, tpftUpdated = 0, tpftSkipped = 0;
    bool luaHadTracks = false;
    QString luaWarn;

    if (!m_config.saveFilePath.isEmpty()) {
        const SaveMapData saveData = loadSaveMapData(m_config.saveFilePath);
        if (!saveData.ok) {
            luaWarn = saveData.errorMessage;
        } else if (!saveData.tracks.isEmpty()) {
            luaHadTracks = true;
            if (!collectDoorAnimsFromTracks(
                    m_config.projectFilePath, saveData.tracks, &luaAdded, &luaUpdated, &luaSkipped)) {
                QMessageBox::warning(
                    this, tpft::i18n::tr("保存失败", "Save Failed"),
                    tpft::i18n::tr("写入项目文件 (.tpft) 中的开关门动画库失败。",
                                   "Failed to save the Door Animation Library to the project file (.tpft)."));
                return;
            }
        }
    }

    if (!collectDoorAnimsFromProjectRulers(
            m_config.projectFilePath, &tpftAdded, &tpftUpdated, &tpftSkipped)) {
        QMessageBox::warning(
            this, tpft::i18n::tr("保存失败", "Save Failed"),
            tpft::i18n::tr("从项目标尺同步写入开关门动画库失败。",
                           "Failed to sync the Door Animation Library with the project rulers."));
        return;
    }

    loadLibrary(nullptr);

    const int totalAdded = luaAdded + tpftAdded;
    const int totalUpdated = luaUpdated + tpftUpdated;
    const int totalSkipped = luaSkipped + tpftSkipped;

    if (totalAdded == 0 && totalUpdated == 0 && totalSkipped == 0) {
        QString msg = tpft::i18n::tr(
            "已同时扫描关联存档 (.sav.lua) 与项目标尺 (.tpft)，未检测到包含完整停站起停开关门过程的新车型。",
            "The linked save game (.sav.lua) and project rulers (.tpft) were scanned. "
            "No new vehicle types with a complete arrival, Door Open/Close and departure sequence were found.");
        if (!luaWarn.isEmpty()) {
            msg += tpft::i18n::tr("\n\n（存档读取提示：%1）",
                                  "\n\n(Save game read warning: %1)").arg(luaWarn);
        } else if (!luaHadTracks) {
            msg += tpft::i18n::tr(
                "\n\n提示：当前存档中暂无录制轨迹缓存，如需测新车型请在游戏内录制后保存。",
                "\n\nTip: The current save game contains no cached recordings. "
                "To measure new vehicle types, record their runs in the game and save the game.");
        }
        QMessageBox::information(
            this, tpft::i18n::tr("未发现新车型开关门数据", "No New Door Animation Data Found"), msg);
        return;
    }

    QString summary = tpft::i18n::tr(
        "已完成双源扫描（关联存档 .sav.lua + 项目标尺 .tpft），并按原始车型名自动去重（改名记录已保留）：\n\n"
        "• 新增未导入车型：%1 款（存档 %2 款，项目标尺 %3 款）\n"
        "• 更新已有实测车型：%4 款\n"
        "• 跳过已收录/手动微调车型：%5 款",
        "Scan complete for the linked save game (.sav.lua) and project rulers (.tpft). "
        "Duplicates were removed using original vehicle type names. Custom names were preserved.\n\n"
        "• New vehicle types added: %1 (save game: %2, project rulers: %3)\n"
        "• Existing measured vehicle types updated: %4\n"
        "• Existing or manually adjusted vehicle types skipped: %5")
        .arg(totalAdded)
        .arg(luaAdded)
        .arg(tpftAdded)
        .arg(totalUpdated)
        .arg(totalSkipped);
    if (!luaWarn.isEmpty()) {
        summary += tpft::i18n::tr(
            "\n\n（注：存档读取提示：%1；已从 .tpft 项目标尺完成扫描）",
            "\n\n(Save game read warning: %1. The project ruler scan (.tpft) completed successfully.)")
            .arg(luaWarn);
    }
    QMessageBox::information(this, tpft::i18n::tr("采集完成", "Collection Complete"), summary);
}

void DoorAnimTab::onAddManualClicked() {
    QDialog dlg(this);
    dlg.setWindowTitle(
        tpft::i18n::tr("手动添加车型开关门动画", "Add Vehicle Door Animations Manually"));
    dlg.setMinimumWidth(360);

    auto* layout = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* nameEdit = new QLineEdit(&dlg);
    nameEdit->setPlaceholderText(
        tpft::i18n::tr("例如：CR400AF、中国铁路25G", "e.g. CR400AF, China Railways 25G"));

    auto* openSpin = new QDoubleSpinBox(&dlg);
    openSpin->setRange(0.0, 60.0); openSpin->setDecimals(1); openSpin->setSingleStep(0.5);
    openSpin->setSuffix(tpft::i18n::tr(" 秒", " s")); openSpin->setValue(3.0);

    auto* closeSpin = new QDoubleSpinBox(&dlg);
    closeSpin->setRange(0.0, 60.0); closeSpin->setDecimals(1); closeSpin->setSingleStep(0.5);
    closeSpin->setSuffix(tpft::i18n::tr(" 秒", " s")); closeSpin->setValue(10.0);

    form->addRow(tpft::i18n::tr("车型名称：", "Vehicle Type Name:"), nameEdit);
    form->addRow(tpft::i18n::tr("开门动画：", "Door Open Animation:"), openSpin);
    form->addRow(tpft::i18n::tr("关门动画：", "Door Close Animation:"), closeSpin);
    layout->addLayout(form);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    btns->button(QDialogButtonBox::Ok)->setText(tpft::i18n::tr("添加", "Add"));
    btns->button(QDialogButtonBox::Cancel)->setText(tpft::i18n::tr("取消", "Cancel"));
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    layout->addWidget(btns);

    if (dlg.exec() == QDialog::Accepted) {
        const QString name = nameEdit->text().trimmed();
        if (name.isEmpty()) return;
        DoorAnimEntry e;
        e.vehicleName = name;
        e.doorOpenSec = openSpin->value();
        e.doorCloseSec = closeSpin->value();
        e.isManual = true;
        m_entries.push_back(e);
        persistLibrary();
        refreshTable();
    }
}

void DoorAnimTab::onDeleteSelectedClicked() {
    const auto* item = m_table->currentItem();
    if (!item) return;

    bool ok = false;
    const int entryIndex = item->data(Qt::UserRole).toInt(&ok);
    if (!ok || entryIndex < 0 || entryIndex >= m_entries.size()) return;

    m_entries.removeAt(entryIndex);
    persistLibrary();
    refreshTable();
}

void DoorAnimTab::onTableItemChanged(QTableWidgetItem* item) {
    if (m_updatingTable || !item) return;

    bool indexOk = false;
    const int entryIndex = item->data(Qt::UserRole).toInt(&indexOk);
    if (!indexOk || entryIndex < 0 || entryIndex >= m_entries.size()) return;

    const int col = item->column();
    auto& entry = m_entries[entryIndex];
    bool changed = false;

    if (col == VehicleColumn) {
        const QString name = item->text().trimmed();
        if (!name.isEmpty() && name != entry.vehicleName) {
            entry.vehicleName = name;
            changed = true;
        }
    } else if (col == OpenColumn || col == CloseColumn) {
        bool ok = false;
        const double seconds = item->text().toDouble(&ok);
        if (ok && seconds >= 0.0 && seconds <= 60.0) {
            if (col == OpenColumn) {
                entry.doorOpenSec = seconds;
            } else {
                entry.doorCloseSec = seconds;
            }
            entry.isManual = true;
            changed = true;
        }
    } else {
        return;
    }

    if (changed) persistLibrary();
    refreshTable();
}

}  // namespace tpft
