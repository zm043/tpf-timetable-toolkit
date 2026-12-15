#include "ui/timetable_tab.h"
#include "core/i18n.h"
#include "xlsxdocument.h"
#include "xlsxworksheet.h"
#include "xlsxzipreader_p.h"
#include "xlsxzipwriter_p.h"
#include <QBuffer>
#include <QDateTime>
#include <QDomDocument>
#include <QFileInfo>
#include <QListWidget>
#include <QMessageBox>
#include <QSaveFile>

namespace tpft {
namespace {
using i18n::tr;
using Rows = QMap<int, int>;
struct WorkbookEdit {
    QMap<QString, Rows> sheets;
    QByteArray before, after;
    QString backup;
};

bool hasAssignment(const StationScheduleCache& cache) {
    if (!cache.hasLayout || !cache.errorMessage.isEmpty()) return false;
    // A completed solve can still be red. Failed solves leave placeholder tracks.
    return cache.status == StationScheduleStatus::SolvedClean ||
           cache.status == StationScheduleStatus::SolvedWarning ||
           (cache.status == StationScheduleStatus::ConflictOrMissing &&
            cache.stats.usedTrackCount > 0);
}

// Clone shared styles so arrival/departure cells keep their time formats.
struct PlatformStyles {
    QDomDocument xml;
    QMap<int, int> replacements;
    bool normalize(QDomElement& cell) {
        bool valid = false;
        const int index = cell.attribute("s").toInt(&valid);
        if (!valid || index < 0) return false;
        if (!replacements.contains(index)) {
            auto root = xml.documentElement();
            const QString prefix = root.tagName().left(root.tagName().lastIndexOf(':') + 1);
            auto formats = root.firstChildElement(prefix + "cellXfs");
            const auto entries = formats.elementsByTagName(prefix + "xf");
            const int count = entries.count();
            if (index >= count) return false;
            auto copy = entries.at(index).cloneNode(true).toElement();
            copy.setAttribute("numFmtId", "0");
            copy.setAttribute("applyNumberFormat", "1");
            formats.appendChild(copy);
            formats.setAttribute("count", count + 1);
            replacements.insert(index, count);
        }
        cell.setAttribute("s", replacements.value(index));
        return true;
    }
};

// Preserve unrelated package parts, including cached formulas and Excel extensions.
bool patchSheet(QByteArray& xml, Rows rows, QString& error, int& changed,
                const QSet<int>& timeRows, PlatformStyles& styles) {
    QDomDocument dom;
    const auto parsed = dom.setContent(xml, QDomDocument::ParseOption::PreserveSpacingOnlyNodes);
    if (!parsed) {
        error = tr("工作表 XML 解析失败：%1（第 %2 行，第 %3 列）", "Worksheet XML parse failed: %1 (line %2, column %3)")
            .arg(parsed.errorMessage).arg(parsed.errorLine).arg(parsed.errorColumn);
        return false;
    }
    auto root = dom.documentElement();
    const QString ns = root.tagName().chopped(9); // worksheet, optionally prefixed
    const auto data = root.firstChildElement(ns + "sheetData");
    if (data.isNull()) {
        error = tr("工作表缺少 sheetData 节点", "Worksheet has no sheetData node");
        return false;
    }
    if (!root.firstChildElement(ns + "sheetProtection").isNull()) {
        error = tr("工作表受保护", "Protected sheet");
        return false;
    }
    const int initial = changed;
    for (auto row = data.firstChildElement(ns + "row"); !row.isNull(); row = row.nextSiblingElement(ns + "row")) {
        const int r = row.attribute("r").toInt();
        if (!rows.contains(r)) continue;
        const QString ref = "E" + QString::number(r);
        const QString value = QString::number(rows.take(r));
        auto cell = row.firstChildElement(ns + "c");
        while (!cell.isNull() && QXlsx::CellReference(cell.attribute("r")).column() < 5)
            cell = cell.nextSiblingElement(ns + "c");
        if (cell.isNull() || cell.attribute("r") != ref) {
            auto created = dom.createElement(ns + "c");
            created.setAttribute("r", ref);
            if (cell.isNull()) row.appendChild(created);
            else row.insertBefore(created, cell);
            cell = created;
        }
        if (!cell.firstChildElement(ns + "f").isNull()) {
            error = ref + tr(" 含公式，未覆盖", " contains a formula");
            return false;
        }
        if (timeRows.contains(r)) {
            if (!styles.normalize(cell)) {
                error = ref + tr(" 无法转换时间格式", " cannot convert time format");
                return false;
            }
        } else if (cell.attribute("t", "n") == "n" && cell.firstChildElement(ns + "v").text() == value) continue;
        while (!cell.firstChild().isNull()) cell.removeChild(cell.firstChild());
        cell.setAttribute("t", "n");
        cell.appendChild(dom.createElement(ns + "v")).appendChild(dom.createTextNode(value));
        ++changed;
    }
    if (!rows.isEmpty()) {
        QStringList missing;
        for (auto it = rows.cbegin(); it != rows.cend(); ++it) missing << QString::number(it.key());
        error = tr("目标行未在工作表 XML 中找到：第 %1 行", "Target rows were not found in worksheet XML: row %1")
            .arg(missing.join(", "));
        return false;
    }
    if (changed != initial) xml = dom.toByteArray(-1);
    return true;
}

bool prepare(WorkbookEdit& book, int& changed, QString& error) {
    QBuffer input(&book.before);
    input.open(QIODevice::ReadOnly);
    QXlsx::Document doc(&input);
    QMap<QString, Rows> parts;
    QMap<QString, QSet<int>> timeRows;
    for (auto it = book.sheets.cbegin(); it != book.sheets.cend(); ++it) {
        if (!doc.selectSheet(it.key()) || !doc.currentWorksheet()) {
            error = it.key() + tr("：工作表不存在或无法打开", ": worksheet is missing or cannot be opened");
            return false;
        }
        for (const auto& range : doc.currentWorksheet()->mergedCells()) {
            if (range.firstColumn() > 5 || range.lastColumn() < 5) continue;
            auto pos = it->lowerBound(range.firstRow());
            if (pos != it->end() && pos.key() <= range.lastRow()) {
                error = it.key() + "!" + range.toString() + tr(" 为合并单元格", " is merged");
                return false;
            }
        }
        const auto path = doc.currentWorksheet()->filePath();
        parts.insert(path, it.value());
        for (auto row = it->cbegin(); row != it->cend(); ++row) {
            auto cell = doc.cellAt(row.key(), 5);
            if (cell && cell->format().isDateTimeFormat()) timeRows[path].insert(row.key());
        }
    }
    QBuffer source(&book.before), out(&book.after);
    source.open(QIODevice::ReadOnly);
    out.open(QIODevice::WriteOnly);
    QXlsx::ZipReader zip(&source);
    QXlsx::ZipWriter writer(&out);
    const int initial = changed;
    PlatformStyles styles;
    const QString stylesPath = QStringLiteral("xl/styles.xml");
    if (!timeRows.isEmpty() && !styles.xml.setContent(zip.fileData(stylesPath), QDomDocument::ParseOption::PreserveSpacingOnlyNodes)) {
        error = tr("无法读取工作簿样式表", "Cannot read workbook styles");
        return false;
    }
    for (const auto& path : zip.filePaths()) {
        if (!timeRows.isEmpty() && path == stylesPath) continue;
        auto bytes = zip.fileData(path);
        if (bytes.isNull()) {
            error = tr("无法读取压缩包中的文件：", "Cannot read workbook part: ") + path;
            return false;
        }
        if (parts.contains(path) && !patchSheet(bytes, parts.take(path), error, changed, timeRows.value(path), styles)) {
            error = path + ": " + error;
            return false;
        }
        writer.addFile(path, bytes);
    }
    if (!timeRows.isEmpty()) writer.addFile(stylesPath, styles.xml.toByteArray(-1));
    writer.close();
    if (writer.error() || !parts.isEmpty()) {
        if (!parts.isEmpty()) {
            QStringList missing;
            for (auto it = parts.cbegin(); it != parts.cend(); ++it) missing << it.key();
            error = tr("XLSX 中找不到工作表 XML：%1", "Worksheet XML missing from XLSX: %1").arg(missing.join(", "));
        } else {
            error = tr("无法写出 XLSX 压缩包", "Cannot write XLSX package");
        }
        return false;
    }
    if (initial == changed) book.after.clear();
    return true;
}

bool replaceFile(const QString& path, const QByteArray& expected, const QByteArray& data) {
    QFile current(path);
    if (!current.open(QIODevice::ReadOnly) || current.readAll() != expected) return false;
    current.close();
    QSaveFile save(path);
    return save.open(QIODevice::WriteOnly) && save.write(data) == data.size() && save.commit();
}
} // namespace

void TimetableTab::writePlatformsToTimetables() {
    using i18n::tr;
    const QString title = tr("回写站台到原时刻表", "Write Platforms to Timetables");
    auto fail = [&](const QStringList& details) {
        QMessageBox msg(QMessageBox::Warning, title, details.first().left(350), QMessageBox::Ok, this);
        msg.setTextFormat(Qt::PlainText);
        if (details.size() > 1 || details.first().size() > 350) msg.setDetailedText(details.join('\n'));
        msg.exec();
    };
    if (m_stationResults.isEmpty() || m_solvedFingerprint.isEmpty() || computeGlobalScheduleFingerprint() != m_solvedFingerprint) {
        fail({tr("暂无匹配当前线路和参数的结果，请先执行全图排站台。", "Run Solve All Stations for the current selection and settings first.")});
        return;
    }
    QMap<QString, WorkbookEdit> books;
    QStringList errors, warnings, conflicts, conflictDetails;
    QMap<QPair<QString,int>, int> positions;
    QSet<QString> waypoints;
    for (const auto& n : m_projectModel.nodes) if (n.isWaypoint) waypoints.insert(n.name.trimmed());
    for (int i = 0; i < m_lineList->count(); ++i) {
        auto* item = m_lineList->item(i);
        if (item->checkState() != Qt::Checked) continue;
        const auto& line = m_loadedLines.at(item->data(Qt::UserRole).toInt());
        for (auto st = line.visitsByStation.cbegin(); st != line.visitsByStation.cend(); ++st) {
            if (waypoints.contains(st.key().trimmed())) continue;
            const auto id = findStationIdByName(st.key());
            const auto cache = m_stationResults.constFind(id);
            const auto label = line.lineName + " / " + st.key();
            if (id.isEmpty() || cache == m_stationResults.cend() || !hasAssignment(cache.value())) {
                errors << label + tr("：站场缺失或未排出站台", ": missing yard or no assignment");
                continue;
            }
            if (cache->status == StationScheduleStatus::ConflictOrMissing || cache->stats.timetableExitConflictCount > 0) {
                if (!conflicts.contains(cache->stationName)) {
                    conflicts << cache->stationName;
                    conflictDetails << cache->stationName << cache->stats.conflictDetails;
                }
            } else if (cache->status == StationScheduleStatus::SolvedWarning) {
                warnings << st.key();
            }
            for (const auto& v : st.value()) {
                if (v.isPassThrough) continue;
                const auto context = label + " / " + v.sourceFile + " / " + v.sourceSheet + "!E" + QString::number(v.sourceRow);
                QSet<int> tracks;
                for (const auto& solved : cache->visits) {
                    if (solved.sourceFile == v.sourceFile && solved.sourceSheet == v.sourceSheet && solved.sourceRow == v.sourceRow &&
                        solved.lineName == v.lineName && !solved.isPassThrough && solved.arrSec == v.arrSec && solved.depSec == v.depSec)
                        tracks.insert(solved.assignedTrack);
                }
                int platform = 0;
                for (const auto& t : cache->tracks) {
                    if (tracks.size() == 1 && tracks.contains(t.trackIdx1Based) && t.trackIdx1Based > 0 && t.ownerStationId == id)
                        platform = t.rawPlatformIdx1Based;
                }
                if (platform <= 0 || v.sourceFile.isEmpty() || v.sourceRow < 1) {
                    errors << context + tr("：无唯一真实站台号", ": no unique platform");
                    continue;
                }
                const auto key = qMakePair(v.lineName, v.stopPosition);
                if (positions.value(key, platform) != platform)
                {
                    conflicts << st.key();
                    conflictDetails << context + tr("：同线路第 %1 站的站台不一致（%2 / %3），时刻表导入将拒绝此线路。", ": different platforms at stop %1 (%2 / %3); timetable import will reject this line.").arg(v.stopPosition).arg(positions[key]).arg(platform);
                }
                positions.insert(key, platform);
                auto& rows = books[v.sourceFile].sheets[v.sourceSheet];
                for (int row : {v.sourceRow, v.closingRow}) {
                    if (!row) continue;
                    if (rows.value(row, platform) != platform) errors << context + tr("：同一单元格分配冲突", ": conflicting cell assignments");
                    rows.insert(row, platform);
                }
            }
        }
    }
    if (!errors.isEmpty()) return fail(errors);
    if (books.isEmpty()) return fail({tr("没有需要回写的停站。", "No stops to update.")});
    int changed = 0;
    QStringList paths;
    for (auto it = books.begin(); it != books.end(); ++it) {
        QFile f(it.key());
        if (!f.open(QIODevice::ReadOnly)) return fail({it.key() + ": " + f.errorString()});
        it->before = f.readAll();
        QString reason;
        if (!prepare(it.value(), changed, reason)) return fail({tr("原表校验失败：", "Workbook validation failed: ") + it.key() + "\n" + reason});
        if (!it->after.isEmpty()) paths << it.key();
    }
    if (!changed) {
        QMessageBox::information(this, title, tr("站台号已一致，无需回写。", "All platforms already match."));
        return;
    }
    warnings.removeDuplicates();
    QString prompt = tr("将更新 %1 个原文件第 5 列的 %2 个单元格（覆盖已有站台号）。原表将在同目录备份为 .bak。继续吗？", "Update %2 cells in column E of %1 workbooks, replacing existing platforms? Backups (.bak) will be created alongside originals.").arg(paths.size()).arg(changed);
    prompt.prepend(tr("排站台后请勿修改原表。将按原工作表和行号填写站台，若已改动，请取消并重新读取线路、排站台。\n\n",
                      "Keep the original timetables unchanged after scheduling. Platforms are written by sheet and row. If edited, cancel, reload and solve again.\n\n"));
    if (!warnings.isEmpty()) prompt += tr("\n有警告的车站：", "\nStation warnings: ") + warnings.join(", ");
    conflicts.removeDuplicates();
    if (!conflicts.isEmpty()) {
        prompt.prepend(tr("%1 座车站存在冲突：%2。确认后将按当前分配原样回写，不会自动调整站台。\n\n", "%1 stations have conflicts: %2. Current assignments will be written without adjustments.\n\n")
            .arg(conflicts.size()).arg(conflicts.mid(0, 6).join(", ") + (conflicts.size() > 6 ? QStringLiteral("…") : QString())));
    }
    QMessageBox confirm(conflicts.isEmpty() ? QMessageBox::Question : QMessageBox::Warning, title, prompt, QMessageBox::Yes | QMessageBox::Cancel, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::Cancel);
    confirm.setDetailedText((conflictDetails + paths).join('\n'));
    if (confirm.exec() != QMessageBox::Yes) return;
    const auto suffix = QDateTime::currentDateTime().toString(".yyyyMMdd-HHmmss-zzz.bak");
    for (const auto& path : paths) {
        auto& book = books[path];
        book.backup = path + suffix;
        QFile backup(book.backup);
        if (!backup.open(QIODevice::WriteOnly | QIODevice::NewOnly) || backup.write(book.before) != book.before.size() || !backup.flush())
            return fail({tr("备份失败，未修改原表：", "Backup failed; no originals changed: ") + book.backup});
    }
    QStringList done;
    for (const auto& path : paths) {
        const auto& book = books[path];
        if (!replaceFile(path, book.before, book.after)) {
            errors << tr("文件已变化或无法写入，请关闭 Excel 并检查文件：", "File changed or locked. Close Excel and check: ") + path;
            for (const auto& prev : done) {
                const auto& b = books[prev];
                if (!replaceFile(prev, b.after, b.before)) errors << tr("恢复失败，请检查备份：", "Rollback failed. Check backup: ") + b.backup;
            }
            return fail(errors);
        }
        done << path;
    }
    QMessageBox::information(this, title, tr("已回写 %1 个站台号。原表备份后缀：%2", "Updated %1 platform cells. Backup suffix: %2").arg(changed).arg(suffix));
}
} // namespace tpft
