#include "ui/timetable_import_tab.h"
#include "core/i18n.h"
#include "data/save_sync_stamp.h"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressDialog>
#include <QPushButton>
#include <QRadioButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSet>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>

namespace tpft {

namespace {

QString primaryBtnStyle() {
    return QStringLiteral(
        "QPushButton { background-color: #2563EB; color: #FFFFFF; border: 1px solid #1D4ED8; "
        "border-radius: 6px; padding: 6px 18px; font-weight: 600; }"
        "QPushButton:hover { background-color: #1D4ED8; border-color: #1E40AF; }"
        "QPushButton:pressed { background-color: #1E40AF; }"
        "QPushButton:disabled { background-color: #BFDBFE; border-color: #BFDBFE; color: #EFF6FF; }");
}

QString dangerBtnStyle() {
    return QStringLiteral(
        "QPushButton { background-color: #DC2626; color: #FFFFFF; border: 1px solid #B91C1C; "
        "border-radius: 6px; padding: 6px 18px; font-weight: 600; }"
        "QPushButton:hover { background-color: #B91C1C; border-color: #991B1B; }"
        "QPushButton:pressed { background-color: #991B1B; }"
        "QPushButton:disabled { background-color: #FECACA; border-color: #FECACA; color: #FEF2F2; }");
}

QString secondaryBtnStyle() {
    return QStringLiteral(
        "QPushButton { background-color: #FFFFFF; color: #1F2937; border: 1px solid #D1D5DB; "
        "border-radius: 6px; padding: 5px 14px; }"
        "QPushButton:hover { background-color: #F3F4F6; border-color: #9CA3AF; }"
        "QPushButton:pressed { background-color: #E5E7EB; }"
        "QPushButton:disabled { background-color: #F3F4F6; color: #9CA3AF; border-color: #E5E7EB; }");
}

QString pathBoxStyle() {
    return QStringLiteral(
        "QLabel { background-color: #F3F4F6; border: 1px solid #E5E7EB; border-radius: 6px; "
        "padding: 5px 10px; color: #111827; }");
}

QString cardFrameStyle() {
    return QStringLiteral(
        "QFrame#importCard { background-color: #FFFFFF; border: 1px solid #E2E8F0; border-radius: 8px; }");
}

QString bannerStyleForLevel(const QString& level) {
    if (level == QStringLiteral("success")) {
        return QStringLiteral(
            "QLabel { background-color: #F0FDF4; color: #166534; border: 1px solid #86EFAC; "
            "border-radius: 6px; padding: 7px 12px; }");
    }
    if (level == QStringLiteral("warning")) {
        return QStringLiteral(
            "QLabel { background-color: #FFFBEB; color: #92400E; border: 1px solid #FCD34D; "
            "border-radius: 6px; padding: 7px 12px; }");
    }
    if (level == QStringLiteral("danger")) {
        return QStringLiteral(
            "QLabel { background-color: #FEF2F2; color: #991B1B; border: 1px solid #FCA5A5; "
            "border-radius: 6px; padding: 7px 12px; }");
    }
    return QStringLiteral(
        "QLabel { background-color: #F3F4F6; color: #4B5563; border: 1px solid #E5E7EB; "
        "border-radius: 6px; padding: 7px 12px; }");
}

QFrame* makeCard(QWidget* parent, const QString& title, QVBoxLayout** outBodyLayout) {
    auto* frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("importCard"));
    frame->setStyleSheet(cardFrameStyle());

    auto* vbox = new QVBoxLayout(frame);
    vbox->setContentsMargins(18, 14, 18, 16);
    vbox->setSpacing(12);

    auto* heading = new QLabel(title, frame);
    QFont hf = heading->font();
    hf.setPointSizeF(hf.pointSizeF() + 1.0);
    hf.setBold(true);
    heading->setFont(hf);
    heading->setStyleSheet(QStringLiteral("color: #0F172A;"));
    vbox->addWidget(heading);

    auto* div = new QFrame(frame);
    div->setFrameShape(QFrame::HLine);
    div->setStyleSheet(QStringLiteral("color: #E2E8F0; background-color: #E2E8F0; max-height: 1px; border: none;"));
    vbox->addWidget(div);

    if (outBodyLayout) *outBodyLayout = vbox;
    return frame;
}

QLabel* makeRowLabel(const QString& text, QWidget* parent) {
    auto* lbl = new QLabel(text, parent);
    lbl->setMinimumWidth(104);
    lbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    lbl->setStyleSheet(QStringLiteral("color: #334155; font-weight: 500;"));
    return lbl;
}

QString formatStopSeqWithPlatforms(const QVector<PlannedStop>& stops) {
    QStringList items;
    items.reserve(stops.size());
    for (const auto& s : stops) {
        if (s.platform > 0) {
            items << tpft::i18n::tr("%1 [站台 %2]", "%1 [Platform %2]").arg(s.stationName).arg(s.platform);
        } else {
            items << s.stationName;
        }
    }
    return items.join(QStringLiteral(" → "));
}

}  // namespace

// =========================================================================
// StationLineImportDialog（站点 / 线路对照表录入对话框）
// =========================================================================

StationLineImportDialog::StationLineImportDialog(GameVersion gameVersion,
                                                 TimetableImportConfig& cfg,
                                                 QVector<IdNameEntry>& stationTable,
                                                 QVector<IdNameEntry>& lineTable,
                                                 QWidget* parent)
    : QDialog(parent),
      m_gameVersion(gameVersion),
      m_cfg(cfg),
      m_stationTable(stationTable),
      m_lineTable(lineTable) {
    setWindowTitle(tpft::i18n::tr("站点与线路对照表录入", "Station & Line Lookup Tables"));
    setMinimumSize(540, 290);
    setModal(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(14);

    const QString noticeText = (m_gameVersion == GameVersion::TransportFever3)
        ? tpft::i18n::tr(
              "ⓘ 狂热运输 3 模式：将从桥接目录的 tpf3_timetable_bridge_export.lua 读取站点与线路 ID。"
              "请确保游戏已启用 Timetable AutoFill 桥接 Mod 并进入过存档。",
              "ⓘ Transport Fever 3 mode: Station and line IDs will be read from "
              "tpf3_timetable_bridge_export.lua in the bridge directory. "
              "Make sure the Timetable AutoFill bridge mod is enabled and you have loaded the saved game.")
        : tpft::i18n::tr(
              "ⓘ 狂热运输 2 模式：将从当前 .sav.lua 读取配套 Mod 导出的铁路站点与线路数据。"
              "请先在游戏中启用「狂热运输时刻表工具箱配套 Mod」并保存存档。",
              "ⓘ Transport Fever 2 mode: Railway station and line data exported by the companion mod "
              "will be read from the current .sav.lua file. "
              "Enable the Transport Fever Timetable Toolkit companion mod in-game and save your game first.");

    auto* noticeLabel = new QLabel(noticeText, this);
    noticeLabel->setWordWrap(true);
    noticeLabel->setStyleSheet(bannerStyleForLevel(QStringLiteral("muted")));
    root->addWidget(noticeLabel);

    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(12);

    // Row 0: 站点数据
    grid->addWidget(makeRowLabel(tpft::i18n::tr("站点数据", "Station Data"), this), 0, 0);
    m_stationCoverRadio = new QRadioButton(tpft::i18n::tr("覆盖（推荐）", "Overwrite (Recommended)"), this);
    m_stationAddRadio = new QRadioButton(tpft::i18n::tr("仅添加", "Append Only"), this);
    auto* stGroup = new QButtonGroup(this);
    stGroup->addButton(m_stationCoverRadio, 0);
    stGroup->addButton(m_stationAddRadio, 1);
    m_stationCoverRadio->setChecked(!m_cfg.stationAppendMode);
    m_stationAddRadio->setChecked(m_cfg.stationAppendMode);

    auto* stImportBtn = new QPushButton(tpft::i18n::tr("导入站点数据…", "Import Station Data..."), this);
    stImportBtn->setStyleSheet(secondaryBtnStyle());
    stImportBtn->setMinimumHeight(30);

    grid->addWidget(m_stationCoverRadio, 0, 1);
    grid->addWidget(m_stationAddRadio, 0, 2);
    grid->addWidget(stImportBtn, 0, 3);

    // Row 1: 线路数据
    grid->addWidget(makeRowLabel(tpft::i18n::tr("线路数据", "Line Data"), this), 1, 0);
    m_lineCoverRadio = new QRadioButton(tpft::i18n::tr("覆盖（推荐）", "Overwrite (Recommended)"), this);
    m_lineAddRadio = new QRadioButton(tpft::i18n::tr("仅添加", "Append Only"), this);
    auto* lnGroup = new QButtonGroup(this);
    lnGroup->addButton(m_lineCoverRadio, 0);
    lnGroup->addButton(m_lineAddRadio, 1);
    m_lineCoverRadio->setChecked(!m_cfg.lineAppendMode);
    m_lineAddRadio->setChecked(m_cfg.lineAppendMode);

    auto* lnImportBtn = new QPushButton(tpft::i18n::tr("导入线路数据…", "Import Line Data..."), this);
    lnImportBtn->setStyleSheet(secondaryBtnStyle());
    lnImportBtn->setMinimumHeight(30);

    grid->addWidget(m_lineCoverRadio, 1, 1);
    grid->addWidget(m_lineAddRadio, 1, 2);
    grid->addWidget(lnImportBtn, 1, 3);

    // Row 2: 截断选项
    m_truncateCheck = new QCheckBox(
        tpft::i18n::tr("截断 \"%1\" 以后内容", "Line Name Truncation at \"%1\"")
            .arg(QChar::fromLatin1(m_cfg.truncateChar)), this);
    m_truncateCheck->setChecked(m_cfg.truncateLineName);
    m_truncateCheck->setToolTip(
        tpft::i18n::tr("例如 \"G1/2 上海-北京\" 截断后为 \"G1\"，便于与时刻表列表文件匹配",
                       "For example, \"G1/2 Shanghai-Beijing\" is truncated to \"G1\" "
                       "to match entries in the timetable list file."));

    auto* truncCharBtn = new QPushButton(tpft::i18n::tr("自定义截断字符…", "Truncation Char..."), this);
    truncCharBtn->setStyleSheet(secondaryBtnStyle());
    truncCharBtn->setMinimumHeight(30);

    grid->addWidget(m_truncateCheck, 2, 1, 1, 2);
    grid->addWidget(truncCharBtn, 2, 3);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    root->addLayout(grid);

    root->addStretch(1);

    auto* footer = new QHBoxLayout();
    footer->addStretch(1);
    auto* closeBtn = new QPushButton(tpft::i18n::tr("完成", "Done"), this);
    closeBtn->setStyleSheet(primaryBtnStyle());
    closeBtn->setMinimumWidth(96);
    footer->addWidget(closeBtn);
    root->addLayout(footer);

    connect(stGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_cfg.stationAppendMode = (id == 1);
        emit configChanged();
    });
    connect(lnGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_cfg.lineAppendMode = (id == 1);
        emit configChanged();
    });
    connect(m_truncateCheck, &QCheckBox::toggled, this, [this](bool checked) {
        m_cfg.truncateLineName = checked;
        emit configChanged();
    });
    connect(stImportBtn, &QPushButton::clicked, this, &StationLineImportDialog::onImportStations);
    connect(lnImportBtn, &QPushButton::clicked, this, &StationLineImportDialog::onImportLines);
    connect(truncCharBtn, &QPushButton::clicked, this, &StationLineImportDialog::onEditTruncateChar);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

bool StationLineImportDialog::confirmPreviewText(const QString& title,
                                                 const QString& header,
                                                 const QString& body,
                                                 const QString& footer) {
    QDialog dlg(this);
    dlg.setWindowTitle(title);
    dlg.resize(520, 440);

    auto* layout = new QVBoxLayout(&dlg);
    layout->setContentsMargins(18, 16, 18, 16);
    layout->setSpacing(10);

    auto* hLbl = new QLabel(header, &dlg);
    hLbl->setWordWrap(true);
    hLbl->setStyleSheet(QStringLiteral("font-weight: 600; color: #0F172A;"));
    layout->addWidget(hLbl);

    auto* editor = new QPlainTextEdit(&dlg);
    editor->setPlainText(body);
    editor->setReadOnly(true);
    layout->addWidget(editor, 1);

    auto* fLbl = new QLabel(footer, &dlg);
    fLbl->setWordWrap(true);
    fLbl->setStyleSheet(QStringLiteral("color: #475569;"));
    layout->addWidget(fLbl);

    auto* btnRow = new QHBoxLayout();
    btnRow->addStretch(1);
    auto* cancelBtn = new QPushButton(tpft::i18n::tr("取消", "Cancel"), &dlg);
    cancelBtn->setStyleSheet(secondaryBtnStyle());
    auto* okBtn = new QPushButton(tpft::i18n::tr("确认写入对照表", "Confirm and Save Lookup Table"), &dlg);
    okBtn->setStyleSheet(primaryBtnStyle());
    okBtn->setDefault(true);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(okBtn);
    layout->addLayout(btnRow);

    connect(cancelBtn, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    return dlg.exec() == QDialog::Accepted;
}

void StationLineImportDialog::onImportStations() {
    GameExportSnapshot snap;
    QString err;
    const bool ok = (m_gameVersion == GameVersion::TransportFever3)
        ? readTpf3GameExport(tpf3BridgeFilePath(m_cfg.tpf3BridgeDir, QStringLiteral("export")), &snap, &err)
        : readTpf2GameExport(m_cfg.tpf2SavePath, &snap, &err);
    if (!ok) {
        QMessageBox::warning(this, tpft::i18n::tr("读取失败", "Read Failed"), err);
        return;
    }
    if (snap.stations.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("无站点数据", "No Station Data"),
                             tpft::i18n::tr("从游戏数据（%1）中读取到的站点列表为空。",
                                            "The station list read from the game data (%1) is empty.")
                                 .arg(snap.sourceLabel));
        return;
    }

    QVector<IdNameEntry> fetched = snap.stations;
    std::stable_sort(fetched.begin(), fetched.end(), [](const IdNameEntry& a, const IdNameEntry& b) {
        const int ra = stationEndingRank(a.name);
        const int rb = stationEndingRank(b.name);
        if (ra != rb) return ra < rb;
        return a.name < b.name;
    });

    QVector<IdNameEntry> finalRows;
    const QString outPath = stationLookupPath(m_gameVersion, m_cfg);
    if (!m_cfg.stationAppendMode) {
        finalRows = fetched;
    } else {
        readIdNameXlsx(outPath, &finalRows, nullptr);
        QSet<int> existingIds;
        for (const auto& r : finalRows) existingIds.insert(r.id);
        for (const auto& r : fetched) {
            if (!existingIds.contains(r.id)) {
                existingIds.insert(r.id);
                finalRows.push_back(r);
            }
        }
    }

    QString body;
    const QStringList dups = findDuplicateNames(finalRows);
    if (!dups.isEmpty()) {
        body += tpft::i18n::tr(
                    "【注意】以下站点存在重名，可先写入对照表，但导入时刻表时重名站点会报错：\n%1\n\n",
                    "Warning: The following station names are duplicated. You can save the lookup table, "
                    "but duplicate station names will cause errors during timetable import:\n%1\n\n")
                    .arg(dups.join(tpft::i18n::tr("、", ", ")));
    }
    for (const auto& e : fetched) {
        body += QStringLiteral("%1: %2\n").arg(e.name).arg(e.id);
    }

    const QString header = tpft::i18n::tr("从 %1 共读取到 %2 个站点：", "Stations read from %1: %2")
        .arg(snap.sourceLabel)
        .arg(fetched.size());
    const QString footer = tpft::i18n::tr("写入模式：%1（写入后共 %2 条）→ %3",
                                           "Write mode: %1 (%2 total entries after saving) → %3")
        .arg(m_cfg.stationAppendMode ? tpft::i18n::tr("仅添加", "Append Only")
                                     : tpft::i18n::tr("覆盖", "Overwrite"))
        .arg(finalRows.size())
        .arg(QFileInfo(outPath).fileName());

    if (!confirmPreviewText(tpft::i18n::tr("确认导入站点对照表", "Confirm Station Lookup Table Import"),
                            header, body, footer)) {
        return;
    }

    QString writeErr;
    if (!writeIdNameXlsx(outPath, finalRows, &writeErr)) {
        QMessageBox::critical(this, tpft::i18n::tr("写入失败", "Write Failed"), writeErr);
        return;
    }

    m_stationTable = std::move(finalRows);
    if (m_gameVersion == GameVersion::TransportFever2) {
        stampSaveStationsLinesSynced(m_cfg.tpf2SavePath, true, false);
    }
    emit lookupDataUpdated();
    QMessageBox::information(
        this, tpft::i18n::tr("导入成功", "Import Successful"),
        tpft::i18n::tr(
            "站点对照表已成功写入：\n%1\n\n已为存档中的站点缓存写入同步标记（站线缓存体积轻量，默认保留供时刻表实时校验；游戏内重新刷新将自动覆盖）。",
            "Station lookup table saved successfully:\n%1\n\n"
            "The station cache in the saved game has been marked as synchronized. "
            "The lightweight station and line caches are retained by default for real-time timetable "
            "validation and are automatically overwritten when refreshed in-game.")
            .arg(QDir::toNativeSeparators(outPath)));
}

void StationLineImportDialog::onImportLines() {
    GameExportSnapshot snap;
    QString err;
    const bool ok = (m_gameVersion == GameVersion::TransportFever3)
        ? readTpf3GameExport(tpf3BridgeFilePath(m_cfg.tpf3BridgeDir, QStringLiteral("export")), &snap, &err)
        : readTpf2GameExport(m_cfg.tpf2SavePath, &snap, &err);
    if (!ok) {
        QMessageBox::warning(this, tpft::i18n::tr("读取失败", "Read Failed"), err);
        return;
    }
    if (snap.lines.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("无线路数据", "No Line Data"),
                             tpft::i18n::tr("从游戏数据（%1）中读取到的线路列表为空。",
                                            "The line list read from the game data (%1) is empty.")
                                 .arg(snap.sourceLabel));
        return;
    }

    struct TaggedLine {
        IdNameEntry entry;
        bool wasTruncated = false;
    };
    QVector<TaggedLine> processed;
    processed.reserve(snap.lines.size());
    for (auto entry : snap.lines) {
        const bool trunc = m_cfg.truncateLineName && truncateLineNameByChar(entry.name, m_cfg.truncateChar);
        processed.push_back(TaggedLine{std::move(entry), trunc});
    }
    std::stable_sort(processed.begin(), processed.end(), [](const TaggedLine& a, const TaggedLine& b) {
        if (a.wasTruncated != b.wasTruncated) return a.wasTruncated > b.wasTruncated;
        return a.entry.name < b.entry.name;
    });

    const QString outPath = lineLookupPath(m_gameVersion, m_cfg);
    QVector<IdNameEntry> finalRows;
    if (m_cfg.lineAppendMode) {
        readIdNameXlsx(outPath, &finalRows, nullptr);
    }
    QSet<int> existingIds;
    for (const auto& r : finalRows) existingIds.insert(r.id);

    QString body;
    for (const auto& tl : processed) {
        body += QStringLiteral("%1: %2\n").arg(tl.entry.name).arg(tl.entry.id);
        if (!existingIds.contains(tl.entry.id)) {
            existingIds.insert(tl.entry.id);
            finalRows.push_back(tl.entry);
        }
    }

    const QStringList dups = findDuplicateNames(finalRows);
    if (!dups.isEmpty()) {
        body.prepend(tpft::i18n::tr(
                         "【注意】以下线路存在重名，可先写入对照表，但导入时重名线路会报错：\n%1\n\n",
                         "Warning: The following line names are duplicated. You can save the lookup table, "
                         "but duplicate line names will cause errors during timetable import:\n%1\n\n")
                         .arg(dups.join(tpft::i18n::tr("、", ", "))));
    }

    const QString header = tpft::i18n::tr("从 %1 共读取到 %2 条线路（%3）：", "Lines read from %1: %2 (%3)")
        .arg(snap.sourceLabel)
        .arg(processed.size())
        .arg(m_cfg.truncateLineName
                 ? tpft::i18n::tr("已按 \"%1\" 截断", "Truncated at \"%1\"")
                       .arg(QChar::fromLatin1(m_cfg.truncateChar))
                 : tpft::i18n::tr("未截断", "No Truncation"));
    const QString footer = tpft::i18n::tr("写入模式：%1（写入后共 %2 条）→ %3",
                                           "Write mode: %1 (%2 total entries after saving) → %3")
        .arg(m_cfg.lineAppendMode ? tpft::i18n::tr("仅添加", "Append Only")
                                  : tpft::i18n::tr("覆盖", "Overwrite"))
        .arg(finalRows.size())
        .arg(QFileInfo(outPath).fileName());

    if (!confirmPreviewText(tpft::i18n::tr("确认导入线路对照表", "Confirm Line Lookup Table Import"),
                            header, body, footer)) {
        return;
    }

    QString writeErr;
    if (!writeIdNameXlsx(outPath, finalRows, &writeErr)) {
        QMessageBox::critical(this, tpft::i18n::tr("写入失败", "Write Failed"), writeErr);
        return;
    }

    m_lineTable = std::move(finalRows);
    if (m_gameVersion == GameVersion::TransportFever2) {
        stampSaveStationsLinesSynced(m_cfg.tpf2SavePath, false, true);
    }
    emit lookupDataUpdated();
    QMessageBox::information(
        this, tpft::i18n::tr("导入成功", "Import Successful"),
        tpft::i18n::tr(
            "线路对照表已成功写入：\n%1\n\n已为存档中的线路缓存写入同步标记（站线缓存体积轻量，默认保留供时刻表实时校验；游戏内重新刷新将自动覆盖）。",
            "Line lookup table saved successfully:\n%1\n\n"
            "The line cache in the saved game has been marked as synchronized. "
            "The lightweight station and line caches are retained by default for real-time timetable "
            "validation and are automatically overwritten when refreshed in-game.")
            .arg(QDir::toNativeSeparators(outPath)));
}

void StationLineImportDialog::onEditTruncateChar() {
    while (true) {
        bool ok = false;
        const QString input = QInputDialog::getText(
            this,
            tpft::i18n::tr("自定义截断字符", "Custom Truncation Character"),
            tpft::i18n::tr(
                "输入单个 ASCII 字符（默认 /，允许空格）：\n"
                "例如 \"G1/2 上海-北京\" 会被截断为 \"G1\" 用于列表匹配，\n"
                "被截断的线路在对照表中会排在上方。",
                "Enter a single ASCII character (default: /; spaces allowed):\n"
                "For example, \"G1/2 Shanghai-Beijing\" is truncated to \"G1\" for list matching.\n"
                "Lines with truncated names appear at the top of the lookup table."),
            QLineEdit::Normal,
            QString(QChar::fromLatin1(m_cfg.truncateChar)),
            &ok);
        if (!ok) return;

        if (input.length() != 1) {
            QMessageBox::warning(this, tpft::i18n::tr("输入无效", "Invalid Input"),
                                 input.isEmpty()
                                     ? tpft::i18n::tr("输入不能为空。", "Input cannot be empty.")
                                     : tpft::i18n::tr("只能输入 1 个字符。", "Enter exactly one character."));
            continue;
        }
        const QChar qc = input.at(0);
        if (qc.unicode() > 127) {
            QMessageBox::warning(this, tpft::i18n::tr("输入无效", "Invalid Input"),
                                 tpft::i18n::tr("'%1' 不是 ASCII 字符（范围 0-127）。",
                                                "'%1' is not an ASCII character (range: 0-127).")
                                     .arg(qc));
            continue;
        }
        const char ch = qc.toLatin1();
        if (ch != ' ' && !std::isprint(static_cast<unsigned char>(ch))) {
            QMessageBox::warning(this, tpft::i18n::tr("输入无效", "Invalid Input"),
                                 tpft::i18n::tr("不允许输入不可见控制字符（如 Tab / 换行符）。",
                                                "Control characters such as tabs and newlines are not allowed."));
            continue;
        }

        m_cfg.truncateChar = ch;
        m_truncateCheck->setText(tpft::i18n::tr("截断 \"%1\" 以后内容", "Line Name Truncation at \"%1\"")
                                     .arg(QChar::fromLatin1(ch)));
        emit configChanged();
        return;
    }
}

// =========================================================================
// TimetableImportReviewDialog（游戏内更改与时刻表写入确认对话框）
// =========================================================================

TimetableImportReviewDialog::TimetableImportReviewDialog(const TimetableImportPlan& plan, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle(tpft::i18n::tr("确认写入游戏内更改与时刻表", "Confirm In-Game Changes & Timetable Import"));
    resize(740, 620);
    setModal(true);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(20, 18, 20, 16);
    root->setSpacing(12);

    auto* titleLbl = new QLabel(
        tpft::i18n::tr("即将对游戏存档/桥接数据执行以下变更，请核对后确认：",
                       "Review and confirm the following changes to the saved game or bridge data:"), this);
    QFont tf = titleLbl->font();
    tf.setPointSizeF(tf.pointSizeF() + 1.5);
    tf.setBold(true);
    titleLbl->setFont(tf);
    titleLbl->setStyleSheet(QStringLiteral("color: #0F172A;"));
    root->addWidget(titleLbl);

    int keepCount = 0;
    int newCount = 0;
    int overwriteCount = 0;
    int platLineCount = 0;
    int totalGroups = 0;
    for (const auto& ln : plan.lines) {
        totalGroups += ln.finalGroupCount;
        if (ln.hasAnyPlatform) ++platLineCount;
        switch (ln.syncAction) {
            case LineSyncAction::KeepExisting: ++keepCount; break;
            case LineSyncAction::CreateNew: ++newCount; break;
            case LineSyncAction::OverwriteExisting: ++overwriteCount; break;
        }
    }

    QString clearDesc;
    switch (plan.clearMode) {
        case 2:
            clearDesc = tpft::i18n::tr("按线路对照表清空后导入",
                                       "Clear timetables for lines in the line lookup table before importing");
            break;
        case 3:
            clearDesc = tpft::i18n::tr("全部清空后导入（清空存档内所有线路时刻表）",
                                       "Clear all before importing (removes all line timetables from the saved game)");
            break;
        default:
            clearDesc = tpft::i18n::tr("仅覆盖（仅更新列表中的线路）",
                                       "Overwrite only (update only the lines in the list)");
            break;
    }

    QString metaText = tpft::i18n::tr("• 游戏版本：%1    |    目标：%2\n"
                                      "• 清空方式：%3",
                                      "• Game version: %1    |    Target: %2\n"
                                      "• Clear mode: %3")
                           .arg(gameVersionToDisplayName(plan.gameVersion),
                                plan.targetDisplayName.isEmpty() ? tpft::i18n::tr("未命名", "Unnamed") : plan.targetDisplayName,
                                clearDesc);
    if (plan.gameVersion == GameVersion::TransportFever3) {
        metaText += tpft::i18n::tr("    |    周期：%1", "    |    Cycle: %1").arg(formatCycleLabelFromSec(plan.tpf3CycleSec));
    }
    metaText += tpft::i18n::tr("\n• 汇总：时刻表写入 %1 条既有线路（合计 %2 组）  ·  待新增线路 %3 条  ·  待覆盖线路 %4 条  ·  含第 5 列站台 %5 条",
                                "\n• Summary: %1 existing lines to receive timetables (%2 groups in total)  ·  %3 lines to add  ·  %4 lines to overwrite  ·  %5 lines with platforms from column 5")
                    .arg(keepCount).arg(totalGroups).arg(newCount).arg(overwriteCount).arg(platLineCount);

    auto* metaBox = new QLabel(metaText, this);
    metaBox->setWordWrap(true);
    metaBox->setStyleSheet(
        QStringLiteral("QLabel { background-color: #F8FAFC; border: 1px solid #CBD5E1; "
                       "border-radius: 6px; padding: 10px 14px; color: #1E293B; }"));
    root->addWidget(metaBox);

    if (plan.clearMode == 3) {
        auto* dangerBanner = new QLabel(
            tpft::i18n::tr("⚠ 高风险操作：当前为「全部清空后导入」，存档中所有线路（包括未在列表中配置的线路）的原时刻表都将被清空！",
                           "⚠ High-risk operation: Clear All Before Import is selected. Existing timetables for ALL lines in the save will be cleared, including lines not configured in the list!"),
            this);
        dangerBanner->setWordWrap(true);
        dangerBanner->setStyleSheet(bannerStyleForLevel(QStringLiteral("danger")));
        root->addWidget(dangerBanner);
    }

    if (plan.anyNearDuplicates) {
        auto* dupBanner = new QLabel(
            tpft::i18n::tr("⚠ 检测到部分线路存在相近或重复车次（所有站点到发时间差均 ≤ 5 秒），确认后仅保留每组第一条。",
                           "⚠ Duplicate or near-duplicate trips were detected on some lines (arrival and departure times differ by ≤ 5 seconds at every stop). Only the first trip in each group will be kept after confirmation."),
            this);
        dupBanner->setWordWrap(true);
        dupBanner->setStyleSheet(bannerStyleForLevel(QStringLiteral("warning")));
        root->addWidget(dupBanner);
    }

    for (const QString& w : plan.warnings) {
        auto* wLbl = new QLabel(QStringLiteral("ⓘ ") + w, this);
        wLbl->setWordWrap(true);
        wLbl->setStyleSheet(bannerStyleForLevel(QStringLiteral("warning")));
        root->addWidget(wLbl);
    }

    // 详细内容区（HTML 格式，清晰分块呈现「游戏内线路变更」与「时刻表写入明细」）
    auto* detailView = new QTextBrowser(this);
    detailView->setOpenExternalLinks(false);
    detailView->setStyleSheet(
        QStringLiteral("QTextBrowser { background-color: #FFFFFF; border: 1px solid #CBD5E1; "
                       "border-radius: 6px; padding: 8px; color: #1E293B; }"));

    QString html;
    html += QStringLiteral(
        "<style>"
        "h3 { margin: 10px 0 6px 0; color: #0F172A; font-size: 13px; }"
        ".card { border: 1px solid #E2E8F0; border-radius: 6px; padding: 8px 10px; margin-bottom: 8px; background: #F8FAFC; }"
        ".card-new { border-left: 4px solid #2563EB; background: #EFF6FF; }"
        ".card-ow { border-left: 4px solid #D97706; background: #FFFBEB; }"
        ".badge { display: inline-block; padding: 1px 6px; border-radius: 4px; font-weight: bold; font-size: 11px; }"
        ".b-new { background: #2563EB; color: #FFFFFF; }"
        ".b-ow { background: #D97706; color: #FFFFFF; }"
        ".b-ok { background: #15803D; color: #FFFFFF; }"
        ".muted { color: #64748B; font-size: 11px; }"
        "</style>");

    // 1. 游戏内线路结构与站台变更区
    const GameLineSyncRequest syncReq = plan.buildLineSyncRequest();
    if (!syncReq.isEmpty()) {
        html += tpft::i18n::tr("<h3>一、游戏内线路与站台变更预览</h3>",
                               "<h3>1. Preview of In-Game Line and Platform Changes</h3>");
        if (plan.gameVersion == GameVersion::TransportFever2) {
            html += tpft::i18n::tr(
                "<p class='muted'>确认后会将以下待变更线路写入 .sav.lua 的待导入队列；"
                "进入游戏加载该存档后，打开底部「时刻表助手 → 线路导入」标签页核对路线并执行导入即可生效。</p>",
                "<p class='muted'>After confirmation, the following line changes will be added to the pending import queue in the .sav.lua file. "
                "Load the save in the game, open Timetable Assistant → Line Import at the bottom of the screen, review the routes and run the import to apply the changes.</p>");
        } else {
            html += tpft::i18n::tr(
                "<p class='muted'>注：狂热运输 3 自动创建/覆盖线路的桥接 Mod 接口当前预留；"
                "确认后仅记录以下待同步项，并正常执行其余既有线路的时刻表导出。</p>",
                "<p class='muted'>Note: The Transport Fever 3 bridge mod interface for automatically creating or overwriting lines is not yet implemented. "
                "After confirmation, the following pending changes will only be recorded. Timetables for other existing lines will be exported as usual.</p>");
        }

        for (const auto& ch : syncReq.newLines) {
            html += tpft::i18n::tr(
                "<div class='card card-new'>"
                "<span class='badge b-new'>新增线路</span> <b>%1</b>"
                "<div style='margin-top:4px;'>停站与站台：%2</div>"
                "</div>",
                "<div class='card card-new'>"
                "<span class='badge b-new'>New Line</span> <b>%1</b>"
                "<div style='margin-top:4px;'>Stops and platforms: %2</div>"
                "</div>")
                        .arg(ch.lineName.toHtmlEscaped(),
                             formatStopSeqWithPlatforms(ch.newStops).toHtmlEscaped());
        }

        for (const auto& ch : syncReq.overwriteLines) {
            html += tpft::i18n::tr(
                "<div class='card card-ow'>"
                "<span class='badge b-ow'>覆盖原有线路</span> <b>%1</b>（ID %2）— %3"
                "<div style='margin-top:4px;'><b>游戏内原站序：</b>%4</div>"
                "<div style='margin-top:2px;'><b>表格新站序：</b>%5</div>"
                "</div>",
                "<div class='card card-ow'>"
                "<span class='badge b-ow'>Overwrite Existing Line</span> <b>%1</b> (ID %2) — %3"
                "<div style='margin-top:4px;'><b>Original in-game stop sequence:</b> %4</div>"
                "<div style='margin-top:2px;'><b>New spreadsheet stop sequence:</b> %5</div>"
                "</div>")
                        .arg(ch.lineName.toHtmlEscaped())
                        .arg(ch.lineId)
                        .arg(ch.reason.toHtmlEscaped(),
                             ch.oldStopNames.join(QStringLiteral(" → ")).toHtmlEscaped(),
                             formatStopSeqWithPlatforms(ch.newStops).toHtmlEscaped());
        }

        for (const auto& ch : syncReq.platformUpdates) {
            html += tpft::i18n::tr(
                "<div class='card'>"
                "<span class='badge b-ok'>既有线路 · 含第 5 列站台</span> <b>%1</b>（ID %2）"
                "<div style='margin-top:4px;'>站台分配：%3</div>"
                "</div>",
                "<div class='card'>"
                "<span class='badge b-ok'>Existing Line · Platforms from Column 5</span> <b>%1</b> (ID %2)"
                "<div style='margin-top:4px;'>Platform assignments: %3</div>"
                "</div>")
                        .arg(ch.lineName.toHtmlEscaped())
                        .arg(ch.lineId)
                        .arg(formatStopSeqWithPlatforms(ch.newStops).toHtmlEscaped());
        }
    }

    // 2. 清空模式 2 仅清空线路提示
    if (plan.clearMode == 2) {
        html += tpft::i18n::tr("<h3>二、按线路对照表清空范围</h3>",
                               "<h3>2. Timetables to Clear Based on the Line Lookup Table</h3>");
        if (!plan.clearOnlyLineNames.isEmpty()) {
            html += tpft::i18n::tr(
                "<div class='card card-ow'>以下 %1 条线路在对照表中，但本次无新时刻表，<b>将被清空原时刻表</b>：<br/>%2</div>",
                "<div class='card card-ow'>The following %1 lines are in the lookup table but have no new timetables in this import. <b>Their existing timetables will be cleared:</b><br/>%2</div>")
                        .arg(plan.clearOnlyLineNames.size())
                        .arg(plan.clearOnlyLineNames.join(tpft::i18n::tr("、", ", ")).toHtmlEscaped());
        } else {
            html += tpft::i18n::tr("<p class='muted'>对照表中所有线路均有新时刻表，无额外仅清空线路。</p>",
                                   "<p class='muted'>All lines in the lookup table have new timetables. No additional timetables will be cleared.</p>");
        }
        html += tpft::i18n::tr("<p class='muted'>线路对照表以外的其他游戏线路保留原时刻表不变。</p>",
                               "<p class='muted'>In-game lines not listed in the line lookup table will retain their existing timetables.</p>");
    }

    // 3. 时刻表写入明细
    html += tpft::i18n::tr("<h3>%1、本次解析的时刻表详情（共 %2 条线路）</h3>",
                           "<h3>%1. Parsed Timetable Details (%2 Lines)</h3>")
                .arg(plan.clearMode == 2 ? tpft::i18n::tr("三", "3")
                                         : (syncReq.isEmpty() ? tpft::i18n::tr("一", "1") : tpft::i18n::tr("二", "2")))
                .arg(plan.lines.size());

    for (const auto& ln : plan.lines) {
        QString statusBadge;
        if (ln.syncAction == LineSyncAction::CreateNew) {
            statusBadge = tpft::i18n::tr("<span class='badge b-new'>待新增</span>",
                                         "<span class='badge b-new'>To Add</span>");
        } else if (ln.syncAction == LineSyncAction::OverwriteExisting) {
            statusBadge = tpft::i18n::tr("<span class='badge b-ow'>待覆盖</span>",
                                         "<span class='badge b-ow'>To Overwrite</span>");
        } else {
            statusBadge = tpft::i18n::tr("<span class='badge b-ok'>写入时刻表</span>",
                                         "<span class='badge b-ok'>Write Timetable</span>");
        }

        QString dupTag = ln.hadNearDuplicates
            ? tpft::i18n::tr(" <span style='color:#B45309;'>（去重前 %1 组，含 ≤5s 相近组）</span>",
                             " <span style='color:#B45309;'>(%1 groups before deduplication, including near-duplicates within 5 seconds)</span>").arg(ln.rawGroupCount)
            : QString();

        // 汇总来源文件/工作表
        QStringList srcLines;
        QString lastFile;
        QString curRow;
        for (const auto& s : ln.sources) {
            const QString fname = QFileInfo(s.filePath).fileName();
            const QString sheet = s.sheetName.isEmpty() ? QFileInfo(s.filePath).baseName() : s.sheetName;
            if (fname != lastFile) {
                if (!curRow.isEmpty()) srcLines << curRow;
                lastFile = fname;
                curRow = QStringLiteral("%1: %2").arg(fname, sheet);
            } else {
                curRow += QStringLiteral("  ") + sheet;
            }
        }
        if (!curRow.isEmpty()) srcLines << curRow;

        html += tpft::i18n::tr(
            "<div class='card'>"
            "%1 <b>%2</b> — %3 组数据 · %4 站%5"
            "<div class='muted' style='margin-top:3px;'>来源：%6</div>"
            "</div>",
            "<div class='card'>"
            "%1 <b>%2</b> — %3 groups · %4 stops%5"
            "<div class='muted' style='margin-top:3px;'>Source: %6</div>"
            "</div>")
                    .arg(statusBadge,
                         ln.lineName.toHtmlEscaped())
                    .arg(ln.finalGroupCount)
                    .arg(ln.stops.size())
                    .arg(dupTag,
                         srcLines.join(QStringLiteral("<br/>")).toHtmlEscaped());
    }

    detailView->setHtml(html);
    root->addWidget(detailView, 1);

    // 底部确认栏
    auto* btnRow = new QHBoxLayout();
    auto* hintLbl = new QLabel(tpft::i18n::tr("请核对以上游戏内更改与时刻表条目，点击右侧按钮正式执行。",
                                              "Review the in-game changes and timetable entries above, then click the confirmation button on the right to proceed."), this);
    hintLbl->setWordWrap(true);
    hintLbl->setStyleSheet(QStringLiteral("color: #475569;"));
    auto* cancelBtn = new QPushButton(tpft::i18n::tr("取消", "Cancel"), this);
    cancelBtn->setStyleSheet(secondaryBtnStyle());
    cancelBtn->setMinimumWidth(96);

    auto* confirmBtn = new QPushButton(
        plan.clearMode == 3 ? tpft::i18n::tr("确认全部清空并执行", "Confirm Clear All and Import")
                            : tpft::i18n::tr("确认执行", "Confirm Import"), this);
    confirmBtn->setStyleSheet(plan.clearMode == 3 ? dangerBtnStyle() : primaryBtnStyle());
    confirmBtn->setMinimumWidth(136);
    confirmBtn->setDefault(true);

    btnRow->addWidget(hintLbl, 1);
    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(confirmBtn);
    root->addLayout(btnRow);

    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
    connect(confirmBtn, &QPushButton::clicked, this, &QDialog::accept);
}

// =========================================================================
// TimetableImportTab（时刻表导入主标签页）
// =========================================================================

TimetableImportTab::TimetableImportTab(const ProjectConfig& projectConfig,
                                       const QJsonObject* preloadedRoot,
                                       QWidget* parent)
    : QWidget(parent), m_projectConfig(projectConfig) {
    loadFromProjectFile(preloadedRoot);
    buildUi();

    // TPF3 8 秒静默心跳探测（仅在当前标签页可见且处于三代项目时生效）
    m_bgStatusTimer = new QTimer(this);
    m_bgStatusTimer->setInterval(8000);
    connect(m_bgStatusTimer, &QTimer::timeout, this, [this]() {
        if (isVisible() && isTpf3() && !(m_probePollTimer && m_probePollTimer->isActive())) {
            startBridgeProbe(true);
        }
    });
    if (isTpf3()) {
        ensureTpf3BridgeDir(false);
        m_bgStatusTimer->start();
    }

    reloadLookupTables();
    refreshUiState();
    m_initialized = true;
}

TimetableImportTab::~TimetableImportTab() = default;

void TimetableImportTab::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (m_initialized) {
        reloadLookupTables();
        refreshUiState();
        if (isTpf3()) {
            startBridgeProbe(true);
        }
    }
}

void TimetableImportTab::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    updateElidedPathLabels();
}

void TimetableImportTab::loadFromProjectFile(const QJsonObject* preloadedRoot) {
    QJsonObject section;
    if (preloadedRoot && preloadedRoot->contains(QStringLiteral("timetableImport")) &&
        preloadedRoot->value(QStringLiteral("timetableImport")).isObject()) {
        section = preloadedRoot->value(QStringLiteral("timetableImport")).toObject();
    } else if (!m_projectConfig.projectFilePath.isEmpty()) {
        QFile f(m_projectConfig.projectFilePath);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            f.close();
            if (doc.isObject()) {
                const QJsonObject root = doc.object();
                if (root.value(QStringLiteral("timetableImport")).isObject()) {
                    section = root.value(QStringLiteral("timetableImport")).toObject();
                }
            }
        }
    }
    m_cfg = TimetableImportConfig::fromJson(section, m_projectConfig);
}

void TimetableImportTab::saveToProjectFile() const {
    if (m_projectConfig.projectFilePath.isEmpty()) return;

    QJsonObject root;
    {
        QFile rf(m_projectConfig.projectFilePath);
        if (rf.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(rf.readAll());
            rf.close();
            if (doc.isObject()) root = doc.object();
        }
    }

    root.insert(QStringLiteral("timetableImport"), m_cfg.toJson());

    QFile wf(m_projectConfig.projectFilePath);
    if (wf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        wf.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
        wf.close();
    }
}

void TimetableImportTab::buildUi() {
    auto* outerLayout = new QVBoxLayout(this);
    outerLayout->setContentsMargins(0, 0, 0, 0);
    outerLayout->setSpacing(0);

    // 可滚动主内容区
    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet(QStringLiteral("QScrollArea { background-color: #F8FAFC; }"));

    auto* container = new QWidget(scrollArea);
    container->setStyleSheet(QStringLiteral("QWidget#importContainer { background-color: #F8FAFC; }"));
    container->setObjectName(QStringLiteral("importContainer"));

    auto* pageLayout = new QVBoxLayout(container);
    pageLayout->setContentsMargins(20, 16, 20, 18);
    pageLayout->setSpacing(14);

    // -------- 顶部标题与模式徽章（沿用上层项目的狂2/狂3版本） --------
    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(12);

    auto* titleCol = new QVBoxLayout();
    titleCol->setSpacing(2);
    auto* titleLbl = new QLabel(tpft::i18n::tr("时刻表导入", "Timetable Import"), container);
    QFont tf = titleLbl->font();
    tf.setPointSizeF(tf.pointSizeF() + 4.0);
    tf.setBold(true);
    titleLbl->setFont(tf);
    titleLbl->setStyleSheet(QStringLiteral("color: #0F172A;"));

    auto* subLbl = new QLabel(
        tpft::i18n::tr("基于列表文件（*_list.xlsx）批量校验并写入游戏时刻表，同时读取第 5 列作为站台编号",
                       "Validate and import timetables in bulk using a list file (*_list.xlsx), with platform numbers read from column 5."),
        container);
    subLbl->setWordWrap(true);
    subLbl->setStyleSheet(QStringLiteral("color: #64748B;"));
    titleCol->addWidget(titleLbl);
    titleCol->addWidget(subLbl);

    auto* modeBadge = new QLabel(
        isTpf3() ? tpft::i18n::tr("狂热运输 3 · 桥接同步模式", "Transport Fever 3 · Bridge Sync Mode")
                 : tpft::i18n::tr("狂热运输 2 · 存档直写模式", "Transport Fever 2 · Direct Save Write Mode"),
        container);
    modeBadge->setStyleSheet(
        isTpf3()
            ? QStringLiteral("QLabel { background-color: #ECFDF5; color: #047857; border: 1px solid #A7F3D0; "
                             "border-radius: 12px; padding: 4px 12px; font-weight: 600; }")
            : QStringLiteral("QLabel { background-color: #EFF6FF; color: #1D4ED8; border: 1px solid #BFDBFE; "
                             "border-radius: 12px; padding: 4px 12px; font-weight: 600; }"));
    modeBadge->setToolTip(tpft::i18n::tr("游戏版本由当前项目配置决定，无需在此重复切换",
                                         "The game version is determined by the current project settings. There is no need to select it again here."));

    topRow->addLayout(titleCol, 1);
    topRow->addWidget(modeBadge, 0, Qt::AlignVCenter);
    pageLayout->addLayout(topRow);

    // -------- Card 1: 目录与存档 / 游戏连接 --------
    QVBoxLayout* card1Body = nullptr;
    auto* card1 = makeCard(
        container,
        isTpf3() ? tpft::i18n::tr("① 工作目录与游戏连接（狂热运输 3）", "① Root Folder and Game Connection (Transport Fever 3)")
                 : tpft::i18n::tr("① 工作目录与存档设置（狂热运输 2）", "① Root Folder and Save Settings (Transport Fever 2)"),
        &card1Body);

    auto* grid1 = new QGridLayout();
    grid1->setHorizontalSpacing(10);
    grid1->setVerticalSpacing(10);

    // Row 0: 工作文件夹
    grid1->addWidget(makeRowLabel(tpft::i18n::tr("时刻表工作目录", "Root Folder"), card1), 0, 0);
    m_workDirBox = new QLabel(tpft::i18n::tr("无", "None"), card1);
    m_workDirBox->setStyleSheet(pathBoxStyle());
    m_workDirBox->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_workDirBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_workDirBox->setMinimumHeight(30);

    auto* workBtnRow = new QHBoxLayout();
    workBtnRow->setSpacing(6);
    auto* browseWorkBtn = new QPushButton(tpft::i18n::tr("浏览…", "Browse..."), card1);
    browseWorkBtn->setStyleSheet(secondaryBtnStyle());
    browseWorkBtn->setMinimumHeight(30);
    auto* openWorkBtn = new QPushButton(tpft::i18n::tr("打开目录", "Open Folder"), card1);
    openWorkBtn->setStyleSheet(secondaryBtnStyle());
    openWorkBtn->setMinimumHeight(30);
    workBtnRow->addWidget(browseWorkBtn);
    workBtnRow->addWidget(openWorkBtn);

    grid1->addWidget(m_workDirBox, 0, 1);
    grid1->addLayout(workBtnRow, 0, 2);

    // Row 1: 目标存档 (TPF2) / 当前游戏中存档 (TPF3)
    m_targetLabel = makeRowLabel(
        isTpf3() ? tpft::i18n::tr("当前游戏中存档", "Current In-Game Save")
                 : tpft::i18n::tr("目标存档 (.sav.lua)", "Target Save (.sav.lua)"), card1);
    grid1->addWidget(m_targetLabel, 1, 0);

    m_targetBox = new QLabel(tpft::i18n::tr("无", "None"), card1);
    m_targetBox->setStyleSheet(pathBoxStyle());
    m_targetBox->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_targetBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    m_targetBox->setMinimumHeight(30);

    m_targetBtn = new QPushButton(isTpf3() ? tpft::i18n::tr("刷新", "Refresh")
                                           : tpft::i18n::tr("更改…", "Change..."), card1);
    m_targetBtn->setStyleSheet(secondaryBtnStyle());
    m_targetBtn->setMinimumHeight(30);

    grid1->addWidget(m_targetBox, 1, 1);
    grid1->addWidget(m_targetBtn, 1, 2);

    // Row 2 (TPF3 only): Steam 用户
    m_steamLabel = makeRowLabel(tpft::i18n::tr("Steam 用户", "Steam User"), card1);
    m_steamRowWidget = new QWidget(card1);
    auto* steamRow = new QHBoxLayout(m_steamRowWidget);
    steamRow->setContentsMargins(0, 0, 0, 0);
    steamRow->setSpacing(8);
    m_steamCombo = new QComboBox(m_steamRowWidget);
    m_steamCombo->setMinimumHeight(30);
    m_steamCombo->setToolTip(tpft::i18n::tr("若多个 Steam 账号均使用狂热运输 3 时刻表，可在此手动切换账号",
                                            "If multiple Steam accounts use Transport Fever 3 timetables, you can switch accounts here."));
    m_steamPickBtn = new QPushButton(tpft::i18n::tr("手动选择桥接目录…", "Select Bridge Folder Manually..."), m_steamRowWidget);
    m_steamPickBtn->setStyleSheet(secondaryBtnStyle());
    m_steamPickBtn->setMinimumHeight(30);
    steamRow->addWidget(m_steamCombo, 1);
    steamRow->addWidget(m_steamPickBtn);

    grid1->addWidget(m_steamLabel, 2, 0);
    grid1->addWidget(m_steamRowWidget, 2, 1, 1, 2);

    // Row 3: 兼容版本 (TPF2) / 周期 (TPF3)
    m_versionOrCycleLabel = makeRowLabel(
        isTpf3() ? tpft::i18n::tr("时刻表周期", "Timetable Cycle")
                 : tpft::i18n::tr("时刻表 Mod 版本", "TPF2 Compatibility Version"), card1);
    grid1->addWidget(m_versionOrCycleLabel, 3, 0);

    auto* verCycleRow = new QHBoxLayout();
    verCycleRow->setSpacing(10);

    m_tpf2CompatCombo = new QComboBox(card1);
    m_tpf2CompatCombo->setMinimumHeight(30);
    m_tpf2CompatCombo->addItem(tpft::i18n::tr("时刻表&运行图、时刻表 1.2（字符串键）",
                                               "Timetables & Train Graphs, Timetables 1.2 (string keys)"));
    m_tpf2CompatCombo->addItem(tpft::i18n::tr("时刻表 1.3 – 1.5（数字键）",
                                               "Timetables 1.3-1.5 (numeric keys)"));
    m_tpf2CompatCombo->setCurrentIndex(m_cfg.tpf2CompatVersion);

    m_tpf3CycleCombo = new QComboBox(card1);
    m_tpf3CycleCombo->setMinimumHeight(30);
    m_tpf3CycleCombo->addItems({
        tpft::i18n::tr("1 小时", "1 hour"), tpft::i18n::tr("2 小时", "2 hours"), tpft::i18n::tr("3 小时", "3 hours"),
        tpft::i18n::tr("6 小时", "6 hours"), tpft::i18n::tr("12 小时", "12 hours"), tpft::i18n::tr("24 小时", "24 hours"),
    });
    m_tpf3CycleCombo->setCurrentIndex(m_cfg.tpf3CycleIndex);

    m_tpf3OrigCycleLabel = new QLabel(tpft::i18n::tr("原存档：未读取", "Original save: Not read"), card1);
    m_tpf3OrigCycleLabel->setStyleSheet(QStringLiteral("color: #64748B;"));

    verCycleRow->addWidget(m_tpf2CompatCombo, 1);
    verCycleRow->addWidget(m_tpf3CycleCombo, 1);
    verCycleRow->addWidget(m_tpf3OrigCycleLabel);
    grid1->addLayout(verCycleRow, 3, 1, 1, 2);

    grid1->setColumnStretch(1, 1);
    card1Body->addLayout(grid1);

    // TPF3 实时状态横幅
    m_applyStatusBanner = new QLabel(card1);
    m_applyStatusBanner->setWordWrap(true);
    m_applyStatusBanner->setVisible(isTpf3());
    card1Body->addWidget(m_applyStatusBanner);

    m_steamLabel->setVisible(isTpf3());
    m_steamRowWidget->setVisible(isTpf3());
    m_tpf2CompatCombo->setVisible(!isTpf3());
    m_tpf3CycleCombo->setVisible(isTpf3());
    m_tpf3OrigCycleLabel->setVisible(isTpf3());

    pageLayout->addWidget(card1);

    // -------- Card 2: 站点、线路对照表与导入列表状态 --------
    QVBoxLayout* card2Body = nullptr;
    auto* card2 = makeCard(container, tpft::i18n::tr("② 对照表与导入列表", "② Lookup Tables and Import List"), &card2Body);

    auto* dataRow = new QHBoxLayout();
    dataRow->setSpacing(16);

    auto* readyGrid = new QGridLayout();
    readyGrid->setHorizontalSpacing(10);
    readyGrid->setVerticalSpacing(8);

    auto makeIconLbl = [card2]() {
        auto* l = new QLabel(QStringLiteral("✗"), card2);
        l->setFixedWidth(18);
        l->setAlignment(Qt::AlignCenter);
        return l;
    };

    m_stationIcon = makeIconLbl();
    m_stationStatus = new QLabel(card2);
    readyGrid->addWidget(m_stationIcon, 0, 0);
    readyGrid->addWidget(new QLabel(tpft::i18n::tr("站点对照表", "Station Lookup Table"), card2), 0, 1);
    readyGrid->addWidget(m_stationStatus, 0, 2);

    m_lineIcon = makeIconLbl();
    m_lineStatus = new QLabel(card2);
    readyGrid->addWidget(m_lineIcon, 1, 0);
    readyGrid->addWidget(new QLabel(tpft::i18n::tr("线路对照表", "Line Lookup Table"), card2), 1, 1);
    readyGrid->addWidget(m_lineStatus, 1, 2);

    m_listIcon = makeIconLbl();
    m_listStatus = new QLabel(card2);
    readyGrid->addWidget(m_listIcon, 2, 0);
    readyGrid->addWidget(new QLabel(tpft::i18n::tr("导入列表文件", "Import List File"), card2), 2, 1);
    readyGrid->addWidget(m_listStatus, 2, 2);

    readyGrid->setColumnStretch(2, 1);
    dataRow->addLayout(readyGrid, 1);

    auto* dataBtnCol = new QVBoxLayout();
    dataBtnCol->setSpacing(8);

    m_lookupBtn = new QPushButton(tpft::i18n::tr("录入站点 / 线路…", "Import Station / Line Data..."), card2);
    m_lookupBtn->setMinimumHeight(32);
    m_lookupBtn->setMinimumWidth(148);

    auto* listBtnRow = new QHBoxLayout();
    listBtnRow->setSpacing(6);
    m_listTemplateBtn = new QPushButton(tpft::i18n::tr("生成列表模板", "Generate List Template"), card2);
    m_listTemplateBtn->setStyleSheet(secondaryBtnStyle());
    m_listTemplateBtn->setMinimumHeight(30);
    auto* reloadFilesBtn = new QPushButton(tpft::i18n::tr("重新扫描", "Rescan"), card2);
    reloadFilesBtn->setStyleSheet(secondaryBtnStyle());
    reloadFilesBtn->setMinimumHeight(30);
    listBtnRow->addWidget(m_listTemplateBtn);
    listBtnRow->addWidget(reloadFilesBtn);

    dataBtnCol->addWidget(m_lookupBtn);
    dataBtnCol->addLayout(listBtnRow);
    dataRow->addLayout(dataBtnCol);

    card2Body->addLayout(dataRow);
    pageLayout->addWidget(card2);

    // -------- Card 3: 导入选项与游戏内线路同步策略 --------
    QVBoxLayout* card3Body = nullptr;
    auto* card3 = makeCard(container, tpft::i18n::tr("③ 导入选项与线路同步策略", "③ Import Options and Line Sync Settings"), &card3Body);

    auto* grid3 = new QGridLayout();
    grid3->setHorizontalSpacing(12);
    grid3->setVerticalSpacing(11);

    // Row 0: 固定列表匹配说明 + 第5列站台说明
    grid3->addWidget(makeRowLabel(tpft::i18n::tr("匹配规则", "Matching Rules"), card3), 0, 0);
    auto* matchDesc = new QLabel(
        tpft::i18n::tr("固定采用列表匹配模式（*_list.xlsx）；自动读取第 2 列站名、第 3/4 列到发时间、第 5 列站台编号（仅支持纯正整数，如 1、2，留空由游戏默认分配）。",
                       "List-based matching (*_list.xlsx) is always used. Station names are read from column 2, arrival and departure times from columns 3 and 4, and platform numbers from column 5. "
                       "Platform numbers must be positive integers (e.g. 1 or 2). Leave the cell blank for automatic assignment by the game."),
        card3);
    matchDesc->setWordWrap(true);
    matchDesc->setStyleSheet(QStringLiteral("color: #475569;"));
    grid3->addWidget(matchDesc, 0, 1);

    // Row 1: 文件格式
    grid3->addWidget(makeRowLabel(tpft::i18n::tr("文件格式", "File Format"), card3), 1, 0);
    auto* fmtRow = new QHBoxLayout();
    fmtRow->setSpacing(16);
    m_xlsxRadio = new QRadioButton(QStringLiteral("XLSX"), card3);
    m_csvRadio = new QRadioButton(QStringLiteral("CSV-UTF8"), card3);
    m_formatGroup = new QButtonGroup(this);
    m_formatGroup->addButton(m_xlsxRadio, 1);
    m_formatGroup->addButton(m_csvRadio, 0);
    m_xlsxRadio->setChecked(m_cfg.useXlsx);
    m_csvRadio->setChecked(!m_cfg.useXlsx);
    m_csvHintLabel = new QLabel(tpft::i18n::tr("CSV 只读取单个文件，按逗号分隔（第 5 列为站台）",
                                               "CSV reads a single comma-separated file (platforms in column 5)."), card3);
    m_csvHintLabel->setWordWrap(true);
    m_csvHintLabel->setStyleSheet(QStringLiteral("color: #64748B;"));
    m_csvHintLabel->setVisible(!m_cfg.useXlsx);
    fmtRow->addWidget(m_xlsxRadio);
    fmtRow->addWidget(m_csvRadio);
    fmtRow->addWidget(m_csvHintLabel);
    fmtRow->addStretch(1);
    grid3->addLayout(fmtRow, 1, 1);

    // Row 2: 清空方式
    grid3->addWidget(makeRowLabel(tpft::i18n::tr("清空方式", "Clear Mode"), card3), 2, 0);
    auto* clearRow = new QHBoxLayout();
    clearRow->setSpacing(16);
    m_clearCoverRadio = new QRadioButton(tpft::i18n::tr("仅覆盖", "Overwrite Only"), card3);
    m_clearListRadio = new QRadioButton(tpft::i18n::tr("按线路表清空后导入", "Clear Listed Lines Before Import"), card3);
    m_clearAllRadio = new QRadioButton(tpft::i18n::tr("全部清空后导入", "Clear All Before Import"), card3);
    m_clearGroup = new QButtonGroup(this);
    m_clearGroup->addButton(m_clearCoverRadio, 1);
    m_clearGroup->addButton(m_clearListRadio, 2);
    m_clearGroup->addButton(m_clearAllRadio, 3);
    m_clearCoverRadio->setChecked(m_cfg.clearMode == 1);
    m_clearListRadio->setChecked(m_cfg.clearMode == 2);
    m_clearAllRadio->setChecked(m_cfg.clearMode == 3);
    clearRow->addWidget(m_clearCoverRadio);
    clearRow->addWidget(m_clearListRadio);
    clearRow->addWidget(m_clearAllRadio);
    clearRow->addStretch(1);
    grid3->addLayout(clearRow, 2, 1);

    // Row 3: 表格解析选项
    grid3->addWidget(makeRowLabel(tpft::i18n::tr("解析选项", "Parsing Options"), card3), 3, 0);
    auto* parseRow = new QHBoxLayout();
    parseRow->setSpacing(16);
    m_ignoreLastRowCheck = new QCheckBox(tpft::i18n::tr("忽略最后一行数据", "Ignore Last Data Row"), card3);
    m_ignoreLastRowCheck->setChecked(m_cfg.ignoreLastRow);
    m_ignoreLastRowCheck->setToolTip(tpft::i18n::tr("忽略每张时刻表的最后一行数据（常用于排图回到起点站的多余末行）",
                                                    "Ignore the last data row of each timetable. This is useful when the final row repeats the starting station for a return trip."));

    m_stackCheck = new QCheckBox(tpft::i18n::tr("时刻表堆叠", "Timetable Stacking"), card3);
    m_stackCheck->setChecked(m_cfg.stackTimetables);
    m_stackCheck->setToolTip(tpft::i18n::tr("当同一张表内按相同站序重复排布多组车次时，自动拆分为多组时刻表",
                                            "Automatically split multiple trips into separate timetable groups when the same stop sequence is repeated in a single sheet."));

    m_skipZeroStopCheck = new QCheckBox(tpft::i18n::tr("跳过停站时间为 0 的站点", "Skip Zero-Dwell Stops"), card3);
    m_skipZeroStopCheck->setChecked(m_cfg.skipZeroStop);
    m_skipZeroStopCheck->setToolTip(tpft::i18n::tr("跳过到达时间与出发时间完全相同的通过站，不查站点表也不录入",
                                                   "Skip pass-through stations with identical arrival and departure times. These stations will not be looked up in the station table or imported."));

    parseRow->addWidget(m_ignoreLastRowCheck);
    parseRow->addWidget(m_stackCheck);
    parseRow->addWidget(m_skipZeroStopCheck);
    parseRow->addStretch(1);
    grid3->addLayout(parseRow, 3, 1);

    // 分隔线
    auto* optDiv = new QFrame(card3);
    optDiv->setFrameShape(QFrame::HLine);
    optDiv->setStyleSheet(QStringLiteral("color: #E2E8F0; background-color: #E2E8F0; max-height: 1px; border: none;"));
    grid3->addWidget(optDiv, 4, 0, 1, 2);

    // Row 5: 游戏内线路同步策略（新增两个核心业务选项）
    grid3->addWidget(makeRowLabel(tpft::i18n::tr("线路同步", "Line Sync"), card3), 5, 0);
    auto* syncCol = new QVBoxLayout();
    syncCol->setSpacing(6);

    auto* syncCheckRow = new QHBoxLayout();
    syncCheckRow->setSpacing(20);
    m_allowAddLineCheck = new QCheckBox(tpft::i18n::tr("允许添加线路", "Allow Adding Lines"), card3);
    m_allowAddLineCheck->setChecked(m_cfg.allowAddLine);
    m_allowAddLineCheck->setToolTip(
        tpft::i18n::tr("勾选后，列表中有但游戏内未检测到的新线路将列入自动添加；未勾选时直接报错。",
                       "When enabled, lines listed in the import file but not found in the game will be queued for automatic creation. Otherwise, missing lines will trigger an error."));

    m_allowOverwriteLineCheck = new QCheckBox(tpft::i18n::tr("允许覆盖原有线路", "Allow Overwriting Existing Lines"), card3);
    m_allowOverwriteLineCheck->setChecked(m_cfg.allowOverwriteLine);
    m_allowOverwriteLineCheck->setToolTip(
        tpft::i18n::tr("勾选后，游戏内既有线路若与表格站序/站台不一致，将按表格强制更改；未勾选时直接报错不匹配。",
                       "When enabled, existing in-game lines will be overwritten to match the spreadsheet if their stop sequences or platforms differ. Otherwise, mismatches will trigger an error."));

    syncCheckRow->addWidget(m_allowAddLineCheck);
    syncCheckRow->addWidget(m_allowOverwriteLineCheck);
    syncCheckRow->addStretch(1);

    auto* syncHint = new QLabel(
        tpft::i18n::tr("以上两项均强制要求所有站点存在且无重名，并在写入前弹出确认对话框；狂热运输 2 下确认后会写入存档队列，进入游戏在「时刻表助手 → 线路导入」核对并导入。",
                       "Both options require all stations to exist and have unique names. A confirmation dialog will appear before any changes are written. "
                       "In Transport Fever 2, confirmed changes are queued in the save. Open Timetable Assistant → Line Import in the game to review and import them."),
        card3);
    syncHint->setWordWrap(true);
    syncHint->setStyleSheet(QStringLiteral("color: #64748B; font-size: 12px;"));

    syncCol->addLayout(syncCheckRow);
    syncCol->addWidget(syncHint);
    grid3->addLayout(syncCol, 5, 1);

    grid3->setColumnStretch(1, 1);
    card3Body->addLayout(grid3);
    pageLayout->addWidget(card3);

    pageLayout->addStretch(1);
    scrollArea->setWidget(container);
    outerLayout->addWidget(scrollArea, 1);

    // -------- 底部固定操作栏 --------
    auto* bottomFrame = new QFrame(this);
    bottomFrame->setStyleSheet(
        QStringLiteral("QFrame#importBottomBar { background-color: #FFFFFF; border-top: 1px solid #E2E8F0; }"));
    bottomFrame->setObjectName(QStringLiteral("importBottomBar"));

    auto* bottomRow = new QHBoxLayout(bottomFrame);
    bottomRow->setContentsMargins(20, 12, 20, 12);
    bottomRow->setSpacing(14);

    m_actionHintLabel = new QLabel(bottomFrame);
    m_actionHintLabel->setWordWrap(true);

    m_importBtn = new QPushButton(tpft::i18n::tr("校验并导入时刻表", "Validate && Import Timetables"), bottomFrame);
    m_importBtn->setMinimumHeight(38);
    m_importBtn->setMinimumWidth(170);

    bottomRow->addWidget(m_actionHintLabel, 1);
    bottomRow->addWidget(m_importBtn, 0, Qt::AlignVCenter);
    outerLayout->addWidget(bottomFrame);

    // -------- 信号绑定（全部静默自动保存至 .tpft） --------
    connect(browseWorkBtn, &QPushButton::clicked, this, &TimetableImportTab::onBrowseWorkDir);
    connect(openWorkBtn, &QPushButton::clicked, this, &TimetableImportTab::onOpenWorkDir);
    connect(m_targetBtn, &QPushButton::clicked, this, &TimetableImportTab::onChangeTargetClicked);
    connect(m_steamCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &TimetableImportTab::onSteamUserChanged);
    connect(m_steamPickBtn, &QPushButton::clicked, this, [this]() {
        const QString startDir = m_cfg.tpf3BridgeDir.isEmpty() ? defaultSteamUserdataRoot() : m_cfg.tpf3BridgeDir;
        const QString picked = QFileDialog::getExistingDirectory(
            this, tpft::i18n::tr("选择狂热运输 3 桥接目录 (local/towns_industries)",
                                 "Select Transport Fever 3 Bridge Folder (local/towns_industries)"), startDir);
        if (picked.isEmpty()) return;
        const QString clean = QDir::cleanPath(QDir::fromNativeSeparators(picked));
        if (QFileInfo(clean).fileName() != QString::fromLatin1(kTpf3BridgeDirName)) {
            QMessageBox::warning(
                this, tpft::i18n::tr("目录不正确", "Incorrect Folder"),
                tpft::i18n::tr("请选择 local/towns_industries 文件夹（桥接文件以 tpf3_timetable_bridge_ 开头）。",
                               "Select the local/towns_industries folder. Bridge filenames start with tpf3_timetable_bridge_."));
            return;
        }
        m_cfg.tpf3BridgeDir = clean;
        m_probeOk = false;
        m_probeSaveId.clear();
        m_probeCycleSec = 0;
        saveToProjectFile();
        reloadLookupTables();
        refreshUiState();
        startBridgeProbe(false);
    });

    connect(m_tpf2CompatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx < 0 || idx > 1) return;
        m_cfg.tpf2CompatVersion = idx;
        saveToProjectFile();
    });
    connect(m_tpf3CycleCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx < 0 || idx > 5) return;
        m_cfg.tpf3CycleIndex = idx;
        saveToProjectFile();
    });

    connect(m_lookupBtn, &QPushButton::clicked, this, &TimetableImportTab::onOpenLookupDialog);
    connect(m_listTemplateBtn, &QPushButton::clicked, this, &TimetableImportTab::onGenerateListTemplate);
    connect(reloadFilesBtn, &QPushButton::clicked, this, &TimetableImportTab::onReloadLookupFiles);

    connect(m_formatGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_cfg.useXlsx = (id == 1);
        m_csvHintLabel->setVisible(!m_cfg.useXlsx);
        saveToProjectFile();
    });
    connect(m_clearGroup, &QButtonGroup::idClicked, this, [this](int id) {
        m_cfg.clearMode = id;
        saveToProjectFile();
        updatePrimaryActionBar();
    });
    connect(m_ignoreLastRowCheck, &QCheckBox::toggled, this, [this](bool v) {
        m_cfg.ignoreLastRow = v;
        saveToProjectFile();
    });
    connect(m_stackCheck, &QCheckBox::toggled, this, [this](bool v) {
        m_cfg.stackTimetables = v;
        saveToProjectFile();
    });
    connect(m_skipZeroStopCheck, &QCheckBox::toggled, this, [this](bool v) {
        m_cfg.skipZeroStop = v;
        saveToProjectFile();
    });
    connect(m_allowAddLineCheck, &QCheckBox::toggled, this, [this](bool v) {
        m_cfg.allowAddLine = v;
        saveToProjectFile();
        refreshUiState();
    });
    connect(m_allowOverwriteLineCheck, &QCheckBox::toggled, this, [this](bool v) {
        m_cfg.allowOverwriteLine = v;
        saveToProjectFile();
    });

    connect(m_importBtn, &QPushButton::clicked, this, &TimetableImportTab::onExecuteImport);
}

void TimetableImportTab::reloadLookupTables() {
    QString err;
    const QString stPath = stationLookupPath(m_projectConfig.gameVersion, m_cfg);
    const QString lnPath = lineLookupPath(m_projectConfig.gameVersion, m_cfg);
    const QString lsPath = listFilePath(m_projectConfig.gameVersion, m_cfg);

    if (!readIdNameXlsx(stPath, &m_stationTable, &err) && !err.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("站点对照表错误", "Station Lookup Table Error"), err);
    }
    err.clear();
    if (!readIdNameXlsx(lnPath, &m_lineTable, &err) && !err.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("线路对照表错误", "Line Lookup Table Error"), err);
    }
    m_listEntryCount = countListFileEntries(lsPath);
}

void TimetableImportTab::ensureTpf3BridgeDir(bool allowManualPrompt) {
    if (!m_cfg.tpf3BridgeDir.isEmpty() && QFileInfo(m_cfg.tpf3BridgeDir).isDir() &&
        !isLegacyTpf3BridgeDir(m_cfg.tpf3BridgeDir)) {
        const auto cands = collectTpf3BridgeCandidates();
        const QString canonCur = QFileInfo(m_cfg.tpf3BridgeDir).canonicalFilePath();
        for (const auto& c : cands) {
            if (!canonCur.isEmpty() &&
                QFileInfo(c.path).canonicalFilePath().compare(canonCur, Qt::CaseInsensitive) == 0) {
                if (m_cfg.tpf3SteamUser != c.account) {
                    m_cfg.tpf3SteamUser = c.account;
                    saveToProjectFile();
                }
                break;
            }
        }
        return;
    }

    QString pickedAcc;
    const QString detected = chooseBestTpf3BridgeDir(m_cfg.tpf3SteamUser, &pickedAcc);
    if (!detected.isEmpty()) {
        m_cfg.tpf3BridgeDir = detected;
        m_cfg.tpf3SteamUser = pickedAcc;
        m_probeOk = false;
        m_probeSaveId.clear();
        m_probeCycleSec = 0;
        saveToProjectFile();
        return;
    }

    if (allowManualPrompt) {
        QMessageBox::information(
            this, tpft::i18n::tr("未找到桥接目录", "Bridge Folder Not Found"),
            tpft::i18n::tr("未能自动找到狂热运输 3 桥接目录（local/towns_industries/tpf3_timetable_bridge_*.lua）。\n"
                           "请确认已安装 Timetable AutoFill 桥接 Mod 并进入过一次存档，或点击「手动选择桥接目录…」。",
                           "Could not automatically locate the Transport Fever 3 bridge folder "
                           "(local/towns_industries/tpf3_timetable_bridge_*.lua).\n"
                           "Make sure the Timetable AutoFill bridge mod is installed and you have loaded a saved game "
                           "at least once, or click “Select Bridge Folder Manually…”."));
    }
}

void TimetableImportTab::startBridgeProbe(bool silent) {
    m_probeSilent = silent;
    if (!isTpf3() || m_cfg.tpf3BridgeDir.isEmpty() || !QFileInfo(m_cfg.tpf3BridgeDir).isDir()) {
        m_probeOk = false;
        updateApplyStatusBanner();
        return;
    }

    m_probeToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (!writeTpf3ProbeFile(m_cfg.tpf3BridgeDir, m_probeToken)) {
        m_probeOk = false;
        updateApplyStatusBanner();
        return;
    }

    if (!m_probePollTimer) {
        m_probePollTimer = new QTimer(this);
        m_probePollTimer->setInterval(250);
        connect(m_probePollTimer, &QTimer::timeout, this, &TimetableImportTab::pollBridgeProbe);
    }
    m_probeStepsLeft = 20;  // 20 * 250ms = 5s
    m_probePollTimer->start();

    if (!silent) {
        m_targetBtn->setEnabled(false);
        m_targetBtn->setText(tpft::i18n::tr("检测中…", "Detecting…"));
    }
}

void TimetableImportTab::pollBridgeProbe() {
    if (!isTpf3()) {
        if (m_probePollTimer) m_probePollTimer->stop();
        m_targetBtn->setEnabled(true);
        return;
    }

    Tpf3ProbeResult pr;
    if (readTpf3ProbeResult(m_cfg.tpf3BridgeDir, &pr) && pr.token == m_probeToken) {
        m_probePollTimer->stop();
        const bool changed = !m_probeOk || pr.saveId != m_probeSaveId || pr.cycleSec != m_probeCycleSec;
        m_applyReceipt = pr.applyReceipt;
        m_probeOk = true;
        m_probeSaveId = pr.saveId;
        m_probeCycleSec = pr.cycleSec;
        m_targetBtn->setEnabled(true);
        if (changed || !m_probeSilent) {
            refreshUiState();
        } else {
            updateApplyStatusBanner();
        }
        return;
    }

    if (--m_probeStepsLeft <= 0) {
        m_probeOk = false;
        m_probePollTimer->stop();
        m_targetBtn->setEnabled(true);
        refreshUiState();
        if (!m_probeSilent) {
            QMessageBox::information(
                this, tpft::i18n::tr("未检测到游戏", "Game Not Detected"),
                tpft::i18n::tr("已向游戏发送刷新请求，但游戏内未响应。\n"
                               "请确认游戏正在运行、已进入存档，且已启用新版桥接 Mod。\n"
                               "当前显示的是上次导出的数据信息。",
                               "The game did not respond to the refresh request.\n"
                               "Make sure the game is running, a saved game is loaded, and the latest bridge mod is enabled.\n"
                               "The information currently displayed comes from the last export."));
        }
    }
}

void TimetableImportTab::updateElidedPathLabels() {
    auto setElided = [](QLabel* lbl, const QString& full) {
        if (!lbl) return;
        const int avail = lbl->width() > 40 ? (lbl->width() - 22) : 380;
        lbl->setText(QFontMetrics(lbl->font()).elidedText(full, Qt::ElideMiddle, avail));
        lbl->setToolTip(full);
    };

    const QString workDisplay = m_cfg.workDir.isEmpty()
        ? tpft::i18n::tr("未设置", "Not Set")
        : QDir::toNativeSeparators(m_cfg.workDir);
    setElided(m_workDirBox, workDisplay);

    if (isTpf3()) {
        GameExportSnapshot snap;
        bool hasExport = false;
        if (!m_cfg.tpf3BridgeDir.isEmpty()) {
            hasExport = readTpf3GameExport(
                tpf3BridgeFilePath(m_cfg.tpf3BridgeDir, QStringLiteral("export")), &snap, nullptr);
        }
        const QString saveDisplay = (m_probeOk && !m_probeSaveId.isEmpty())
            ? m_probeSaveId
            : (hasExport && !snap.saveId.isEmpty()
                   ? snap.saveId
                   : tpft::i18n::tr("未读取（请启动游戏后点击刷新）", "Not Detected (start the game and click Refresh)"));
        setElided(m_targetBox, saveDisplay);

        const int cycleSec = (m_probeOk && m_probeCycleSec > 0) ? m_probeCycleSec : (hasExport ? snap.cycleSec : 0);
        m_tpf3OrigCycleLabel->setText(
            cycleSec > 0 ? tpft::i18n::tr("原存档：%1", "Original Save: %1").arg(formatCycleLabelFromSec(cycleSec))
                         : tpft::i18n::tr("原存档：未读取", "Original Save: Not Detected"));
    } else {
        const QString saveDisplay = m_cfg.tpf2SavePath.isEmpty()
            ? tpft::i18n::tr("未选择存档", "No Saved Game Selected")
            : QDir::toNativeSeparators(m_cfg.tpf2SavePath);
        setElided(m_targetBox, saveDisplay);
    }
}

void TimetableImportTab::updateApplyStatusBanner() {
    m_applyStatusBanner->setVisible(isTpf3());
    if (!isTpf3()) return;

    QString text;
    QString level = QStringLiteral("muted");
    if (!m_probeOk || m_cfg.tpf3BridgeDir.isEmpty()) {
        text = tpft::i18n::tr("等待游戏响应", "Waiting for the game to respond");
    } else if (m_applyReceipt.isEmpty()) {
        text = tpft::i18n::tr("桥接 Mod 未返回应用状态，请更新桥接 Mod",
                              "The bridge mod did not report the apply status. Please update the bridge mod.");
        level = QStringLiteral("danger");
    } else if (m_applyReceipt == QStringLiteral("unknown")) {
        text = tpft::i18n::tr("游戏内状态暂不可用", "In-game status temporarily unavailable");
    } else {
        const QString dataFile = tpf3BridgeFilePath(m_cfg.tpf3BridgeDir, QStringLiteral("data"));
        if (!QFileInfo::exists(dataFile)) {
            text = tpft::i18n::tr("尚未生成导入数据", "No import data generated yet");
        } else {
            const QString rev = readTpf3DataRevision(m_cfg.tpf3BridgeDir);
            if (rev.isEmpty()) {
                text = tpft::i18n::tr("无法读取导入数据版本", "Unable to read the import data version");
                level = QStringLiteral("danger");
            } else if (m_applyReceipt == rev) {
                text = tpft::i18n::tr("已在当前存档应用", "Applied to the current saved game");
                level = QStringLiteral("success");
            } else if (m_applyReceipt == QStringLiteral("partial:") + rev) {
                text = tpft::i18n::tr("部分线路已应用，请查看游戏内导入日志",
                                      "Applied to some lines. Check the in-game import log for details.");
                level = QStringLiteral("warning");
            } else {
                text = tpft::i18n::tr("待应用，请在游戏内打开 AutoFill 窗口点击应用",
                                      "Pending. Open the AutoFill window in the game and click Apply.");
                level = QStringLiteral("warning");
            }
        }
    }

    m_applyStatusBanner->setText(tpft::i18n::tr("桥接同步状态：%1", "Bridge Sync Status: %1").arg(text));
    m_applyStatusBanner->setStyleSheet(bannerStyleForLevel(level));
}

void TimetableImportTab::updatePrimaryActionBar() {
    QString blocker;
    if (m_cfg.workDir.isEmpty() || !QFileInfo(m_cfg.workDir).isDir()) {
        blocker = tpft::i18n::tr("请先选择有效的时刻表工作目录", "Select a valid timetable Root Folder first.");
    } else if (!isTpf3() && (m_cfg.tpf2SavePath.isEmpty() || !QFileInfo::exists(m_cfg.tpf2SavePath))) {
        blocker = tpft::i18n::tr("请先选择存在的狂热运输 2 存档文件 (.sav.lua)",
                                 "Select an existing Transport Fever 2 save file (.sav.lua) first.");
    } else if (isTpf3() && (m_cfg.tpf3BridgeDir.isEmpty() || !QFileInfo(m_cfg.tpf3BridgeDir).isDir())) {
        blocker = tpft::i18n::tr("未检测到狂热运输 3 桥接目录，请点击「刷新」或手动选择",
                                 "Transport Fever 3 bridge folder not detected. Click Refresh or select it manually.");
    } else if (m_stationTable.isEmpty()) {
        blocker = tpft::i18n::tr("站点对照表缺失，请先点击「录入站点 / 线路…」",
                                 "Station lookup table missing. Click “Import Stations / Lines…” first.");
    } else if (m_lineTable.isEmpty() && !m_cfg.allowAddLine) {
        blocker = tpft::i18n::tr("线路对照表缺失（请先录入，或勾选「允许添加线路」以新建线路）",
                                 "Line lookup table missing. Import it first or enable “Allow Adding Lines” to create new lines.");
    } else if (m_listEntryCount < 0) {
        blocker = tpft::i18n::tr("缺少导入列表文件 (*_list.xlsx)，请先点击「生成列表模板」并维护列表",
                                 "Import list (*_list.xlsx) missing. Click “Generate List Template” and fill in the list.");
    } else if (m_listEntryCount == 0) {
        blocker = tpft::i18n::tr("导入列表文件 (*_list.xlsx) 尚无任何线路配置，请编辑后再导入",
                                 "No lines are configured in the import list (*_list.xlsx). Add lines before importing.");
    }

    const bool ready = blocker.isEmpty();
    m_importBtn->setEnabled(ready);
    if (ready) {
        m_actionHintLabel->setText(
            tpft::i18n::tr("✓ 就绪（站点 %1 个 · 线路 %2 条 · 列表 %3 项），点击右侧开始校验并预览变更",
                           "✓ Ready (Stations: %1 · Lines: %2 · List entries: %3). Click the button on the right to validate and preview changes.")
                .arg(m_stationTable.size()).arg(m_lineTable.size()).arg(m_listEntryCount));
        m_actionHintLabel->setStyleSheet(QStringLiteral("color: #15803D; font-weight: 500;"));
    } else {
        m_actionHintLabel->setText(QStringLiteral("⚠ ") + blocker);
        m_actionHintLabel->setStyleSheet(QStringLiteral("color: #B45309; font-weight: 500;"));
    }

    QString btnText;
    switch (m_cfg.clearMode) {
        case 2: btnText = tpft::i18n::tr("按线路表清空后导入", "Clear Listed Timetables and Import"); break;
        case 3: btnText = tpft::i18n::tr("清空全部后导入", "Clear All Timetables and Import"); break;
        default: btnText = tpft::i18n::tr("校验并导入时刻表", "Validate and Import Timetables"); break;
    }
    m_importBtn->setText(btnText);
    m_importBtn->setStyleSheet(m_cfg.clearMode == 3 ? dangerBtnStyle() : primaryBtnStyle());
}

void TimetableImportTab::refreshUiState() {
    updateElidedPathLabels();
    updateApplyStatusBanner();

    if (isTpf3()) {
        if (!(m_probePollTimer && m_probePollTimer->isActive() && !m_probeSilent)) {
            m_targetBtn->setText(tpft::i18n::tr("刷新", "Refresh"));
        }
        const auto cands = collectTpf3BridgeCandidates();
        QStringList accs;
        for (const auto& c : cands) accs << c.account;
        if (accs != m_cachedSteamAccounts || m_steamCombo->count() == 0) {
            m_cachedSteamAccounts = accs;
            QSignalBlocker blk(m_steamCombo);
            m_steamCombo->clear();
            if (cands.isEmpty()) {
                m_steamCombo->addItem(tpft::i18n::tr("未检测到", "Not Detected"), QString());
            } else {
                for (const auto& c : cands) {
                    m_steamCombo->addItem(c.account, c.path);
                }
            }
        }
        {
            QSignalBlocker blk(m_steamCombo);
            int curIdx = -1;
            const QString canonCur = QFileInfo(m_cfg.tpf3BridgeDir).canonicalFilePath();
            for (int i = 0; i < m_steamCombo->count(); ++i) {
                const QString p = m_steamCombo->itemData(i).toString();
                if (!p.isEmpty() && !canonCur.isEmpty() &&
                    QFileInfo(p).canonicalFilePath().compare(canonCur, Qt::CaseInsensitive) == 0) {
                    curIdx = i;
                    break;
                }
            }
            if (curIdx < 0 && cands.isEmpty()) curIdx = 0;
            m_steamCombo->setCurrentIndex(curIdx);
        }
        m_steamCombo->setEnabled(!cands.isEmpty());
    } else {
        m_targetBtn->setText(tpft::i18n::tr("更改…", "Change…"));
    }

    auto setReadiness = [](QLabel* icon, QLabel* status, int state, const QString& text) {
        // state: 1=ok, 0=missing, 2=warn
        if (state == 1) {
            icon->setText(QStringLiteral("✓"));
            icon->setStyleSheet(QStringLiteral("color: #15803D; font-weight: 700;"));
            status->setStyleSheet(QStringLiteral("color: #166534;"));
        } else if (state == 2) {
            icon->setText(QStringLiteral("!"));
            icon->setStyleSheet(QStringLiteral("color: #B45309; font-weight: 700;"));
            status->setStyleSheet(QStringLiteral("color: #92400E;"));
        } else {
            icon->setText(QStringLiteral("✗"));
            icon->setStyleSheet(QStringLiteral("color: #B91C1C; font-weight: 700;"));
            status->setStyleSheet(QStringLiteral("color: #64748B;"));
        }
        status->setText(text);
    };

    const QString prefix = workPrefixForConfig(m_projectConfig.gameVersion, m_cfg);
    const bool hasSt = !m_stationTable.isEmpty();
    const bool hasLn = !m_lineTable.isEmpty();

    setReadiness(
        m_stationIcon, m_stationStatus, hasSt ? 1 : 0,
        hasSt ? tpft::i18n::tr("已就绪（%1 站 · %2_station.xlsx）", "Ready (Stations: %1 · %2_station.xlsx)")
                    .arg(m_stationTable.size()).arg(prefix)
              : tpft::i18n::tr("缺失，请先录入站点对照表", "Missing. Import the station lookup table first."));

    if (hasLn) {
        setReadiness(
            m_lineIcon, m_lineStatus, 1,
            tpft::i18n::tr("已就绪（%1 条线路 · %2_line.xlsx）", "Ready (Lines: %1 · %2_line.xlsx)")
                .arg(m_lineTable.size()).arg(prefix));
    } else if (m_cfg.allowAddLine) {
        setReadiness(
            m_lineIcon, m_lineStatus, 2,
            tpft::i18n::tr("尚未录入（已开启「允许添加线路」，可作为新线路导入）",
                           "Not imported yet. “Allow Adding Lines” is enabled, so lines can be imported as new lines."));
    } else {
        setReadiness(m_lineIcon, m_lineStatus, 0,
                     tpft::i18n::tr("缺失，请先录入线路对照表", "Missing. Import the line lookup table first."));
    }

    if (m_listEntryCount > 0) {
        setReadiness(
            m_listIcon, m_listStatus, 1,
            tpft::i18n::tr("已就绪（已配置 %1 项 · %2_list.xlsx）", "Ready (Entries: %1 · %2_list.xlsx)")
                .arg(m_listEntryCount).arg(prefix));
    } else if (m_listEntryCount == 0) {
        setReadiness(
            m_listIcon, m_listStatus, 2,
            tpft::i18n::tr("模板已存在但暂无线路行，请编辑 %1_list.xlsx",
                           "The template exists but contains no lines. Edit %1_list.xlsx.").arg(prefix));
    } else {
        setReadiness(
            m_listIcon, m_listStatus, 0,
            tpft::i18n::tr("未找到 %1_list.xlsx，请点击右侧生成模板",
                           "%1_list.xlsx not found. Click the button on the right to generate a template.")
                .arg(prefix.isEmpty() ? QStringLiteral("*") : prefix));
    }

    m_lookupBtn->setStyleSheet((!hasSt || (!hasLn && !m_cfg.allowAddLine)) ? primaryBtnStyle() : secondaryBtnStyle());
    m_listTemplateBtn->setText(m_listEntryCount < 0
                                   ? tpft::i18n::tr("生成列表模板", "Generate List Template")
                                   : tpft::i18n::tr("打开列表文件", "Open List File"));

    updatePrimaryActionBar();
}

void TimetableImportTab::onBrowseWorkDir() {
    const QString startDir = m_cfg.workDir.isEmpty() ? m_projectConfig.projectDir : m_cfg.workDir;
    const QString picked = QFileDialog::getExistingDirectory(
        this, tpft::i18n::tr("选择时刻表工作目录", "Select Timetable Root Folder"), startDir);
    if (picked.isEmpty()) return;

    m_cfg.workDir = QDir::cleanPath(QDir::fromNativeSeparators(picked));
    saveToProjectFile();

    // 切换目录后若列表文件缺失则自动生成模板（方便开箱即用）
    const QString lsPath = listFilePath(m_projectConfig.gameVersion, m_cfg);
    bool created = false;
    if (!lsPath.isEmpty()) {
        ensureListTemplateXlsx(lsPath, &created, nullptr);
    }

    reloadLookupTables();
    refreshUiState();
    if (created) {
        QMessageBox::information(
            this, tpft::i18n::tr("已生成列表模板", "List Template Generated"),
            tpft::i18n::tr("未在新目录检测到列表文件，已自动生成模板：\n%1\n\n"
                           "请按行填写「线路 / 文件 / 表单名称」，每行一条线路；表单名称留空表示读取该文件全部工作表。",
                           "No list file was found in the new Root Folder. A template was generated automatically:\n%1\n\n"
                           "Enter the line, file, and sheet name for each line, one line per row. "
                           "Leave the sheet name blank to read all worksheets in the file.")
                .arg(QDir::toNativeSeparators(lsPath)));
    }
}

void TimetableImportTab::onOpenWorkDir() {
    if (m_cfg.workDir.isEmpty() || !QFileInfo(m_cfg.workDir).isDir()) {
        QMessageBox::warning(this, tpft::i18n::tr("目录无效", "Invalid Folder"),
                             tpft::i18n::tr("请先选择有效的工作目录。", "Select a valid Root Folder first."));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(m_cfg.workDir));
}

void TimetableImportTab::onChangeTargetClicked() {
    if (isTpf3()) {
        ensureTpf3BridgeDir(true);
        reloadLookupTables();
        refreshUiState();
        startBridgeProbe(false);
        return;
    }

    const QString startDir = m_cfg.tpf2SavePath.isEmpty()
        ? m_projectConfig.projectDir
        : QFileInfo(m_cfg.tpf2SavePath).absolutePath();
    const QString picked = QFileDialog::getOpenFileName(
        this,
        tpft::i18n::tr("选择狂热运输 2 存档脚本文件 (.sav.lua)", "Select Transport Fever 2 Save Script (.sav.lua)"),
        startDir,
        tpft::i18n::tr("狂热运输 2 存档脚本 (*.sav.lua);;Lua 文件 (*.lua);;所有文件 (*)",
                       "Transport Fever 2 Save Scripts (*.sav.lua);;Lua Files (*.lua);;All Files (*)"));
    if (picked.isEmpty()) return;

    m_cfg.tpf2SavePath = QDir::cleanPath(QDir::fromNativeSeparators(picked));
    saveToProjectFile();
    reloadLookupTables();
    refreshUiState();
}

void TimetableImportTab::onSteamUserChanged(int index) {
    if (!isTpf3() || index < 0) return;
    const QString path = m_steamCombo->itemData(index).toString();
    if (path.isEmpty()) return;

    m_cfg.tpf3SteamUser = m_steamCombo->itemText(index);
    m_cfg.tpf3BridgeDir = QDir::cleanPath(path);
    m_probeOk = false;
    m_probeSaveId.clear();
    m_probeCycleSec = 0;
    saveToProjectFile();
    reloadLookupTables();
    refreshUiState();
    startBridgeProbe(true);
}

void TimetableImportTab::onOpenLookupDialog() {
    if (m_cfg.workDir.isEmpty() || !QFileInfo(m_cfg.workDir).isDir()) {
        QMessageBox::warning(this, tpft::i18n::tr("提示", "Notice"),
                             tpft::i18n::tr("请先选择有效的时刻表工作目录。", "Select a valid timetable Root Folder first."));
        return;
    }
    if (!isTpf3() && (m_cfg.tpf2SavePath.isEmpty() || !QFileInfo::exists(m_cfg.tpf2SavePath))) {
        QMessageBox::warning(this, tpft::i18n::tr("提示", "Notice"),
                             tpft::i18n::tr("请先选择存在的 .sav.lua 存档文件。", "Select an existing .sav.lua save file first."));
        return;
    }
    if (isTpf3() && (m_cfg.tpf3BridgeDir.isEmpty() || !QFileInfo(m_cfg.tpf3BridgeDir).isDir())) {
        QMessageBox::warning(this, tpft::i18n::tr("提示", "Notice"),
                             tpft::i18n::tr("尚未设置狂热运输 3 桥接目录，请先点击「刷新」检测。",
                                            "The Transport Fever 3 bridge folder has not been set. Click Refresh to detect it."));
        return;
    }

    StationLineImportDialog dlg(m_projectConfig.gameVersion, m_cfg, m_stationTable, m_lineTable, this);
    connect(&dlg, &StationLineImportDialog::configChanged, this, [this]() {
        saveToProjectFile();
    });
    connect(&dlg, &StationLineImportDialog::lookupDataUpdated, this, [this]() {
        refreshUiState();
    });
    dlg.exec();
    reloadLookupTables();
    refreshUiState();
}

void TimetableImportTab::onGenerateListTemplate() {
    const QString lsPath = listFilePath(m_projectConfig.gameVersion, m_cfg);
    if (lsPath.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("提示", "Notice"),
                             tpft::i18n::tr("请先确保工作目录和目标存档/桥接目录已设置。",
                                            "Set the Root Folder and the target save file or bridge folder first."));
        return;
    }

    if (QFileInfo::exists(lsPath)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(lsPath));
        return;
    }

    bool created = false;
    QString err;
    if (!ensureListTemplateXlsx(lsPath, &created, &err)) {
        QMessageBox::critical(this, tpft::i18n::tr("生成失败", "Template Generation Failed"), err);
        return;
    }
    reloadLookupTables();
    refreshUiState();
    QMessageBox::information(
        this, tpft::i18n::tr("列表模板已生成", "List Template Generated"),
        tpft::i18n::tr("已生成导入列表模板：\n%1\n\n"
                       "格式说明：从第 2 行起每行配置一条线路，依次填写「线路名称」「文件1」「表单名称」「文件2」「表单名称」…\n"
                       "多个表单名用空格分隔；若需导入文件内全部工作表请留空「表单名称」列。",
                       "Import list template generated:\n%1\n\n"
                       "Starting in row 2, configure one line per row. Enter the columns in this order: "
                       "“Line Name”, “File 1”, “Sheet Name”, “File 2”, “Sheet Name”, …\n"
                       "Separate multiple sheet names with spaces. Leave the “Sheet Name” column blank "
                       "to import all worksheets in the file.")
            .arg(QDir::toNativeSeparators(lsPath)));
}

void TimetableImportTab::onReloadLookupFiles() {
    reloadLookupTables();
    refreshUiState();
}

void TimetableImportTab::onExecuteImport() {
    saveToProjectFile();
    reloadLookupTables();
    refreshUiState();

    // 进度对话框（读取大型 Excel 工作簿时给用户清晰反馈）
    QProgressDialog progress(tpft::i18n::tr("正在读取并校验时刻表文件…", "Reading and validating timetable files…"),
                             QString(), 0, 0, this);
    progress.setWindowTitle(tpft::i18n::tr("校验时刻表", "Validate Timetables"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setCancelButton(nullptr);
    progress.setMinimumDuration(150);

    const QString targetName = isTpf3()
        ? (m_targetBox->toolTip().isEmpty() ? tpft::i18n::tr("狂热运输 3", "Transport Fever 3") : m_targetBox->toolTip())
        : QFileInfo(m_cfg.tpf2SavePath).fileName();

    const TimetableImportPlan plan = prepareTimetableImportPlan(
        m_projectConfig.gameVersion,
        m_cfg,
        m_stationTable,
        m_lineTable,
        targetName,
        [&](int current, int total, const QString& label) {
            progress.setMaximum(total);
            progress.setValue(current);
            progress.setLabelText(label);
            QApplication::processEvents();
        });
    progress.close();

    if (!plan.ok) {
        QMessageBox::warning(this,
                             plan.errorTitle.isEmpty() ? tpft::i18n::tr("校验失败", "Validation Failed") : plan.errorTitle,
                             plan.errorMessage);
        return;
    }

    // 涉及任何更改游戏内内容的操作，统一通过确认对话框完整呈现给用户
    TimetableImportReviewDialog reviewDlg(plan, this);
    if (reviewDlg.exec() != QDialog::Accepted) {
        return;
    }

    // 清空模式 2 的二次警示（可勾选不再提示并自动保存至 .tpft）
    if (m_cfg.clearMode == 2 && m_cfg.warnClearMode2) {
        QMessageBox msgBox(this);
        msgBox.setWindowTitle(tpft::i18n::tr("二次确认", "Confirm Again"));
        msgBox.setIcon(QMessageBox::Warning);
        msgBox.setText(tpft::i18n::tr("该操作会清空 %1_line.xlsx 中所有线路在游戏存档内的原时刻表数据，是否确认继续？",
                                      "This will clear the existing timetables in the saved game for every line listed "
                                      "in %1_line.xlsx. Are you sure you want to continue?")
                           .arg(workPrefixForConfig(m_projectConfig.gameVersion, m_cfg)));
        QPushButton* okBtn = msgBox.addButton(tpft::i18n::tr("确认继续", "Continue"), QMessageBox::AcceptRole);
        msgBox.addButton(tpft::i18n::tr("取消", "Cancel"), QMessageBox::RejectRole);
        msgBox.setDefaultButton(okBtn);
        auto* dontShow = new QCheckBox(tpft::i18n::tr("下次不再提示", "Do Not Show Again"), &msgBox);
        msgBox.setCheckBox(dontShow);
        msgBox.exec();
        if (msgBox.clickedButton() != okBtn) {
            return;
        }
        if (dontShow->isChecked()) {
            m_cfg.warnClearMode2 = false;
            saveToProjectFile();
        }
    }

    const TimetableWriteResult writeRes = executeTimetableImportPlan(m_cfg, m_lineTable, plan);
    if (!writeRes.ok) {
        QMessageBox::critical(this, tpft::i18n::tr("写入失败", "Write Failed"), writeRes.errorMessage);
        return;
    }

    // 汇总完成报告
    QStringList summaryLines;
    if (isTpf3()) {
        if (!writeRes.tpf3DataFilePath.isEmpty()) {
            summaryLines << tpft::i18n::tr("• 已生成狂热运输 3 桥接时刻表数据（%1 条既有线路）：\n  %2\n"
                                           "  进入游戏后打开 AutoFill 窗口，点击「将导入数据应用至时刻表」即可生效。",
                                           "• Transport Fever 3 bridge timetable data generated (existing lines: %1):\n  %2\n"
                                           "  Open the AutoFill window in the game and click “Apply Imported Data to Timetables” "
                                           "to apply the changes.")
                                .arg(writeRes.writtenTimetableLines)
                                .arg(QDir::toNativeSeparators(writeRes.tpf3DataFilePath));
        }
        updateApplyStatusBanner();
        startBridgeProbe(true);
    } else {
        if (!writeRes.backupPath.isEmpty()) {
            if (writeRes.writtenTimetableLines > 0 || m_cfg.clearMode != 1) {
                summaryLines << tpft::i18n::tr("• 已将 %1 条既有线路的时刻表写入存档，并自动生成备份：\n  %2",
                                               "• Timetables written to the saved game (existing lines: %1). "
                                               "A backup was created automatically:\n  %2")
                                    .arg(writeRes.writtenTimetableLines)
                                    .arg(QFileInfo(writeRes.backupPath).fileName());
            } else {
                summaryLines << tpft::i18n::tr("• 已写入存档并自动生成备份：\n  %1",
                                               "• Changes written to the saved game. A backup was created automatically:\n  %1")
                                    .arg(QFileInfo(writeRes.backupPath).fileName());
            }
        }
    }

    if (writeRes.lineSyncStub.reservedStubCalled) {
        summaryLines << QStringLiteral("• ") + writeRes.lineSyncStub.message;
    }
    if (summaryLines.isEmpty()) {
        summaryLines << tpft::i18n::tr("校验与导入流程已完成。", "Validation and import are complete.");
    }

    QMessageBox::information(this, tpft::i18n::tr("导入完成", "Import Complete"), summaryLines.join(QStringLiteral("\n\n")));
}

}  // namespace tpft
