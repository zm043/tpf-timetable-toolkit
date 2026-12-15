#ifndef TPFT_UI_THEME_H
#define TPFT_UI_THEME_H

#include <QColor>
#include <QFont>
#include <QIcon>
#include <QString>

#include <array>

class QApplication;
class QWidget;

namespace tpft::theme {

// ---- Neutral palette (Slate) ----
constexpr QRgb kTextPrimary   = 0xFF0F172A;
constexpr QRgb kTextSecondary = 0xFF475569;
constexpr QRgb kTextMuted     = 0xFF64748B;
constexpr QRgb kBorder        = 0xFFCBD5E1;
constexpr QRgb kSurface       = 0xFFFFFFFF;
constexpr QRgb kCanvas        = 0xFFF8FAFC;
constexpr QRgb kWindow        = 0xFFF1F5F9;

// ---- UI state colors ----
constexpr QRgb kAccent        = 0xFF2563EB;
constexpr QRgb kAccentHover   = 0xFF1D4ED8;
constexpr QRgb kDanger        = 0xFFDC2626;
constexpr QRgb kDangerSoft    = 0xFFFEF2F2;
constexpr QRgb kWarning       = 0xFFD97706;
constexpr QRgb kWarningSoft   = 0xFFFFFBEB;
constexpr QRgb kSuccess       = 0xFF059669;
constexpr QRgb kSuccessSoft   = 0xFFECFDF5;
constexpr QRgb kInfoSoft      = 0xFFEFF6FF;

// ---- Data encoding colors (consistent across all maps & charts) ----
namespace data {
constexpr QRgb kStop      = 0xFF0284C7;  // Blue: stop (solid dot / solid stub)
constexpr QRgb kPass      = 0xFF7C3AED;  // Violet: pass-through (hollow ring / dashed stub)
constexpr QRgb kMissing   = 0xFF94A3B8;  // Slate: missing data
constexpr QRgb kComplete  = 0xFF059669;  // Emerald: complete data
constexpr QRgb kArrival   = 0xFF2563EB;  // Blue: arrival route (colorblind-safe)
constexpr QRgb kDeparture = 0xFFEA580C;  // Orange: departure route (colorblind-safe)
constexpr QRgb kConflict  = 0xFFDC2626;  // Pure Red: exclusive conflict / error
}  // namespace data

// ---- OpenRailwayMap-inspired 4-bin speed palette (high legibility on #F8FAFC) ----
struct SpeedBin {
    double minKmh;
    QRgb color;
    qreal width;
    const char* label;
};

const std::array<SpeedBin, 4>& speedBins();
const SpeedBin& speedBinForKmh(double kmh);

// ---- Cross-platform relative typography ----
enum class TextRole {
    Display,
    Title,
    Heading,
    Body,
    Caption,
    Micro
};

QFont baseFont();
QFont font(TextRole role);
QFont tabularFont(TextRole role = TextRole::Body);

// ---- Global theme & stylesheet ----
QString appStyleSheet();
void applyAppTheme(QApplication& app);

// ---- Crisp painter-rendered vector icons (no external .qrc/.ico required) ----
enum class IconKind {
    SkipBack,
    Play,
    Pause,
    SkipForward,
    Folder,
    Refresh,
    Settings,
    Warning,
    Check
};

QIcon makeIcon(IconKind kind, const QColor& color = QColor(kTextPrimary), int size = 16);
QIcon makeAppIcon();

// ---- Lightweight non-blocking bottom-right toast ----
void showToast(QWidget* anchorWindow, const QString& text, bool isWarning = false, int durationMs = 2600);

}  // namespace tpft::theme

#endif  // TPFT_UI_THEME_H
