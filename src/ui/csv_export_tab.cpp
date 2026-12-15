#include "ui/csv_export_tab.h"

#include "core/i18n.h"
#include "data/timetable_importer.h"

#include "xlsxcell.h"
#include "xlsxcellrange.h"
#include "xlsxdocument.h"

#include <QCheckBox>
#include <QColor>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSet>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTime>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>
#include <memory>

namespace tpft {

namespace {

bool isWindowsReservedDeviceName(const QString& name) {
    // Strip everything from first '.' onward for reserved device checks (e.g. "CON.txt")
    const qsizetype dotPos = name.indexOf(QLatin1Char('.'));
    const QString base = (dotPos >= 0 ? name.left(dotPos) : name).toUpper();
    if (base == QLatin1String("CON") || base == QLatin1String("PRN") ||
        base == QLatin1String("AUX") || base == QLatin1String("NUL")) {
        return true;
    }
    if (base.size() == 4 &&
        (base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT")))) {
        const QChar d = base[3];
        if (d >= QLatin1Char('1') && d <= QLatin1Char('9')) return true;
    }
    return false;
}

QString formatCellToText(const std::shared_ptr<QXlsx::Cell>& cell) {
    if (!cell) return {};
    if (cell->isDateTime()) {
        const QVariant dv = cell->dateTime();
        if (dv.typeId() == QMetaType::QTime) {
            const QTime t = dv.toTime();
            return t.isValid() ? t.toString(QStringLiteral("HH:mm:ss")) : QString();
        }
        if (dv.typeId() == QMetaType::QDateTime) {
            const QDateTime dt = dv.toDateTime();
            if (!dt.isValid()) return {};
            if (dt.date().year() <= 1900) {
                return dt.time().toString(QStringLiteral("HH:mm:ss"));
            }
            return dt.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        }
        if (dv.typeId() == QMetaType::QDate) {
            const QDate d = dv.toDate();
            return d.isValid() ? d.toString(QStringLiteral("yyyy-MM-dd")) : QString();
        }
    }

    const QVariant v = cell->value();
    if (v.isNull() || !v.isValid()) return {};
    if (v.typeId() == QMetaType::Double || v.typeId() == QMetaType::Float) {
        const double d = v.toDouble();
        if (std::isfinite(d) && std::abs(d) < 1e15 && std::abs(d - std::llround(d)) < 1e-9) {
            return QString::number(static_cast<long long>(std::llround(d)));
        }
        return QString::number(d, 'g', 15);
    }
    return v.toString();
}

QString escapeCsvField(const QString& field) {
    bool needsQuotes = false;
    for (const QChar ch : field) {
        if (ch == QLatin1Char(',') || ch == QLatin1Char('"') ||
            ch == QLatin1Char('\r') || ch == QLatin1Char('\n')) {
            needsQuotes = true;
            break;
        }
    }
    if (!needsQuotes) return field;
    QString escaped = field;
    escaped.replace(QLatin1Char('"'), QLatin1String("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

}  // namespace

bool CsvExportTab::validateSheetFileName(const QString& sheetName, QString* outReason) {
    auto fail = [&](const QString& reason) -> bool {
        if (outReason) *outReason = reason;
        return false;
    };

    const QString trimmed = sheetName.trimmed();
    if (trimmed.isEmpty()) {
        return fail(tpft::i18n::tr("表单名为空或全为空白字符",
                                   "The sheet name is empty or contains only whitespace."));
    }
    if (trimmed == QLatin1String(".") || trimmed == QLatin1String("..")) {
        return fail(tpft::i18n::tr("表单名不能为 \".\" 或 \"..\"",
                                   "The sheet name cannot be \".\" or \"..\"."));
    }
    if (trimmed.endsWith(QLatin1Char('.'))) {
        return fail(tpft::i18n::tr("表单名不能以英文句点 \".\" 结尾（Windows 不允许）",
                                   "The sheet name cannot end with a period (Windows restriction)."));
    }

    static const QString kForbidden = QStringLiteral("<>:\"/\\|?*");
    for (const QChar ch : trimmed) {
        if (ch.unicode() < 0x20) {
            return fail(tpft::i18n::tr("表单名包含不可见控制字符 (0x%1)",
                                       "The sheet name contains a control character (0x%1).")
                            .arg(QString::number(ch.unicode(), 16).toUpper()));
        }
        if (kForbidden.contains(ch)) {
            return fail(tpft::i18n::tr("表单名包含非法文件名字符「%1」",
                                       "The sheet name contains an invalid filename character: \"%1\".")
                            .arg(ch));
        }
    }

    if (isWindowsReservedDeviceName(trimmed)) {
        return fail(tpft::i18n::tr("表单名「%1」属于系统保留设备名，不能作为文件名",
                                   "The sheet name \"%1\" is a reserved device name and cannot be used as a filename.")
                        .arg(trimmed));
    }
    return true;
}

CsvExportTab::CsvExportTab(const ProjectConfig& config,
                           const QJsonObject* preloadedRoot,
                           QWidget* parent)
    : QWidget(parent), m_config(config) {
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(14, 12, 14, 12);
    rootLayout->setSpacing(10);

    auto* titleLbl = new QLabel(
        tpft::i18n::tr("从列表文件 (*_list.xlsx) 批量导出全部表单为 UTF-8 CSV",
                       "Batch CSV Export from List File (*_list.xlsx)"), this);
    titleLbl->setStyleSheet(QStringLiteral("font-size: 15px; font-weight: bold; color: #0F172A;"));
    rootLayout->addWidget(titleLbl);

    auto* descLbl = new QLabel(
        tpft::i18n::tr(
            "按 *_list.xlsx 中的（文件列, 表单列）映射，仅导出列表中指定的表单为 UTF-8 编码 .csv 文件（表单列留空时导出该工作簿全部表单）。"
            "若存在缺失文件、指定表单不存在、表单名不能作为文件名或跨文件重名冲突，将明确报错并中止导出。",
            "Export the sheets specified by the file and sheet columns in *_list.xlsx as UTF-8 CSV files. "
            "Leave the sheet column blank to export all sheets in a workbook. "
            "Export stops with an error if a file or specified sheet is missing, a sheet name is invalid "
            "as a filename, or sheet names conflict across workbooks."),
        this);
    descLbl->setWordWrap(true);
    descLbl->setStyleSheet(QStringLiteral("color: #475569; font-size: 12px;"));
    rootLayout->addWidget(descLbl);

    auto* cfgGroup = new QGroupBox(tpft::i18n::tr("路径与导出设置", "Paths and Export Settings"), this);
    auto* grid = new QGridLayout(cfgGroup);
    grid->setContentsMargins(10, 10, 10, 10);
    grid->setSpacing(8);

    grid->addWidget(new QLabel(tpft::i18n::tr("列表文件：", "List File (*_list.xlsx):"), cfgGroup), 0, 0);
    m_listPathEdit = new QLineEdit(cfgGroup);
    m_listPathEdit->setPlaceholderText(tpft::i18n::tr("选择 *_list.xlsx 列表文件...",
                                                     "Select a list file (*_list.xlsx)..."));
    auto* browseListBtn = new QPushButton(tpft::i18n::tr("浏览...", "Browse..."), cfgGroup);
    m_scanBtn = new QPushButton(tpft::i18n::tr("扫描预览", "Scan Preview"), cfgGroup);
    grid->addWidget(m_listPathEdit, 0, 1);
    grid->addWidget(browseListBtn, 0, 2);
    grid->addWidget(m_scanBtn, 0, 3);

    grid->addWidget(new QLabel(tpft::i18n::tr("输出目录：", "Output Folder:"), cfgGroup), 1, 0);
    m_outputDirEdit = new QLineEdit(cfgGroup);
    m_outputDirEdit->setPlaceholderText(tpft::i18n::tr("选择生成的 UTF-8 CSV 存放目录...",
                                                      "Select an output folder for UTF-8 CSV files..."));
    auto* browseOutBtn = new QPushButton(tpft::i18n::tr("浏览...", "Browse..."), cfgGroup);
    auto* sameDirBtn = new QPushButton(tpft::i18n::tr("同列表目录", "Same as List Folder"), cfgGroup);
    auto* openOutBtn = new QPushButton(tpft::i18n::tr("打开目录", "Open Folder"), cfgGroup);
    grid->addWidget(m_outputDirEdit, 1, 1);
    grid->addWidget(browseOutBtn, 1, 2);
    grid->addWidget(sameDirBtn, 1, 3);
    grid->addWidget(openOutBtn, 1, 4);

    auto* actionRow = new QHBoxLayout();
    m_bomCheck = new QCheckBox(
        tpft::i18n::tr("写入 UTF-8 BOM（便于 Excel 直接双击打开不乱码）",
                       "Write UTF-8 BOM (helps Excel display text correctly when opening CSV files directly)"),
        cfgGroup);
    m_bomCheck->setChecked(false);
    m_exportBtn = new QPushButton(tpft::i18n::tr("生成全部 UTF-8 CSV", "Generate All UTF-8 CSVs"), cfgGroup);
    m_exportBtn->setMinimumHeight(32);
    m_exportBtn->setStyleSheet(QStringLiteral(
        "QPushButton { background: #2563EB; color: white; font-weight: bold; border-radius: 4px; padding: 4px 16px; }"
        "QPushButton:hover { background: #1D4ED8; }"
        "QPushButton:disabled { background: #94A3B8; }"));
    actionRow->addWidget(m_bomCheck);
    actionRow->addStretch();
    actionRow->addWidget(m_exportBtn);
    grid->addLayout(actionRow, 2, 0, 1, 5);
    grid->setColumnStretch(1, 1);

    rootLayout->addWidget(cfgGroup);

    m_summaryLabel = new QLabel(
        tpft::i18n::tr("请选择 *_list.xlsx 并点击「扫描预览」。",
                       "Select a *_list.xlsx file and click \"Scan Preview\"."), this);
    m_summaryLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: bold; color: #334155;"));
    rootLayout->addWidget(m_summaryLabel);

    m_previewTable = new QTableWidget(0, 4, this);
    m_previewTable->setHorizontalHeaderLabels({
        tpft::i18n::tr("来源 XLSX", "Source XLSX"),
        tpft::i18n::tr("表单名称", "Sheet Name"),
        tpft::i18n::tr("目标 CSV 文件名", "Target CSV Filename"),
        tpft::i18n::tr("校验状态", "Validation Status")
    });
    m_previewTable->verticalHeader()->setVisible(false);
    m_previewTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_previewTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_previewTable->setAlternatingRowColors(true);
    m_previewTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_previewTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_previewTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_previewTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_previewTable->setColumnWidth(0, 220);
    m_previewTable->setColumnWidth(1, 180);
    m_previewTable->setColumnWidth(2, 200);
    rootLayout->addWidget(m_previewTable, 2);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setMaximumHeight(130);
    m_logView->setPlaceholderText(tpft::i18n::tr("扫描与转换日志将显示在这里...",
                                                "Scan and conversion logs will appear here..."));
    rootLayout->addWidget(m_logView, 1);

    connect(browseListBtn, &QPushButton::clicked, this, &CsvExportTab::onBrowseListFile);
    connect(browseOutBtn, &QPushButton::clicked, this, &CsvExportTab::onBrowseOutputDir);
    connect(sameDirBtn, &QPushButton::clicked, this, &CsvExportTab::onUseListDirAsOutput);
    connect(openOutBtn, &QPushButton::clicked, this, &CsvExportTab::onOpenOutputDir);
    connect(m_scanBtn, &QPushButton::clicked, this, &CsvExportTab::onScanListClicked);
    connect(m_exportBtn, &QPushButton::clicked, this, &CsvExportTab::onExportAllCsvClicked);

    initDefaultPaths(preloadedRoot);
    if (!m_listPathEdit->text().trimmed().isEmpty() && QFileInfo::exists(m_listPathEdit->text().trimmed())) {
        scanListFile(false);
    }
}

void CsvExportTab::initDefaultPaths(const QJsonObject* preloadedRoot) {
    QJsonObject importObj;
    if (preloadedRoot && preloadedRoot->contains(QStringLiteral("timetableImport")) &&
        preloadedRoot->value(QStringLiteral("timetableImport")).isObject()) {
        importObj = preloadedRoot->value(QStringLiteral("timetableImport")).toObject();
    } else if (!m_config.projectFilePath.isEmpty()) {
        QFile f(m_config.projectFilePath);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
            if (doc.isObject() && doc.object().value(QStringLiteral("timetableImport")).isObject()) {
                importObj = doc.object().value(QStringLiteral("timetableImport")).toObject();
            }
        }
    }

    const TimetableImportConfig importCfg = TimetableImportConfig::fromJson(importObj, m_config);
    const QString defaultList = listFilePath(m_config.gameVersion, importCfg);
    if (!defaultList.isEmpty()) {
        m_listPathEdit->setText(QDir::toNativeSeparators(defaultList));
        m_outputDirEdit->setText(QDir::toNativeSeparators(
            QDir(QFileInfo(defaultList).absolutePath()).filePath(QStringLiteral("csv_out"))));
    } else if (!m_config.projectDir.isEmpty()) {
        m_outputDirEdit->setText(QDir::toNativeSeparators(
            QDir(m_config.projectDir).filePath(QStringLiteral("csv_out"))));
    }
}

void CsvExportTab::onBrowseListFile() {
    const QString startDir = !m_listPathEdit->text().trimmed().isEmpty()
        ? QFileInfo(m_listPathEdit->text().trimmed()).absolutePath()
        : m_config.projectDir;
    const QString chosen = QFileDialog::getOpenFileName(
        this,
        tpft::i18n::tr("选择列表文件 (*_list.xlsx)", "Select List File (*_list.xlsx)"),
        startDir,
        tpft::i18n::tr("Excel 列表文件 (*.xlsx)", "Excel List Files (*.xlsx)"));
    if (chosen.isEmpty()) return;
    m_listPathEdit->setText(QDir::toNativeSeparators(chosen));
    if (m_outputDirEdit->text().trimmed().isEmpty()) {
        m_outputDirEdit->setText(QDir::toNativeSeparators(
            QDir(QFileInfo(chosen).absolutePath()).filePath(QStringLiteral("csv_out"))));
    }
    scanListFile(false);
}

void CsvExportTab::onBrowseOutputDir() {
    const QString startDir = !m_outputDirEdit->text().trimmed().isEmpty()
        ? m_outputDirEdit->text().trimmed()
        : m_config.projectDir;
    const QString dir = QFileDialog::getExistingDirectory(
        this, tpft::i18n::tr("选择 CSV 输出目录", "Select CSV Output Folder"), startDir);
    if (!dir.isEmpty()) {
        m_outputDirEdit->setText(QDir::toNativeSeparators(dir));
    }
}

void CsvExportTab::onUseListDirAsOutput() {
    const QString listPath = m_listPathEdit->text().trimmed();
    if (listPath.isEmpty()) return;
    m_outputDirEdit->setText(QDir::toNativeSeparators(QFileInfo(listPath).absolutePath()));
}

void CsvExportTab::onOpenOutputDir() {
    const QString dirPath = m_outputDirEdit->text().trimmed();
    if (dirPath.isEmpty()) return;
    QDir().mkpath(dirPath);
    QDesktopServices::openUrl(QUrl::fromLocalFile(QDir(dirPath).absolutePath()));
}

void CsvExportTab::onScanListClicked() {
    scanListFile(true);
}

void CsvExportTab::appendLog(const QString& line) {
    if (m_logView) m_logView->appendPlainText(line);
}

bool CsvExportTab::scanListFile(bool showMessageOnError) {
    m_tasks.clear();
    m_scanErrors.clear();
    m_logView->clear();

    const QString listPath = m_listPathEdit->text().trimmed();
    if (listPath.isEmpty()) {
        m_scanErrors.push_back(tpft::i18n::tr("尚未指定列表文件 (*_list.xlsx)。",
                                              "No list file (*_list.xlsx) has been specified."));
    } else if (!QFileInfo::exists(listPath)) {
        m_scanErrors.push_back(tpft::i18n::tr("列表文件不存在：%1", "List file does not exist: %1")
                                   .arg(QDir::toNativeSeparators(listPath)));
    } else {
        QXlsx::Document listDoc(listPath);
        if (!listDoc.load()) {
            m_scanErrors.push_back(
                tpft::i18n::tr("无法打开列表文件（可能损坏或被占用）：%1",
                               "Cannot open the list file (it may be corrupted or in use): %1")
                    .arg(QDir::toNativeSeparators(listPath)));
        } else {
            const QDir baseDir(QFileInfo(listPath).absolutePath());
            struct RawFileSheetRef {
                int row = 0;
                QString lineName;
                QString absPath;
                QString dispName;
                QString requestedSheet;  // empty => all sheets in this workbook (same as timetable_importer)
            };
            QVector<RawFileSheetRef> rawRefs;
            QSet<QString> reportedBadFiles;

            for (int r = 2;; ++r) {
                const QVariant lineVar = listDoc.read(r, 1);
                if (lineVar.isNull() || lineVar.toString().trimmed().isEmpty()) break;
                const QString lineName = lineVar.toString().trimmed();

                for (int col = 2;; col += 2) {
                    const QVariant fileVar = listDoc.read(r, col);
                    if (fileVar.isNull() || fileVar.toString().trimmed().isEmpty()) break;
                    const QString rawRef = fileVar.toString().trimmed();
                    const QString absPath = QDir::cleanPath(
                        QFileInfo(rawRef).isAbsolute() ? rawRef : baseDir.filePath(rawRef));
                    const QString normFileKey = absPath.toLower();

                    if (!QFileInfo::exists(absPath)) {
                        if (!reportedBadFiles.contains(normFileKey)) {
                            reportedBadFiles.insert(normFileKey);
                            CsvSheetTask errTask;
                            errTask.sourceXlsxPath = absPath;
                            errTask.sourceDisplayName = rawRef;
                            errTask.ok = false;
                            errTask.errorReason = tpft::i18n::tr(
                                "第 %1 行（线路「%2」）引用的文件不存在",
                                "Row %1 (line \"%2\") references a file that does not exist")
                                                      .arg(r).arg(lineName);
                            m_tasks.push_back(errTask);
                            m_scanErrors.push_back(tpft::i18n::tr("%1：%2", "%1: %2")
                                                       .arg(errTask.errorReason, QDir::toNativeSeparators(absPath)));
                        }
                        continue;
                    }
                    if (QFileInfo(absPath).suffix().compare(QStringLiteral("xlsx"), Qt::CaseInsensitive) != 0) {
                        if (!reportedBadFiles.contains(normFileKey)) {
                            reportedBadFiles.insert(normFileKey);
                            CsvSheetTask errTask;
                            errTask.sourceXlsxPath = absPath;
                            errTask.sourceDisplayName = rawRef;
                            errTask.ok = false;
                            errTask.errorReason = tpft::i18n::tr(
                                "第 %1 行引用的文件不是 .xlsx 格式",
                                "Row %1 references a file that is not in .xlsx format").arg(r);
                            m_tasks.push_back(errTask);
                            m_scanErrors.push_back(tpft::i18n::tr("%1：%2", "%1: %2").arg(errTask.errorReason, rawRef));
                        }
                        continue;
                    }

                    const QVariant sheetVar = listDoc.read(r, col + 1);
                    if (sheetVar.isNull() || sheetVar.toString().trimmed().isEmpty()) {
                        rawRefs.push_back({r, lineName, absPath, rawRef, QString()});
                    } else {
                        const QStringList sheets = sheetVar.toString().trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                        for (const QString& sh : sheets) {
                            rawRefs.push_back({r, lineName, absPath, rawRef, sh.trimmed()});
                        }
                    }
                }
            }

            if (rawRefs.isEmpty() && m_scanErrors.isEmpty()) {
                m_scanErrors.push_back(
                    tpft::i18n::tr("列表文件中未找到任何有效的 .xlsx 文件与表单配置。",
                                   "No valid .xlsx file and sheet mappings were found in the list file."));
            }

            // Cache workbook sheet lists so each .xlsx is opened only once during scan
            struct CachedWbSheets {
                bool loaded = false;
                QStringList sheetOrder;
                QHash<QString, QString> trimmedToActual;
            };
            QHash<QString, CachedWbSheets> wbCache;
            for (const auto& ref : rawRefs) {
                const QString normFileKey = ref.absPath.toLower();
                if (wbCache.contains(normFileKey)) continue;
                CachedWbSheets cw;
                QXlsx::Document doc(ref.absPath);
                if (doc.load()) {
                    cw.loaded = true;
                    cw.sheetOrder = doc.sheetNames();
                    for (const QString& sh : cw.sheetOrder) {
                        cw.trimmedToActual.insert(sh.trimmed(), sh);
                    }
                }
                wbCache.insert(normFileKey, std::move(cw));
            }

            // Expand references according to list's exact sheet selection & validate
            QSet<QString> seenFileSheetPairs;         // lower(filePath) + "|" + actualSheet
            QHash<QString, int> firstTaskByLowerSheet; // lower(sheetName) -> index in m_tasks
            for (const auto& ref : rawRefs) {
                const QString normFileKey = ref.absPath.toLower();
                const CachedWbSheets& cw = wbCache[normFileKey];
                if (!cw.loaded) {
                    if (!reportedBadFiles.contains(normFileKey)) {
                        reportedBadFiles.insert(normFileKey);
                        CsvSheetTask errTask;
                        errTask.sourceXlsxPath = ref.absPath;
                        errTask.sourceDisplayName = ref.dispName;
                        errTask.ok = false;
                        errTask.errorReason = tpft::i18n::tr(
                            "无法读取 .xlsx 文件（可能损坏或被占用）",
                            "Cannot read the .xlsx file (it may be corrupted or in use).");
                        m_tasks.push_back(errTask);
                        m_scanErrors.push_back(tpft::i18n::tr("无法读取文件「%1」", "Cannot read file \"%1\".")
                                                   .arg(ref.dispName));
                    }
                    continue;
                }

                QStringList targetSheets;
                if (ref.requestedSheet.isEmpty()) {
                    if (cw.sheetOrder.isEmpty()) {
                        CsvSheetTask errTask;
                        errTask.sourceXlsxPath = ref.absPath;
                        errTask.sourceDisplayName = ref.dispName;
                        errTask.ok = false;
                        errTask.errorReason = tpft::i18n::tr("该工作簿不包含任何表单",
                                                            "This workbook contains no sheets.");
                        m_tasks.push_back(errTask);
                        m_scanErrors.push_back(tpft::i18n::tr("文件「%1」不包含任何表单",
                                                              "File \"%1\" contains no sheets.")
                                                   .arg(ref.dispName));
                        continue;
                    }
                    targetSheets = cw.sheetOrder;
                } else {
                    if (!cw.trimmedToActual.contains(ref.requestedSheet)) {
                        const QString pairKey = normFileKey + QStringLiteral("|__missing__|") + ref.requestedSheet;
                        if (!seenFileSheetPairs.contains(pairKey)) {
                            seenFileSheetPairs.insert(pairKey);
                            CsvSheetTask errTask;
                            errTask.sourceXlsxPath = ref.absPath;
                            errTask.sourceDisplayName = ref.dispName;
                            errTask.sheetName = ref.requestedSheet;
                            errTask.ok = false;
                            errTask.errorReason = tpft::i18n::tr(
                                "第 %1 行（线路「%2」）指定的表单在工作簿中不存在",
                                "The sheet specified in row %1 (line \"%2\") does not exist in the workbook.")
                                                      .arg(ref.row).arg(ref.lineName);
                            m_tasks.push_back(errTask);
                            m_scanErrors.push_back(
                                tpft::i18n::tr("文件「%1」中不存在列表第 %2 行指定的表单「%3」",
                                               "File \"%1\" does not contain sheet \"%3\" specified in row %2 of the list.")
                                    .arg(ref.dispName).arg(ref.row).arg(ref.requestedSheet));
                        }
                        continue;
                    }
                    targetSheets.push_back(cw.trimmedToActual.value(ref.requestedSheet));
                }

                for (const QString& sh : targetSheets) {
                    const QString pairKey = normFileKey + QLatin1Char('|') + sh;
                    if (seenFileSheetPairs.contains(pairKey)) continue;
                    seenFileSheetPairs.insert(pairKey);

                    const QString cleanSheetName = sh.trimmed();
                    CsvSheetTask t;
                    t.sourceXlsxPath = ref.absPath;
                    t.sourceDisplayName = ref.dispName;
                    t.sheetName = sh;
                    t.targetCsvName = cleanSheetName + QStringLiteral(".csv");

                    QString invalidReason;
                    if (!validateSheetFileName(cleanSheetName, &invalidReason)) {
                        t.ok = false;
                        t.errorReason = invalidReason;
                        m_scanErrors.push_back(
                            tpft::i18n::tr("文件「%1」表单「%2」不能作为文件名：%3",
                                           "File \"%1\": sheet name \"%2\" cannot be used as a filename: %3")
                                .arg(ref.dispName, sh, invalidReason));
                    } else {
                        const QString lowerKey = cleanSheetName.toLower();
                        if (firstTaskByLowerSheet.contains(lowerKey)) {
                            const int prevIdx = firstTaskByLowerSheet.value(lowerKey);
                            const QString conflictMsg = tpft::i18n::tr(
                                "与「%1」中的表单「%2」同名，输出到同目录会冲突",
                                "The name matches sheet \"%2\" in \"%1\", causing a conflict in the output folder.")
                                                            .arg(m_tasks[prevIdx].sourceDisplayName, m_tasks[prevIdx].sheetName);
                            t.ok = false;
                            t.errorReason = conflictMsg;
                            m_scanErrors.push_back(
                                tpft::i18n::tr("表单重名冲突：「%1」中的「%2」%3",
                                               "Duplicate sheet name: \"%2\" in \"%1\". %3")
                                    .arg(ref.dispName, sh, conflictMsg));
                        } else {
                            t.ok = true;
                            firstTaskByLowerSheet.insert(lowerKey, static_cast<int>(m_tasks.size()));
                        }
                    }
                    m_tasks.push_back(std::move(t));
                }
            }
        }
    }

    refreshPreviewTable();
    appendLog(tpft::i18n::tr("扫描完成：共检测到 %1 项，错误 %2 项。",
                             "Scan complete. Items found: %1. Errors: %2.")
                  .arg(m_tasks.size()).arg(m_scanErrors.size()));
    for (const QString& err : m_scanErrors) {
        appendLog(tpft::i18n::tr("  [错误] %1", "  [Error] %1").arg(err));
    }

    if (!m_scanErrors.isEmpty() && showMessageOnError) {
        QMessageBox::warning(
            this,
            tpft::i18n::tr("扫描发现错误", "Scan Errors"),
            tpft::i18n::tr("扫描列表文件时发现 %1 项问题，必须修复后才能生成 CSV：\n\n• %2",
                           "The scan found %1 issue(s) in the list file. Fix them before generating CSV files:\n\n• %2")
                .arg(m_scanErrors.size())
                .arg(m_scanErrors.join(QStringLiteral("\n• "))));
    }
    return m_scanErrors.isEmpty() && !m_tasks.isEmpty();
}

void CsvExportTab::refreshPreviewTable() {
    m_previewTable->setRowCount(static_cast<int>(m_tasks.size()));
    int okCount = 0;
    int errCount = 0;

    for (int i = 0; i < m_tasks.size(); ++i) {
        const CsvSheetTask& t = m_tasks[i];
        auto* srcItem = new QTableWidgetItem(t.sourceDisplayName);
        auto* shItem = new QTableWidgetItem(t.sheetName);
        auto* csvItem = new QTableWidgetItem(t.ok ? t.targetCsvName : QStringLiteral("—"));
        auto* stItem = new QTableWidgetItem(t.ok ? tpft::i18n::tr("✓ 就绪", "✓ Ready")
                                               : (QStringLiteral("✗ ") + t.errorReason));

        if (t.ok) {
            ++okCount;
            stItem->setForeground(QColor(QStringLiteral("#15803D")));
        } else {
            ++errCount;
            const QColor errBg(QStringLiteral("#FEF2F2"));
            const QColor errFg(QStringLiteral("#B91C1C"));
            for (auto* it : {srcItem, shItem, csvItem, stItem}) {
                it->setBackground(errBg);
                it->setForeground(errFg);
            }
        }

        m_previewTable->setItem(i, 0, srcItem);
        m_previewTable->setItem(i, 1, shItem);
        m_previewTable->setItem(i, 2, csvItem);
        m_previewTable->setItem(i, 3, stItem);
    }

    if (m_tasks.isEmpty() && m_scanErrors.isEmpty()) {
        m_summaryLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: bold; color: #334155;"));
        m_summaryLabel->setText(tpft::i18n::tr("尚未扫描列表文件。", "The list file has not been scanned yet."));
    } else if (m_scanErrors.isEmpty()) {
        m_summaryLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: bold; color: #15803D;"));
        m_summaryLabel->setText(
            tpft::i18n::tr("✓ 校验通过：共 %1 个表单就绪，可全部导出为 UTF-8 CSV。",
                           "✓ Validation passed. Sheets ready for UTF-8 CSV export: %1.")
                .arg(okCount));
    } else {
        m_summaryLabel->setStyleSheet(QStringLiteral("font-size: 12px; font-weight: bold; color: #B91C1C;"));
        m_summaryLabel->setText(
            tpft::i18n::tr("✗ 校验未通过：%1 项就绪，%2 项错误（请修复非法表单名/冲突/缺失文件后再导出）。",
                           "✗ Validation failed. Ready: %1. Errors: %2. "
                           "Fix invalid sheet names, naming conflicts, or missing files before exporting.")
                .arg(okCount).arg(errCount > 0 ? errCount : m_scanErrors.size()));
    }
}

void CsvExportTab::onExportAllCsvClicked() {
    // Always re-scan fresh before writing so external edits are caught strictly
    if (!scanListFile(false)) {
        QMessageBox::critical(
            this,
            tpft::i18n::tr("无法生成 CSV（校验失败）", "Cannot Generate CSV Files (Validation Failed)"),
            tpft::i18n::tr("发现以下 %1 项错误，已中止生成（未写入任何 CSV 文件）：\n\n• %2",
                           "Export stopped because of the following %1 error(s). No CSV files were written:\n\n• %2")
                .arg(m_scanErrors.size())
                .arg(m_scanErrors.join(QStringLiteral("\n• "))));
        return;
    }

    const QString outDirPath = m_outputDirEdit->text().trimmed();
    if (outDirPath.isEmpty()) {
        QMessageBox::warning(this, tpft::i18n::tr("未指定输出目录", "No Output Folder Specified"),
                             tpft::i18n::tr("请先选择 CSV 输出目录。", "Select a CSV output folder first."));
        return;
    }
    QDir outDir(outDirPath);
    if (!outDir.exists() && !outDir.mkpath(QStringLiteral("."))) {
        QMessageBox::critical(this, tpft::i18n::tr("创建目录失败", "Failed to Create Folder"),
                              tpft::i18n::tr("无法创建输出目录：%1", "Cannot create output folder: %1")
                                  .arg(QDir::toNativeSeparators(outDirPath)));
        return;
    }

    // Group tasks by sourceXlsxPath so each workbook is loaded only once
    QStringList fileOrder;
    QHash<QString, QVector<int>> tasksByFile;
    for (int i = 0; i < m_tasks.size(); ++i) {
        const QString& p = m_tasks[i].sourceXlsxPath;
        if (!tasksByFile.contains(p)) fileOrder.push_back(p);
        tasksByFile[p].push_back(i);
    }

    const bool writeBom = m_bomCheck && m_bomCheck->isChecked();
    int writtenCount = 0;
    QStringList writeErrors;

    for (const QString& xlsxPath : fileOrder) {
        QXlsx::Document doc(xlsxPath);
        if (!doc.load()) {
            writeErrors.push_back(tpft::i18n::tr("无法打开工作簿：%1", "Cannot open workbook: %1")
                                      .arg(QDir::toNativeSeparators(xlsxPath)));
            continue;
        }
        for (const int idx : tasksByFile.value(xlsxPath)) {
            const CsvSheetTask& t = m_tasks[idx];
            if (!doc.selectSheet(t.sheetName)) {
                writeErrors.push_back(tpft::i18n::tr("无法切换到表单「%1」（%2）",
                                                     "Cannot select sheet \"%1\" in \"%2\".")
                                          .arg(t.sheetName, t.sourceDisplayName));
                continue;
            }

            const QString outPath = outDir.filePath(t.targetCsvName);
            QFile outFile(outPath);
            if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                writeErrors.push_back(tpft::i18n::tr("无法写入文件「%1」：%2", "Cannot write file \"%1\": %2")
                                          .arg(QDir::toNativeSeparators(outPath), outFile.errorString()));
                continue;
            }

            if (writeBom) {
                outFile.write("\xEF\xBB\xBF", 3);
            }

            const QXlsx::CellRange dim = doc.dimension();
            if (dim.isValid()) {
                for (int r = 1; r <= dim.lastRow(); ++r) {
                    QStringList rowFields;
                    rowFields.reserve(dim.lastColumn());
                    for (int c = 1; c <= dim.lastColumn(); ++c) {
                        rowFields.push_back(escapeCsvField(formatCellToText(doc.cellAt(r, c))));
                    }
                    const QByteArray lineBytes = (rowFields.join(QLatin1Char(',')) + QLatin1Char('\n')).toUtf8();
                    outFile.write(lineBytes);
                }
            }
            outFile.close();
            ++writtenCount;
            appendLog(tpft::i18n::tr("  [已生成] %1  ←  %2 [%3]", "  [Generated] %1  ←  %2 [%3]")
                          .arg(t.targetCsvName, t.sourceDisplayName, t.sheetName));
        }
    }

    if (!writeErrors.isEmpty()) {
        QMessageBox::critical(
            this,
            tpft::i18n::tr("部分文件写入失败", "Some Files Could Not Be Written"),
            tpft::i18n::tr("已成功生成 %1 个 CSV，但有 %2 项写入失败：\n\n• %3",
                           "CSV files generated successfully: %1. Write errors: %2.\n\n• %3")
                .arg(writtenCount)
                .arg(writeErrors.size())
                .arg(writeErrors.join(QStringLiteral("\n• "))));
        return;
    }

    appendLog(tpft::i18n::tr("全部完成：共生成 %1 个 UTF-8%2 CSV 文件至 %3",
                             "Export complete. Generated %1 UTF-8%2 CSV file(s) in %3")
                  .arg(writtenCount)
                  .arg(writeBom ? QStringLiteral(" (BOM)") : QString())
                  .arg(QDir::toNativeSeparators(outDir.absolutePath())));
    QMessageBox::information(
        this,
        tpft::i18n::tr("导出成功", "Export Successful"),
        tpft::i18n::tr("已成功生成 %1 个 UTF-8 CSV 文件至：\n\n%2",
                       "Successfully generated %1 UTF-8 CSV file(s) in:\n\n%2")
            .arg(writtenCount)
            .arg(QDir::toNativeSeparators(outDir.absolutePath())));
}

}  // namespace tpft
