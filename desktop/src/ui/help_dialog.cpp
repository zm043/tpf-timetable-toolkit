#include "ui/help_dialog.h"
#include "core/i18n.h"
#include "ui/theme.h"

#include <QApplication>
#include <QDesktopServices>
#include <QFile>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>

namespace tpft {

namespace {

const QColor kDocText(QStringLiteral("#1F2328"));
const QColor kDocBorder(QStringLiteral("#D0D7DE"));
const QColor kDocSubtle(QStringLiteral("#F6F8FA"));
const QColor kDocInlineCode(QStringLiteral("#EFF1F3"));
const QColor kDocLink(QStringLiteral("#0969DA"));

const QString kWorkflowResZh = QStringLiteral("tpft-workflow.png");
const QString kWorkflowResEn = QStringLiteral("tpft-workflow-en.png");

QFont makeBodyFont(int px) {
    QFont f = QApplication::font();
#if defined(Q_OS_WIN)
    f.setFamilies({QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI")});
#elif defined(Q_OS_MACOS)
    f.setFamilies({QStringLiteral("PingFang SC"), QStringLiteral(".AppleSystemUIFont")});
#endif
    f.setPointSizeF(px * 0.75);
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

QFont makeMonoFont(int px) {
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#if defined(Q_OS_WIN)
    f.setFamilies({QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas"), QStringLiteral("Microsoft YaHei UI")});
#endif
    f.setPointSizeF(qMax(8.5, px * 0.75 * 0.92));
    f.setHintingPreference(QFont::PreferNoHinting);
    f.setStyleStrategy(QFont::PreferAntialias);
    return f;
}

int headingPixelSize(int level, int bodyPx) {
    switch (level) {
    case 1:  return bodyPx + 11;
    case 2:  return bodyPx + 6;
    case 3:  return bodyPx + 3;
    case 4:  return bodyPx + 1;
    default: return bodyPx;
    }
}

bool isMonospaceFormat(const QTextCharFormat& f) {
    if (f.fontFixedPitch()) return true;
    const QStringList families = f.fontFamilies().toStringList();
    for (const QString& family : families) {
        if (QFontDatabase::isFixedPitch(family)) return true;
    }
    return false;
}

void setBlockFormatSafe(QTextBlock& block, const QTextBlockFormat& fmt) {
    QTextCursor c(block);
    c.setBlockFormat(fmt);
}

void mergeBlockCharFormat(QTextBlock& block, const QTextCharFormat& fmt) {
    QTextCursor c(block);
    if (!c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor)) {
        return;
    }
    c.mergeCharFormat(fmt);
}

QImage renderWorkflowDiagram(bool english) {
    constexpr int W = 720;
    constexpr int H = 486;
    constexpr qreal kScale = 2.0;

    QImage img(static_cast<int>(W * kScale), static_cast<int>(H * kScale), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(kScale);
    img.fill(Qt::white);

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    QFont titleFont = makeBodyFont(13);
    titleFont.setBold(true);

    QFont subFont = makeBodyFont(11);
    QFont badgeFont = makeBodyFont(10);

    const auto drawCard = [&](const QRectF& r, const QString& title, const QString& sub,
                              const QColor& bg, const QColor& border, bool dashed = false, qreal penW = 1.4) {
        QPainterPath path;
        path.addRoundedRect(r, 8, 8);
        p.fillPath(path, bg);
        QPen pen(border, penW, dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.drawPath(path);

        p.setPen(QColor(QStringLiteral("#0F172A")));
        p.setFont(titleFont);
        p.drawText(QRectF(r.left() + 8, r.top() + 7, r.width() - 16, 20), Qt::AlignCenter, title);

        p.setPen(QColor(QStringLiteral("#475569")));
        p.setFont(subFont);
        p.drawText(QRectF(r.left() + 8, r.top() + 27, r.width() - 16, r.height() - 32),
                   Qt::AlignCenter | Qt::TextWordWrap, sub);
    };

    const auto drawArrowHead = [&](const QPointF& tip, const QPointF& dirUnit, const QColor& color) {
        const qreal len = 7.0;
        const qreal halfW = 3.8;
        const QPointF base = tip - dirUnit * len;
        const QPointF perp(-dirUnit.y(), dirUnit.x());
        QPolygonF tri;
        tri << tip << (base + perp * halfW) << (base - perp * halfW);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPolygon(tri);
    };

    const auto drawPolylineArrow = [&](const QVector<QPointF>& pts, bool dashed, const QColor& color) {
        if (pts.size() < 2) return;
        QPen pen(color, 1.5, dashed ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i + 1 < pts.size(); ++i) {
            p.drawLine(pts[i], pts[i + 1]);
        }
        const QPointF last = pts.last();
        const QPointF prev = pts[pts.size() - 2];
        const QPointF d = last - prev;
        const qreal norm = std::hypot(d.x(), d.y());
        if (norm > 0.5) {
            drawArrowHead(last, QPointF(d.x() / norm, d.y() / norm), color);
        }
    };

    const QColor cSolid(QStringLiteral("#2563EB"));
    const QColor cDash(QStringLiteral("#64748B"));

    // Legend (top-right)
    p.setFont(badgeFont);
    p.setPen(QPen(cSolid, 1.5, Qt::SolidLine));
    p.drawLine(QPointF(504, 13), QPointF(526, 13));
    p.setPen(QColor(QStringLiteral("#475569")));
    p.drawText(QRectF(530, 5, 86, 16), Qt::AlignVCenter | Qt::AlignLeft,
               english ? QStringLiteral("Core Path") : QStringLiteral("必选主路"));

    p.setPen(QPen(cDash, 1.5, Qt::DashLine));
    p.drawLine(QPointF(608, 13), QPointF(630, 13));
    p.setPen(QColor(QStringLiteral("#475569")));
    p.drawText(QRectF(634, 5, 82, 16), Qt::AlignVCenter | Qt::AlignLeft,
               english ? QStringLiteral("Optional") : QStringLiteral("可选旁路"));

    // Node rectangles
    const QRectF rMod(170, 26, 380, 48);
    const QRectF rPrep(170, 96, 380, 48);

    const QRectF rDoor(16, 174, 202, 56);
    const QRectF rProf(240, 174, 240, 56);
    const QRectF rYard(502, 174, 202, 56);

    const QRectF rExcel(62, 264, 356, 54);
    const QRectF rSched(434, 336, 270, 56);
    const QRectF rImport(125, 420, 470, 54);

    if (english) {
        drawCard(rMod, QStringLiteral("Stage 0 · Enable Companion Mod In-Game"),
                 QStringLiteral("Place at the very bottom of your savegame load order"),
                 QColor(QStringLiteral("#EFF6FF")), QColor(QStringLiteral("#93C5FD")));

        drawCard(rPrep, QStringLiteral("Stage 1 · Setup"),
                 QStringLiteral("Power Standardization (optional)  +  Create Project (.tpft)"),
                 QColor(QStringLiteral("#F0F9FF")), QColor(QStringLiteral("#7DD3FC")));

        drawCard(rDoor, QStringLiteral("Door Animation Library"),
                 QStringLiteral("Auto-collect / short test line"),
                 QColor(QStringLiteral("#F0FDFA")), QColor(QStringLiteral("#5EEAD4")));

        drawCard(rProf, QStringLiteral("Stage 2A · Ruler & Profiling"),
                 QStringLiteral("Record runs → Review → Corridors"),
                 QColor(QStringLiteral("#EFF6FF")), QColor(QStringLiteral("#3B82F6")), false, 1.8);

        drawCard(rYard, QStringLiteral("Stage 2B · Station Yards (Opt.)"),
                 QStringLiteral("Scan yards → Crop / Merge hubs"),
                 QColor(QStringLiteral("#F8FAFC")), QColor(QStringLiteral("#94A3B8")), true);

        drawCard(rExcel, QStringLiteral("Export Reference XLSX  →  Author Timetables"),
                 QStringLiteral("Fill arrival/departure times · maintain *_list.xlsx (Col 6 if auto)"),
                 QColor(QStringLiteral("#F0F9FF")), QColor(QStringLiteral("#38BDF8")));

        drawCard(rSched, QStringLiteral("Stage 3A · Auto Platform (Optional)"),
                 QStringLiteral("Solve → Playback → Mainline / Rules"),
                 QColor(QStringLiteral("#FFFBEB")), QColor(QStringLiteral("#F59E0B")), true);

        drawCard(rImport, QStringLiteral("Stage 3B · Timetable Import / Batch CSV Export"),
                 QStringLiteral("Validate & write .sav.lua → Reload save & confirm pending lines"),
                 QColor(QStringLiteral("#ECFDF5")), QColor(QStringLiteral("#10B981")), false, 1.8);
    } else {
        drawCard(rMod, QStringLiteral("阶段 0 · 游戏内启用配套 Mod"),
                 QStringLiteral("置于存档 Mod 加载顺序最底部"),
                 QColor(QStringLiteral("#EFF6FF")), QColor(QStringLiteral("#93C5FD")));

        drawCard(rPrep, QStringLiteral("阶段 1 · 准备"),
                 QStringLiteral("动力标准化（可选）  +  创建桌面端项目 (.tpft)"),
                 QColor(QStringLiteral("#F0F9FF")), QColor(QStringLiteral("#7DD3FC")));

        drawCard(rDoor, QStringLiteral("开关门动画库"),
                 QStringLiteral("存档自动提取 / 专用短线跑测"),
                 QColor(QStringLiteral("#F0FDFA")), QColor(QStringLiteral("#5EEAD4")));

        drawCard(rProf, QStringLiteral("阶段 2A · 标尺测算"),
                 QStringLiteral("录标杆+站站停 → 核验 → 全局线路"),
                 QColor(QStringLiteral("#EFF6FF")), QColor(QStringLiteral("#3B82F6")), false, 1.8);

        drawCard(rYard, QStringLiteral("阶段 2B · 站场结构（可选）"),
                 QStringLiteral("扫描站场 → 裁剪 / 合并客货站"),
                 QColor(QStringLiteral("#F8FAFC")), QColor(QStringLiteral("#94A3B8")), true);

        drawCard(rExcel, QStringLiteral("导出构图参考表  →  编制 Excel 时刻表"),
                 QStringLiteral("导出精确时分 XLSX · 维护 *_list.xlsx（排站台时填第 6 列）"),
                 QColor(QStringLiteral("#F0F9FF")), QColor(QStringLiteral("#38BDF8")));

        drawCard(rSched, QStringLiteral("阶段 3A · 站台分配自动化（可选）"),
                 QStringLiteral("全图排站台 → 回放 → 正线检查 / 站细"),
                 QColor(QStringLiteral("#FFFBEB")), QColor(QStringLiteral("#F59E0B")), true);

        drawCard(rImport, QStringLiteral("阶段 3B · 时刻表导入 / CSV 批量转换"),
                 QStringLiteral("校验并写入 .sav.lua → 游戏内重读存档并确认导入线路"),
                 QColor(QStringLiteral("#ECFDF5")), QColor(QStringLiteral("#10B981")), false, 1.8);
    }

    // Connectors
    drawPolylineArrow({QPointF(360, rMod.bottom()), QPointF(360, rPrep.top() - 1)}, false, cSolid);

    const qreal splitY = 158;
    drawPolylineArrow({QPointF(360, rPrep.bottom()), QPointF(360, rProf.top() - 1)}, false, cSolid);
    drawPolylineArrow({QPointF(360, splitY), QPointF(117, splitY), QPointF(117, rDoor.top() - 1)}, false, cSolid);
    drawPolylineArrow({QPointF(360, splitY), QPointF(603, splitY), QPointF(603, rYard.top() - 1)}, true, cDash);

    drawPolylineArrow({QPointF(rProf.left(), 202), QPointF(rDoor.right() + 2, 202)}, true, cDash);

    drawPolylineArrow({QPointF(117, rDoor.bottom()), QPointF(117, rExcel.top() - 1)}, false, cSolid);
    drawPolylineArrow({QPointF(330, rProf.bottom()), QPointF(330, rExcel.top() - 1)}, false, cSolid);

    drawPolylineArrow({QPointF(603, rYard.bottom()), QPointF(603, rSched.top() - 1)}, true, cDash);

    drawPolylineArrow({QPointF(240, rExcel.bottom()), QPointF(240, rImport.top() - 1)}, false, cSolid);
    p.setFont(badgeFont);
    p.setPen(QColor(QStringLiteral("#1D4ED8")));
    p.drawText(QRectF(42, 355, 192, 18), Qt::AlignRight | Qt::AlignVCenter,
               english ? QStringLiteral("Skip auto platform, import directly")
                       : QStringLiteral("不使用自动排站台，直接导入"));

    drawPolylineArrow({QPointF(360, rExcel.bottom()), QPointF(360, 364), QPointF(rSched.left() - 2, 364)}, true, cDash);
    p.setPen(QColor(QStringLiteral("#64748B")));
    p.drawText(QRectF(364, 344, 70, 16), Qt::AlignLeft | Qt::AlignVCenter,
               english ? QStringLiteral("Auto solve") : QStringLiteral("自动排站台"));

    drawPolylineArrow({QPointF(540, rSched.bottom()), QPointF(540, rImport.top() - 1)}, true, cDash);

    p.end();
    return img;
}

class HelpTextBrowser : public QTextBrowser {
public:
    explicit HelpTextBrowser(QWidget* parent = nullptr) : QTextBrowser(parent) {}

    QVariant loadResource(int type, const QUrl& name) override {
        if (type == QTextDocument::ImageResource) {
            const QString key = name.fileName().isEmpty() ? name.toString() : name.fileName();
            if (key == kWorkflowResZh) {
                static const QImage cachedZh = renderWorkflowDiagram(false);
                return cachedZh;
            }
            if (key == kWorkflowResEn) {
                static const QImage cachedEn = renderWorkflowDiagram(true);
                return cachedEn;
            }
        }
        return QTextBrowser::loadResource(type, name);
    }
};

void styleCellBlocks(QTextDocument* doc, const QTextTableCell& cell, int bodyPx, bool isCalloutCard) {
    const int first = cell.firstPosition();
    const int last = cell.lastPosition();
    for (QTextBlock b = doc->findBlock(first); b.isValid() && b.position() <= last; b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        const bool inList = b.textList() != nullptr;
        if (isCalloutCard) {
            bf.setTopMargin(0);
            bf.setBottomMargin(inList ? 4 : 6);
            bf.setLineHeight(158, QTextBlockFormat::ProportionalHeight);
            QTextCharFormat cf;
            cf.setFont(makeBodyFont(bodyPx));
            mergeBlockCharFormat(b, cf);
        } else {
            bf.setTopMargin(0);
            bf.setBottomMargin(0);
            bf.setLineHeight(145, QTextBlockFormat::ProportionalHeight);
            QTextCharFormat cf;
            cf.setFont(makeBodyFont(qMax(12, bodyPx - 1)));
            mergeBlockCharFormat(b, cf);
        }
        setBlockFormatSafe(b, bf);
    }
}

void styleSingleTable(QTextDocument* doc, QTextTable* table, int bodyPx) {
    const bool isCalloutCard = (table->rows() == 1 && table->columns() == 1);
    if (isCalloutCard) {
        QTextTableFormat tf = table->format();
        tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
        tf.setTopMargin(10);
        tf.setBottomMargin(14);
        tf.setCellPadding(12);
        tf.setCellSpacing(0);
        tf.setBorder(1);
        tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        tf.setBorderCollapse(true);
        table->setFormat(tf);
        styleCellBlocks(doc, table->cellAt(0, 0), bodyPx, true);
        return;
    }

    QTextTableFormat tf = table->format();
    tf.setBorder(1);
    tf.setBorderBrush(QBrush(kDocBorder));
    tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    tf.setBorderCollapse(true);
    tf.setCellPadding(8);
    tf.setCellSpacing(0);
    tf.setWidth(QTextLength(QTextLength::PercentageLength, 100));
    tf.setAlignment(Qt::AlignLeft);
    tf.setTopMargin(8);
    tf.setBottomMargin(16);
    table->setFormat(tf);

    for (int r = 0; r < table->rows(); ++r) {
        for (int c = 0; c < table->columns(); ++c) {
            QTextTableCell cell = table->cellAt(r, c);
            QTextTableCellFormat cf = cell.format().toTableCellFormat();
            cf.setBorder(1);
            cf.setBorderBrush(QBrush(kDocBorder));
            cf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            const bool shaded = (r == 0) || (r % 2 == 0);
            cf.setBackground(QBrush(shaded ? kDocSubtle : QColor(Qt::white)));
            cell.setFormat(cf);

            styleCellBlocks(doc, cell, bodyPx, false);

            if (r == 0) {
                QTextCursor cur(cell.firstCursorPosition());
                cur.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
                QTextCharFormat bold;
                bold.setFontWeight(QFont::Bold);
                bold.setForeground(kDocText);
                cur.mergeCharFormat(bold);
            }
        }
    }
}

void styleTablesRecursive(QTextDocument* doc, QTextFrame* frame, int bodyPx) {
    const QList<QTextFrame*> children = frame->childFrames();
    for (QTextFrame* child : children) {
        if (auto* table = qobject_cast<QTextTable*>(child)) {
            styleSingleTable(doc, table, bodyPx);
        }
        styleTablesRecursive(doc, child, bodyPx);
    }
}

void addHeadingRules(QTextDocument* doc, int bodyPx) {
    QVector<int> positions;
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const int level = b.blockFormat().headingLevel();
        if (level == 1 || level == 2) {
            positions.append(b.position() + b.length() - 1);
        }
    }
    std::sort(positions.begin(), positions.end(), std::greater<int>());

    for (int pos : positions) {
        QTextCursor c(doc);
        c.setPosition(qMin(pos, doc->characterCount() - 1));

        QTextBlock heading = c.block();
        QTextBlockFormat hf = heading.blockFormat();
        hf.setBottomMargin(6);
        setBlockFormatSafe(heading, hf);

        QTextBlockFormat rule;
        rule.setLineHeight(1, QTextBlockFormat::FixedHeight);
        rule.setTopMargin(0);
        rule.setBottomMargin(12);
        rule.setBackground(QBrush(kDocBorder));

        QTextCharFormat tiny;
        QFont tinyFont = makeBodyFont(bodyPx);
        tinyFont.setPixelSize(1);
        tiny.setFont(tinyFont);

        c.insertBlock(rule, tiny);
        c.insertText(QStringLiteral("\u200B"), tiny);
    }
}

QString convertMarkdownWithCalloutCards(const QString& preprocessedMarkdown, bool english) {
    const QStringList lines = preprocessedMarkdown.split(QLatin1Char('\n'));
    QString htmlBody;
    QStringList normalBuf;
    QStringList quoteBuf;

    const auto flushNormal = [&]() {
        if (normalBuf.isEmpty()) return;
        QTextDocument tmp;
        tmp.setMarkdown(normalBuf.join(QLatin1Char('\n')));
        QString h = tmp.toHtml();
        const int bodyStart = h.indexOf(QStringLiteral("<body"));
        const int bodyTagEnd = (bodyStart >= 0) ? h.indexOf(QLatin1Char('>'), bodyStart) : -1;
        const int bodyEnd = h.lastIndexOf(QStringLiteral("</body>"));
        if (bodyTagEnd >= 0 && bodyEnd > bodyTagEnd) {
            htmlBody += h.mid(bodyTagEnd + 1, bodyEnd - bodyTagEnd - 1);
        }
        normalBuf.clear();
    };

    const auto flushQuote = [&]() {
        if (quoteBuf.isEmpty()) return;
        QStringList innerLines;
        QString badgeTitle;
        QString bgHex = QStringLiteral("#EFF6FF");
        QString borderHex = QStringLiteral("#BFDBFE");
        QString titleColor = QStringLiteral("#1D4ED8");

        for (int i = 0; i < quoteBuf.size(); ++i) {
            QString l = quoteBuf[i];
            if (l.startsWith(QStringLiteral("> "))) {
                l = l.mid(2);
            } else if (l.startsWith(QLatin1Char('>'))) {
                l = l.mid(1);
            }
            const QString trimmed = l.trimmed();
            if (i == 0 && trimmed.startsWith(QStringLiteral("[!NOTE]"))) {
                badgeTitle = english ? QStringLiteral("ⓘ Note") : QStringLiteral("ⓘ 说明");
                bgHex = QStringLiteral("#EFF6FF");
                borderHex = QStringLiteral("#BFDBFE");
                titleColor = QStringLiteral("#1D4ED8");
                const QString rest = trimmed.mid(7).trimmed();
                if (!rest.isEmpty()) innerLines.append(rest);
                continue;
            }
            if (i == 0 && trimmed.startsWith(QStringLiteral("[!TIP]"))) {
                badgeTitle = english ? QStringLiteral("✦ Tip") : QStringLiteral("✦ 提示");
                bgHex = QStringLiteral("#ECFDF5");
                borderHex = QStringLiteral("#A7F3D0");
                titleColor = QStringLiteral("#047857");
                const QString rest = trimmed.mid(6).trimmed();
                if (!rest.isEmpty()) innerLines.append(rest);
                continue;
            }
            if (i == 0 && trimmed.startsWith(QStringLiteral("[!IMPORTANT]"))) {
                badgeTitle = english ? QStringLiteral("★ Important") : QStringLiteral("★ 重要");
                bgHex = QStringLiteral("#F5F3FF");
                borderHex = QStringLiteral("#DDD6FE");
                titleColor = QStringLiteral("#6D28D9");
                const QString rest = trimmed.mid(12).trimmed();
                if (!rest.isEmpty()) innerLines.append(rest);
                continue;
            }
            if (i == 0 && trimmed.startsWith(QStringLiteral("[!WARNING]"))) {
                badgeTitle = english ? QStringLiteral("⚠ Warning") : QStringLiteral("⚠ 注意");
                bgHex = QStringLiteral("#FFFBEB");
                borderHex = QStringLiteral("#FDE68A");
                titleColor = QStringLiteral("#B45309");
                const QString rest = trimmed.mid(10).trimmed();
                if (!rest.isEmpty()) innerLines.append(rest);
                continue;
            }
            if (i == 0 && (trimmed.contains(QStringLiteral("[待补配图")) ||
                           trimmed.contains(QStringLiteral("[Screenshot Placeholder")))) {
                bgHex = QStringLiteral("#F8FAFC");
                borderHex = QStringLiteral("#CBD5E1");
                titleColor = QStringLiteral("#475569");
            }
            innerLines.append(l);
        }

        QTextDocument tmp;
        tmp.setMarkdown(innerLines.join(QLatin1Char('\n')));
        QString innerHtml = tmp.toHtml();
        const int bodyStart = innerHtml.indexOf(QStringLiteral("<body"));
        const int bodyTagEnd = (bodyStart >= 0) ? innerHtml.indexOf(QLatin1Char('>'), bodyStart) : -1;
        const int bodyEnd = innerHtml.lastIndexOf(QStringLiteral("</body>"));
        if (bodyTagEnd >= 0 && bodyEnd > bodyTagEnd) {
            innerHtml = innerHtml.mid(bodyTagEnd + 1, bodyEnd - bodyTagEnd - 1);
        }

        QString headerHtml;
        if (!badgeTitle.isEmpty()) {
            headerHtml = QStringLiteral("<p style=\"margin-top:0px; margin-bottom:6px; font-weight:700; color:%1;\">%2</p>")
                             .arg(titleColor, badgeTitle);
        }
        htmlBody += QStringLiteral(
                        "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"12\" "
                        "style=\"background-color:%1; border:1px solid %2;\">"
                        "<tr><td style=\"background-color:%1; border:none;\">%3%4</td></tr></table>")
                        .arg(bgHex, borderHex, headerHtml, innerHtml);
        quoteBuf.clear();
    };

    for (const QString& line : lines) {
        if (line.trimmed().startsWith(QLatin1Char('>'))) {
            flushNormal();
            quoteBuf.append(line);
        } else {
            flushQuote();
            normalBuf.append(line);
        }
    }
    flushNormal();
    flushQuote();

    return QStringLiteral("<html><body>") + htmlBody + QStringLiteral("</body></html>");
}

}  // namespace

HelpDialog::HelpDialog(QWidget* parent) : QDialog(parent) {
    setWindowFlags(windowFlags() | Qt::Window | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setModal(false);
    resize(1040, 720);
    setMinimumSize(760, 500);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);

    // Left table-of-contents pane
    auto* leftPane = new QWidget(splitter);
    leftPane->setMinimumWidth(220);
    leftPane->setMaximumWidth(290);
    leftPane->setStyleSheet(QStringLiteral("background: #F8FAFC;"));
    auto* leftLayout = new QVBoxLayout(leftPane);
    leftLayout->setContentsMargins(12, 14, 12, 12);
    leftLayout->setSpacing(8);

    m_tocHeader = new QLabel(leftPane);
    m_tocHeader->setFont(theme::font(theme::TextRole::Heading));
    m_tocHeader->setStyleSheet(QStringLiteral("color: #0F172A; padding: 2px 4px;"));
    leftLayout->addWidget(m_tocHeader);

    m_tocSub = new QLabel(leftPane);
    m_tocSub->setFont(theme::font(theme::TextRole::Caption));
    m_tocSub->setWordWrap(true);
    m_tocSub->setStyleSheet(QStringLiteral("color: #64748B; padding: 0px 4px 6px 4px;"));
    leftLayout->addWidget(m_tocSub);

    m_tocList = new QListWidget(leftPane);
    m_tocList->setFrameShape(QFrame::NoFrame);
    m_tocList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tocList->setFont(makeBodyFont(13));
    m_tocList->setStyleSheet(QStringLiteral(
        "QListWidget { background: transparent; border: none; outline: none; }"
        "QListWidget::item { color: #334155; padding: 9px 12px; border-radius: 6px; margin: 2px 0px; }"
        "QListWidget::item:hover { background: #E2E8F0; color: #0F172A; }"
        "QListWidget::item:selected { background: #DBEAFE; color: #1D4ED8; font-weight: 600; }"));
    leftLayout->addWidget(m_tocList, 1);

    // Right document viewer pane
    auto* rightPane = new QWidget(splitter);
    rightPane->setStyleSheet(QStringLiteral("background: #FFFFFF;"));
    auto* rightLayout = new QVBoxLayout(rightPane);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(0);

    auto* topBar = new QFrame(rightPane);
    topBar->setStyleSheet(QStringLiteral("QFrame { background: #FFFFFF; border-bottom: 1px solid #E2E8F0; }"));
    auto* topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(20, 10, 18, 10);
    topLayout->setSpacing(8);

    m_headerTitle = new QLabel(topBar);
    m_headerTitle->setFont(theme::font(theme::TextRole::Heading));
    m_headerTitle->setStyleSheet(QStringLiteral("color: #0F172A; border: none;"));
    topLayout->addWidget(m_headerTitle, 1);

    m_langBtn = new QPushButton(QStringLiteral("English"), topBar);
    m_langBtn->setCursor(Qt::PointingHandCursor);
    m_langBtn->setToolTip(QStringLiteral("切换中英文手册 / Switch Manual Language"));

    auto* zoomOutBtn = new QPushButton(QStringLiteral("A-"), topBar);
    zoomOutBtn->setFixedWidth(34);
    zoomOutBtn->setCursor(Qt::PointingHandCursor);

    m_fontSizeLabel = new QLabel(QStringLiteral("%1px").arg(m_bodyFontPx), topBar);
    m_fontSizeLabel->setStyleSheet(QStringLiteral("color: #64748B; font-size: 12px; border: none; min-width: 32px;"));
    m_fontSizeLabel->setAlignment(Qt::AlignCenter);

    auto* zoomInBtn = new QPushButton(QStringLiteral("A+"), topBar);
    zoomInBtn->setFixedWidth(34);
    zoomInBtn->setCursor(Qt::PointingHandCursor);

    topLayout->addWidget(m_langBtn);
    topLayout->addWidget(zoomOutBtn);
    topLayout->addWidget(m_fontSizeLabel);
    topLayout->addWidget(zoomInBtn);
    rightLayout->addWidget(topBar);

    m_viewer = new HelpTextBrowser(rightPane);
    m_viewer->setFrameShape(QFrame::NoFrame);
    m_viewer->setOpenExternalLinks(false);
    m_viewer->setOpenLinks(false);
    m_viewer->setStyleSheet(QStringLiteral("QTextBrowser { background: #FFFFFF; border: none; padding: 0px; }"));
    connect(m_viewer, &QTextBrowser::anchorClicked, this, [this](const QUrl& url) {
        if (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https")) {
            QDesktopServices::openUrl(url);
            return;
        }
        const QString target = url.fileName();
        for (int i = 0; i < m_docs.size(); ++i) {
            if (m_docs[i].resourcePathZh.endsWith(target) ||
                m_docs[i].resourcePathEn.endsWith(target) ||
                m_docs[i].id == target) {
                m_tocList->setCurrentRow(i);
                return;
            }
        }
    });
    rightLayout->addWidget(m_viewer, 1);

    auto* bottomBar = new QFrame(rightPane);
    bottomBar->setStyleSheet(QStringLiteral("QFrame { background: #F8FAFC; border-top: 1px solid #E2E8F0; }"));
    auto* bottomLayout = new QHBoxLayout(bottomBar);
    bottomLayout->setContentsMargins(18, 8, 18, 8);
    m_prevBtn = new QPushButton(bottomBar);
    m_nextBtn = new QPushButton(bottomBar);
    m_prevBtn->setCursor(Qt::PointingHandCursor);
    m_nextBtn->setCursor(Qt::PointingHandCursor);
    bottomLayout->addWidget(m_prevBtn);
    bottomLayout->addStretch(1);
    bottomLayout->addWidget(m_nextBtn);
    rightLayout->addWidget(bottomBar);

    splitter->addWidget(leftPane);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({245, 795});
    root->addWidget(splitter, 1);

    populateDocs();
    m_english = i18n::isEnglish();
    refreshLanguageUi();

    connect(m_tocList, &QListWidget::currentRowChanged, this, [this](int row) {
        loadDocByIndex(row);
    });
    connect(m_prevBtn, &QPushButton::clicked, this, [this]() {
        if (m_currentIndex > 0) m_tocList->setCurrentRow(m_currentIndex - 1);
    });
    connect(m_nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_currentIndex >= 0 && m_currentIndex + 1 < m_docs.size()) {
            m_tocList->setCurrentRow(m_currentIndex + 1);
        }
    });
    connect(m_langBtn, &QPushButton::clicked, this, [this]() {
        m_english = !m_english;
        refreshLanguageUi();
        loadDocByIndex(m_currentIndex);
    });
    connect(zoomOutBtn, &QPushButton::clicked, this, [this]() {
        if (m_bodyFontPx > 12) {
            --m_bodyFontPx;
            m_fontSizeLabel->setText(QStringLiteral("%1px").arg(m_bodyFontPx));
            loadDocByIndex(m_currentIndex);
        }
    });
    connect(zoomInBtn, &QPushButton::clicked, this, [this]() {
        if (m_bodyFontPx < 22) {
            ++m_bodyFontPx;
            m_fontSizeLabel->setText(QStringLiteral("%1px").arg(m_bodyFontPx));
            loadDocByIndex(m_currentIndex);
        }
    });

    if (!m_docs.isEmpty()) {
        m_tocList->setCurrentRow(0);
    }
}

void HelpDialog::populateDocs() {
    m_docs = {
        {QStringLiteral("00_quickstart"),         QStringLiteral("1. 快速上手与整体工作流"), QStringLiteral("1. Quick Start & Workflow"),    QStringLiteral(":/docs/00_quickstart.md"),         QStringLiteral(":/docs/en/00_quickstart.md")},
        {QStringLiteral("01_mod_setup"),          QStringLiteral("2. 游戏内配套 Mod 指南"),  QStringLiteral("2. In-Game Companion Mod"),     QStringLiteral(":/docs/01_mod_setup.md"),          QStringLiteral(":/docs/en/01_mod_setup.md")},
        {QStringLiteral("02_standardizer"),       QStringLiteral("3. 动力标准化 (Mod)"),     QStringLiteral("3. Power Standardization"),     QStringLiteral(":/docs/02_standardizer.md"),       QStringLiteral(":/docs/en/02_standardizer.md")},
        {QStringLiteral("03_door_anim"),          QStringLiteral("4. 开关门动画库"),         QStringLiteral("4. Door Animation Library"),    QStringLiteral(":/docs/03_door_anim.md"),          QStringLiteral(":/docs/en/03_door_anim.md")},
        {QStringLiteral("04_profiler"),           QStringLiteral("5. 标尺测算与全局线路"),   QStringLiteral("5. Ruler & Profiling"),         QStringLiteral(":/docs/04_profiler.md"),           QStringLiteral(":/docs/en/04_profiler.md")},
        {QStringLiteral("05_station_layout"),     QStringLiteral("6. 站场结构"),             QStringLiteral("6. Station Yard Layout"),       QStringLiteral(":/docs/05_station_layout.md"),     QStringLiteral(":/docs/en/05_station_layout.md")},
        {QStringLiteral("06_platform_scheduler"), QStringLiteral("7. 站台分配自动化"),       QStringLiteral("7. Auto Platform Assignment"),  QStringLiteral(":/docs/06_platform_scheduler.md"), QStringLiteral(":/docs/en/06_platform_scheduler.md")},
        {QStringLiteral("07_timetable_import"),   QStringLiteral("8. 时刻表导入与 CSV 转换"), QStringLiteral("8. Timetable Import & CSV"),    QStringLiteral(":/docs/07_timetable_import.md"),   QStringLiteral(":/docs/en/07_timetable_import.md")},
        {QStringLiteral("08_faq"),                QStringLiteral("9. 常见报错与排查 (FAQ)"), QStringLiteral("9. Troubleshooting & FAQ"),     QStringLiteral(":/docs/08_faq.md"),                QStringLiteral(":/docs/en/08_faq.md")},
    };
}

void HelpDialog::refreshLanguageUi() {
    setWindowTitle(m_english
                       ? QStringLiteral("User Manual - TPF Timetable Toolkit")
                       : QStringLiteral("使用手册 - 狂热运输时刻表工具箱"));
    m_tocHeader->setText(m_english ? QStringLiteral("Contents") : QStringLiteral("使用手册目录"));
    m_tocSub->setText(m_english
                          ? QStringLiteral("Keep this window side-by-side. Press F1 anytime to jump to the active page.")
                          : QStringLiteral("本窗口可拖至一侧对照操作，按 F1 可随时定位当前页面说明。"));
    m_langBtn->setText(m_english ? QStringLiteral("中文") : QStringLiteral("English"));
    m_prevBtn->setText(m_english ? QStringLiteral("← Previous") : QStringLiteral("← 上一章"));
    m_nextBtn->setText(m_english ? QStringLiteral("Next →") : QStringLiteral("下一章 →"));

    const int keepRow = m_currentIndex;
    const QSignalBlocker blocker(m_tocList);
    m_tocList->clear();
    for (const auto& doc : m_docs) {
        m_tocList->addItem(m_english ? doc.titleEn : doc.titleZh);
    }
    if (keepRow >= 0 && keepRow < m_docs.size()) {
        m_tocList->setCurrentRow(keepRow);
    }
}

void HelpDialog::openSection(const QString& docId) {
    int targetIdx = 0;
    for (int i = 0; i < m_docs.size(); ++i) {
        if (m_docs[i].id == docId) {
            targetIdx = i;
            break;
        }
    }
    m_tocList->setCurrentRow(targetIdx);
    show();
    if (isMinimized()) {
        showNormal();
    }
    raise();
    activateWindow();
}

QString HelpDialog::preprocessMarkdown(const QString& rawMarkdown, bool english) {
    QString text = rawMarkdown;
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));

    static const QRegularExpression mermaidRe(
        QStringLiteral("```mermaid\\n[\\s\\S]*?```"));
    text.replace(mermaidRe,
                 english ? QStringLiteral("![Workflow Overview](tpft-workflow-en.png)")
                         : QStringLiteral("![整体工作流](tpft-workflow.png)"));

    static const QRegularExpression hrRe(QStringLiteral("(?m)^\\s*---\\s*$"));
    text.replace(hrRe, QString());

    static const QRegularExpression anchorRe(QStringLiteral("\\s*\\{#[^}]+\\}"));
    text.replace(anchorRe, QString());

    return text;
}

void HelpDialog::applyGitHubStyle(int bodyPx) {
    QTextDocument* doc = m_viewer->document();
    doc->setDocumentMargin(26);
    doc->setDefaultFont(makeBodyFont(bodyPx));
    doc->setIndentWidth(24);

    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        const int level = bf.headingLevel();
        const bool codeFence = bf.hasProperty(QTextFormat::BlockCodeFence);
        const bool inList = b.textList() != nullptr;

        if (level > 0) {
            QFont f = makeBodyFont(headingPixelSize(level, bodyPx));
            f.setBold(true);
            QTextCharFormat cf;
            cf.setFont(f);
            cf.setForeground(kDocText);
            mergeBlockCharFormat(b, cf);

            bf.setTopMargin(level == 1 ? 4 : (level == 2 ? 22 : 16));
            bf.setBottomMargin(level <= 2 ? 10 : 8);
            bf.setLineHeight(130, QTextBlockFormat::ProportionalHeight);
        } else if (codeFence) {
            bf.setTopMargin(2);
            bf.setBottomMargin(2);
            bf.setLeftMargin(14);
            bf.setRightMargin(14);
            bf.setBackground(QBrush(kDocSubtle));
            bf.setLineHeight(145, QTextBlockFormat::ProportionalHeight);

            QTextCharFormat cf;
            cf.setFont(makeMonoFont(bodyPx));
            cf.setForeground(kDocText);
            mergeBlockCharFormat(b, cf);
        } else {
            bf.setTopMargin(0);
            bf.setBottomMargin(inList ? 5 : 10);
            bf.setLineHeight(inList ? 155 : 165, QTextBlockFormat::ProportionalHeight);

            QTextCharFormat cf;
            cf.setFont(makeBodyFont(bodyPx));
            mergeBlockCharFormat(b, cf);
        }

        setBlockFormatSafe(b, bf);
    }

    struct InlineEdit {
        int pos;
        int len;
        QTextCharFormat fmt;
    };
    QVector<InlineEdit> edits;

    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const bool codeFence = b.blockFormat().hasProperty(QTextFormat::BlockCodeFence);
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid()) continue;
            QTextCharFormat f = frag.charFormat();
            bool changed = false;

            if (f.isAnchor()) {
                f.setForeground(kDocLink);
                f.setFontUnderline(true);
                changed = true;
            }
            if (!codeFence && isMonospaceFormat(f)) {
                f.setBackground(kDocInlineCode);
                f.setFont(makeMonoFont(bodyPx));
                f.setForeground(kDocText);
                changed = true;
            }
            if (changed) {
                edits.push_back(InlineEdit{frag.position(), frag.length(), f});
            }
        }
    }
    for (const auto& e : edits) {
        QTextCursor c(doc);
        c.setPosition(e.pos);
        c.setPosition(e.pos + e.len, QTextCursor::KeepAnchor);
        c.setCharFormat(e.fmt);
    }

    styleTablesRecursive(doc, doc->rootFrame(), bodyPx);
    addHeadingRules(doc, bodyPx);
}

void HelpDialog::loadDocByIndex(int index) {
    if (index < 0 || index >= m_docs.size()) return;
    m_currentIndex = index;
    const auto& doc = m_docs[index];

    m_headerTitle->setText(m_english ? doc.titleEn : doc.titleZh);
    m_prevBtn->setEnabled(index > 0);
    m_nextBtn->setEnabled(index + 1 < m_docs.size());

    const QString path = m_english ? doc.resourcePathEn : doc.resourcePathZh;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        m_viewer->setPlainText(QStringLiteral("Failed to load documentation resource: %1").arg(path));
        return;
    }
    const QString raw = QString::fromUtf8(f.readAll());
    const QString html = convertMarkdownWithCalloutCards(preprocessMarkdown(raw, m_english), m_english);
    m_viewer->setHtml(html);
    applyGitHubStyle(m_bodyFontPx);
    m_viewer->verticalScrollBar()->setValue(0);
}

}  // namespace tpft
