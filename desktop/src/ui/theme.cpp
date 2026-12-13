#include "ui/theme.h"

#include <QApplication>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QPointer>
#include <QStyleHints>
#include <QTimer>
#include <QWidget>

#include <algorithm>

namespace tpft::theme {

const std::array<SpeedBin, 4>& speedBins() {
    static const std::array<SpeedBin, 4> kBins = {{
        {0.0,   0xFFB8B200, 2.5, "< 120 km/h"},
        {120.0, 0xFFFF8F00, 3.0, "120–200 km/h"},
        {200.0, 0xFF0284C7, 3.6, "200–300 km/h"},
        {300.0, 0xFFDC2626, 4.4, "≥ 300 km/h"},
    }};
    return kBins;
}

const SpeedBin& speedBinForKmh(double kmh) {
    const auto& bins = speedBins();
    for (int i = static_cast<int>(bins.size()) - 1; i >= 0; --i) {
        if (kmh >= bins[static_cast<std::size_t>(i)].minKmh) {
            return bins[static_cast<std::size_t>(i)];
        }
    }
    return bins[0];
}

QFont baseFont() {
    QFont f = QApplication::font();
#if defined(Q_OS_WIN)
    f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei UI")});
#elif defined(Q_OS_MACOS)
    f.setFamilies({QStringLiteral(".AppleSystemUIFont"), QStringLiteral("PingFang SC")});
#endif
    if (f.pointSizeF() <= 0.0) {
        f.setPointSizeF(9.5);
    }
    return f;
}

QFont font(TextRole role) {
    QFont f = baseFont();
    const qreal b = f.pointSizeF();
    switch (role) {
    case TextRole::Display:
        f.setPointSizeF(b * 1.70);
        f.setWeight(QFont::DemiBold);
        break;
    case TextRole::Title:
        f.setPointSizeF(b * 1.28);
        f.setWeight(QFont::DemiBold);
        break;
    case TextRole::Heading:
        f.setPointSizeF(b * 1.08);
        f.setWeight(QFont::DemiBold);
        break;
    case TextRole::Body:
        break;
    case TextRole::Caption:
        f.setPointSizeF(std::max(b * 0.92, 8.5));
        break;
    case TextRole::Micro:
        f.setPointSizeF(std::max(b * 0.85, 8.0));
        break;
    }
    return f;
}

QFont tabularFont(TextRole role) {
    QFont f = font(role);
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    f.setFeature(QFont::Tag("tnum"), 1);
#endif
    return f;
}

QString appStyleSheet() {
    return QStringLiteral(R"(
QPushButton[variant="primary"] {
    background-color: #2563EB;
    color: #FFFFFF;
    border: 1px solid #1D4ED8;
    border-radius: 5px;
    padding: 5px 14px;
    font-weight: 600;
    min-height: 22px;
}
QPushButton[variant="primary"]:hover {
    background-color: #1D4ED8;
}
QPushButton[variant="primary"]:pressed {
    background-color: #1E40AF;
}
QPushButton[variant="primary"]:disabled {
    background-color: #BFDBFE;
    border-color: #BFDBFE;
    color: #EFF6FF;
}
QPushButton[variant="primary"]:focus {
    outline: none;
    border: 2px solid #93C5FD;
}

QPushButton[variant="danger"] {
    background-color: #FFFFFF;
    color: #B91C1C;
    border: 1px solid #FCA5A5;
    border-radius: 5px;
    padding: 5px 12px;
    min-height: 22px;
}
QPushButton[variant="danger"]:hover {
    background-color: #FEF2F2;
    border-color: #F87171;
}
QPushButton[variant="danger"]:checked,
QPushButton[variant="danger"]:pressed {
    background-color: #DC2626;
    color: #FFFFFF;
    border-color: #B91C1C;
}
QPushButton[variant="danger"]:disabled {
    background-color: #F8FAFC;
    color: #CBD5E1;
    border-color: #E2E8F0;
}

QPushButton[variant="subtle"] {
    background-color: #F8FAFC;
    color: #334155;
    border: 1px solid #CBD5E1;
    border-radius: 5px;
    padding: 4px 10px;
}
QPushButton[variant="subtle"]:hover {
    background-color: #EFF6FF;
    border-color: #93C5FD;
    color: #1E40AF;
}
QPushButton[variant="subtle"]:pressed {
    background-color: #DBEAFE;
}
QPushButton[variant="subtle"]:disabled {
    color: #94A3B8;
    background-color: #F8FAFC;
    border-color: #E2E8F0;
}

QPushButton[segmented="true"] {
    background-color: #F8FAFC;
    color: #334155;
    border: 1px solid #CBD5E1;
    border-radius: 4px;
    padding: 4px 10px;
    min-height: 22px;
}
QPushButton[segmented="true"]:hover {
    background-color: #F1F5F9;
    border-color: #94A3B8;
}
QPushButton[segmented="true"]:checked {
    background-color: #2563EB;
    color: #FFFFFF;
    border-color: #1D4ED8;
    font-weight: 600;
}
QPushButton[segmented="true"][variant="danger"]:checked {
    background-color: #DC2626;
    color: #FFFFFF;
    border-color: #B91C1C;
    font-weight: 600;
}

QLabel[role="secondary"] {
    color: #475569;
}
QLabel[role="hint"] {
    color: #64748B;
}
QLabel[role="heading"] {
    color: #0F172A;
    font-weight: 600;
}

QFrame[banner="info"] {
    background-color: #EFF6FF;
    border: 1px solid #93C5FD;
    border-radius: 6px;
}
QFrame[banner="danger"] {
    background-color: #FEF2F2;
    border: 1px solid #FCA5A5;
    border-radius: 6px;
}
QFrame[banner="warning"] {
    background-color: #FFFBEB;
    border: 1px solid #FCD34D;
    border-radius: 6px;
}
QFrame[banner="success"] {
    background-color: #ECFDF5;
    border: 1px solid #6EE7B7;
    border-radius: 6px;
}
QFrame[banner] QLabel {
    border: none;
    background: transparent;
}

QSplitter::handle {
    background-color: #E2E8F0;
}
QSplitter::handle:horizontal {
    width: 2px;
}
QSplitter::handle:vertical {
    height: 2px;
}
QSplitter::handle:hover {
    background-color: #94A3B8;
}

QWidget:disabled {
    color: #94A3B8;
}
)");
}

void applyAppTheme(QApplication& app) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Light);
#else
    QApplication::setStyle(QStringLiteral("Fusion"));
    QPalette pal;
    pal.setColor(QPalette::Window, QColor(kWindow));
    pal.setColor(QPalette::WindowText, QColor(kTextPrimary));
    pal.setColor(QPalette::Base, QColor(kSurface));
    pal.setColor(QPalette::AlternateBase, QColor(kCanvas));
    pal.setColor(QPalette::Text, QColor(kTextPrimary));
    pal.setColor(QPalette::Button, QColor(kSurface));
    pal.setColor(QPalette::ButtonText, QColor(kTextPrimary));
    pal.setColor(QPalette::Highlight, QColor(kAccent));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(pal);
#endif
    app.setFont(baseFont());
    app.setStyleSheet(appStyleSheet());
}

QIcon makeIcon(IconKind kind, const QColor& color, int size) {
    QPixmap pm(size * 2, size * 2);
    pm.setDevicePixelRatio(2.0);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal s = static_cast<qreal>(size);

    switch (kind) {
    case IconKind::SkipBack: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(s * 0.16, s * 0.22, s * 0.14, s * 0.56), 1.0, 1.0);
        QPolygonF tri;
        tri << QPointF(s * 0.84, s * 0.22)
            << QPointF(s * 0.84, s * 0.78)
            << QPointF(s * 0.34, s * 0.50);
        p.drawPolygon(tri);
        break;
    }
    case IconKind::Play: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPolygonF tri;
        tri << QPointF(s * 0.26, s * 0.18)
            << QPointF(s * 0.26, s * 0.82)
            << QPointF(s * 0.82, s * 0.50);
        p.drawPolygon(tri);
        break;
    }
    case IconKind::Pause: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(s * 0.22, s * 0.20, s * 0.20, s * 0.60), 1.5, 1.5);
        p.drawRoundedRect(QRectF(s * 0.58, s * 0.20, s * 0.20, s * 0.60), 1.5, 1.5);
        break;
    }
    case IconKind::SkipForward: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPolygonF tri;
        tri << QPointF(s * 0.16, s * 0.22)
            << QPointF(s * 0.16, s * 0.78)
            << QPointF(s * 0.66, s * 0.50);
        p.drawPolygon(tri);
        p.drawRoundedRect(QRectF(s * 0.70, s * 0.22, s * 0.14, s * 0.56), 1.0, 1.0);
        break;
    }
    case IconKind::Folder: {
        QPen pen(color, std::max(1.4, s * 0.10), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPainterPath path;
        path.moveTo(s * 0.14, s * 0.28);
        path.lineTo(s * 0.42, s * 0.28);
        path.lineTo(s * 0.52, s * 0.38);
        path.lineTo(s * 0.86, s * 0.38);
        path.lineTo(s * 0.86, s * 0.78);
        path.lineTo(s * 0.14, s * 0.78);
        path.closeSubpath();
        p.drawPath(path);
        break;
    }
    case IconKind::Refresh: {
        QPen pen(color, std::max(1.5, s * 0.11), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const QRectF arcRect(s * 0.20, s * 0.20, s * 0.60, s * 0.60);
        p.drawArc(arcRect, 35 * 16, 285 * 16);
        QPolygonF head;
        head << QPointF(s * 0.80, s * 0.18)
             << QPointF(s * 0.82, s * 0.42)
             << QPointF(s * 0.60, s * 0.36);
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPolygon(head);
        break;
    }
    case IconKind::Settings: {
        QPen pen(color, std::max(1.5, s * 0.10));
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.20, s * 0.20);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.34, s * 0.34);
        break;
    }
    case IconKind::Warning: {
        QPen pen(color, std::max(1.5, s * 0.10), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPolygonF tri;
        tri << QPointF(s * 0.50, s * 0.16)
            << QPointF(s * 0.86, s * 0.82)
            << QPointF(s * 0.14, s * 0.82);
        p.drawPolygon(tri);
        p.drawLine(QPointF(s * 0.50, s * 0.40), QPointF(s * 0.50, s * 0.60));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(s * 0.50, s * 0.71), s * 0.05, s * 0.05);
        break;
    }
    case IconKind::Check: {
        QPen pen(color, std::max(1.6, s * 0.12), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        QPainterPath path;
        path.moveTo(s * 0.20, s * 0.52);
        path.lineTo(s * 0.42, s * 0.74);
        path.lineTo(s * 0.82, s * 0.28);
        p.drawPath(path);
        break;
    }
    }

    p.end();
    return QIcon(pm);
}

QIcon makeAppIcon() {
    QIcon icon;
    const QPixmap base(QStringLiteral(":/resources/icons/app_icon.png"));
    if (!base.isNull()) {
        const int sizes[] = {16, 24, 32, 48, 64, 128, 256};
        for (int sz : sizes) {
            icon.addPixmap(base.scaled(sz, sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
        return icon;
    }

    const int sizes[] = {16, 32, 64, 128};
    for (int sz : sizes) {
        QPixmap pm(sz, sz);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal s = static_cast<qreal>(sz);

        // Rounded deep-blue badge
        QLinearGradient grad(0, 0, s, s);
        grad.setColorAt(0.0, QColor(0xFF1D4ED8));
        grad.setColorAt(1.0, QColor(0xFF0F172A));
        p.setPen(Qt::NoPen);
        p.setBrush(grad);
        p.drawRoundedRect(QRectF(s * 0.06, s * 0.06, s * 0.88, s * 0.88), s * 0.22, s * 0.22);

        // Stylized twin rail lines + switch diagonal (timetable diagram vibe)
        QPen trackPen(QColor(0xFFE0F2FE), std::max(1.2, s * 0.065), Qt::SolidLine, Qt::RoundCap);
        p.setPen(trackPen);
        p.drawLine(QPointF(s * 0.22, s * 0.34), QPointF(s * 0.78, s * 0.34));
        p.drawLine(QPointF(s * 0.22, s * 0.66), QPointF(s * 0.78, s * 0.66));

        QPen diagPen(QColor(0xFF38BDF8), std::max(1.2, s * 0.065), Qt::SolidLine, Qt::RoundCap);
        p.setPen(diagPen);
        p.drawLine(QPointF(s * 0.34, s * 0.66), QPointF(s * 0.66, s * 0.34));

        // Station node dots
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xFFFFFFFF));
        const qreal r = std::max(1.4, s * 0.085);
        p.drawEllipse(QPointF(s * 0.34, s * 0.66), r, r);
        p.drawEllipse(QPointF(s * 0.66, s * 0.34), r, r);

        // Warm amber accent dot (schedule pulse)
        p.setBrush(QColor(0xFFF59E0B));
        p.drawEllipse(QPointF(s * 0.74, s * 0.66), r * 0.9, r * 0.9);

        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

void showToast(QWidget* anchorWindow, const QString& text, bool isWarning, int durationMs) {
    if (!anchorWindow || text.trimmed().isEmpty()) {
        return;
    }
    QWidget* host = anchorWindow->window();
    if (!host) {
        return;
    }

    // Remove previous active toast on the same host window
    if (auto* prev = host->findChild<QLabel*>(QStringLiteral("__tpft_toast_label"))) {
        prev->deleteLater();
    }

    auto* toast = new QLabel(text, host);
    toast->setObjectName(QStringLiteral("__tpft_toast_label"));
    toast->setFont(font(TextRole::Caption));
    toast->setWordWrap(true);
    toast->setMaximumWidth(std::min(460, std::max(240, host->width() - 48)));
    toast->setAttribute(Qt::WA_TransparentForMouseEvents, true);

    if (isWarning) {
        toast->setStyleSheet(QStringLiteral(
            "QLabel { background-color: #FFFBEB; color: #92400E; "
            "border: 1px solid #F59E0B; border-radius: 6px; padding: 8px 14px; font-weight: 600; }"));
    } else {
        toast->setStyleSheet(QStringLiteral(
            "QLabel { background-color: #0F172A; color: #F8FAFC; "
            "border: 1px solid #334155; border-radius: 6px; padding: 8px 14px; font-weight: 500; }"));
    }

    toast->adjustSize();
    const int marginX = 20;
    const int marginY = 34;
    const int x = std::max(12, host->width() - toast->width() - marginX);
    const int y = std::max(12, host->height() - toast->height() - marginY);
    toast->move(x, y);
    toast->show();
    toast->raise();

    QPointer<QLabel> safeToast(toast);
    QTimer::singleShot(std::max(1000, durationMs), host, [safeToast]() {
        if (safeToast) {
            safeToast->deleteLater();
        }
    });
}

}  // namespace tpft::theme
