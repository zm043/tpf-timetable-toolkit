#ifndef TPF_TIMETABLE_TOOLKIT_IMPORT_REVIEW_DIALOG_H
#define TPF_TIMETABLE_TOOLKIT_IMPORT_REVIEW_DIALOG_H

#include "data/save_loader.h"
#include "data/topology_builder.h"

#include <QDialog>
#include <QString>
#include <QVector>

class QCheckBox;
class QLabel;
class QPushButton;

namespace tpft {

struct ChartStationTick {
    QString nodeId;
    QString name;
    double mileageM = 0.0;
};

enum class TrackSpacingStatus {
    Normal = 0,       // Standard double-track parallel (1.5m ~ 7.5m) -> Blue #2563EB
    TooWide = 1,      // > 7.5m (possible wrong track / detour) -> Warning Red #EF4444
    Overlapping = 2,  // < 1.5m (single-track / shared track) -> Warning Amber #F59E0B
};

struct ChartCurvePoint {
    double mileageM = 0.0;
    double speedKmh = 0.0;
    double worldX = 0.0;
    double worldY = 0.0;
    TrackSpacingStatus spacingStatus = TrackSpacingStatus::Normal;
};

struct ChartCurve {
    bool isOutbound = true;  // true = Left->Right, false = Right->Left
    QVector<ChartCurvePoint> points;
};

struct TrainReviewPageData {
    QString trainTitle;
    QString subtitle;
    double totalMileageM = 0.0;
    double maxSpeedKmh = 0.0;
    double maxDivergenceM = 0.0;
    int wideWarningCount = 0;
    int overlapWarningCount = 0;

    QVector<ChartStationTick> stations;
    QVector<ChartCurve> curves;  // Both Up & Down legs folded onto [0, totalMileageM]
};

class SpeedProfileChart;

class ImportReviewDialog : public QDialog {
    Q_OBJECT

public:
    explicit ImportReviewDialog(const SaveMapData& saveData, QWidget* parent = nullptr);

    bool hasPages() const { return !m_pages.isEmpty(); }
    void setImportPreview(const SaveImportPreview& preview);
    bool overwriteMatchedSegments() const;
    QStringList selectedObsoleteDirectSegmentIds() const;

private slots:
    void onPrevPage();
    void onNextPage();

private:
    void buildPages(const SaveMapData& saveData);
    void showPage(int index);

    QVector<TrainReviewPageData> m_pages;
    int m_currentIndex = 0;

    SaveImportPreview m_preview;
    QWidget* m_previewBanner = nullptr;
    QLabel* m_previewSummaryLabel = nullptr;
    QCheckBox* m_overwriteCheck = nullptr;
    QCheckBox* m_cleanObsoleteDirectCheck = nullptr;
    QLabel* m_obsoleteDirectHintLabel = nullptr;

    QLabel* m_pageCounterLabel = nullptr;
    QLabel* m_trainTitleLabel = nullptr;
    QLabel* m_statusBannerLabel = nullptr;
    SpeedProfileChart* m_chart = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QPushButton* m_confirmBtn = nullptr;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_IMPORT_REVIEW_DIALOG_H
