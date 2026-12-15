#ifndef TPF_TIMETABLE_TOOLKIT_STANDARDIZER_TAB_H
#define TPF_TIMETABLE_TOOLKIT_STANDARDIZER_TAB_H

#include "project/project_config.h"

#include <QJsonObject>
#include <QString>
#include <QVector>
#include <QWidget>

class QCheckBox;
class QDoubleSpinBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace tpft {

struct EmuSpeedInterval {
    int minKmh = 0;
    int maxKmh = 600;
    double weightT = 55.0;
    double kwPerTon = 22.0;
    double knPerTon = 0.68;
};

struct LocoSpeedInterval {
    int minKmh = 0;
    int maxKmh = 300;
    double weightT = 126.0;
    double powerKw = 7200.0;
    double tractiveEffortKn = 420.0;
};

struct StandardizerConfig {
    QString modDirPath;
    bool standardizeEMUs = false;
    bool standardizeCoaches = false;
    bool standardizeLocomotives = false;
    bool halveDoubleUnitLocos = false;
    double coachWeightT = 48.0;
    QVector<EmuSpeedInterval> emuRanges;
    QVector<LocoSpeedInterval> locoRanges;

    static StandardizerConfig makeRecommendedDefaults();
    QString computeSignature() const;
    QString toLuaConfigText() const;

    QJsonObject toJson() const;
    static StandardizerConfig fromJson(const QJsonObject& obj);
};

// Interactive horizontal segmented bar with draggable vertical dividers,
// click-to-add mode, and click/right-click-to-delete mode.
class SpeedRangeBar : public QWidget {
    Q_OBJECT

public:
    explicit SpeedRangeBar(int minVal, int maxVal, int stepKmh, QWidget* parent = nullptr);

    void setDividers(const QVector<int>& dividers);
    QVector<int> dividers() const { return m_dividers; }

    void setAddMode(bool enabled);
    void setDeleteMode(bool enabled);

signals:
    void dividersChanged(const QVector<int>& dividers);
    void dividerDragFinished();
    void dividerAdded(int insertIntervalIdx, int speedKmh);
    void dividerRemoved(int removedDividerIdx);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QRectF barRect() const;
    qreal speedToX(int kmh) const;
    int xToSpeedSnapped(qreal x) const;
    int hitDivider(const QPointF& pos) const;

    int m_minVal = 0;
    int m_maxVal = 600;
    int m_stepKmh = 5;
    QVector<int> m_dividers;  // sorted strictly increasing interior breakpoints
    int m_dragIdx = -1;
    bool m_dragChanged = false;
    int m_hoverIdx = -1;
    bool m_addMode = false;
    bool m_deleteMode = false;
};

class StandardizerTab : public QWidget {
    Q_OBJECT

public:
    explicit StandardizerTab(const ProjectConfig& config,
                             const QJsonObject* preloadedRoot = nullptr,
                             QWidget* parent = nullptr);
    ~StandardizerTab() override;

private slots:
    void onBrowseModDir();
    void onAutoDetectModDir();
    void onWriteModConfig();

    void onEmuDividersChanged(const QVector<int>& divs);
    void onEmuDividerAdded(int intervalIdx, int speedKmh);
    void onEmuDividerRemoved(int dividerIdx);
    void onResetEmuDefaults();

    void onLocoDividersChanged(const QVector<int>& divs);
    void onLocoDividerAdded(int intervalIdx, int speedKmh);
    void onLocoDividerRemoved(int dividerIdx);
    void onResetLocoDefaults();

private:
    void loadFromProjectFile(const QJsonObject* preloadedRoot = nullptr);
    void persistToProjectFile();
    void schedulePersistAndRefresh(int delayMs = 250);
    void flushPendingPersist();
    void rebuildEmuCards();
    void rebuildLocoCards();
    void updateEmuCardTitles();
    void updateLocoCardTitles();
    void syncBarsFromConfig();
    void refreshModSyncStatus();
    QString detectStandardizerModDir(bool includeWorkshopScan = true) const;

    ProjectConfig m_projectConfig;
    StandardizerConfig m_cfg;
    QTimer* m_saveTimer = nullptr;
    bool m_dirty = false;

    QLineEdit* m_modPathEdit = nullptr;
    QLabel* m_syncStatusLabel = nullptr;
    QPushButton* m_writeBtn = nullptr;

    // EMU block
    QCheckBox* m_emuEnableCheck = nullptr;
    QPushButton* m_emuAddBtn = nullptr;
    QPushButton* m_emuDelBtn = nullptr;
    SpeedRangeBar* m_emuBar = nullptr;
    QHBoxLayout* m_emuCardsLayout = nullptr;
    QWidget* m_emuCardsHost = nullptr;
    QVector<QLabel*> m_emuTitleLabels;

    // Loco block
    QCheckBox* m_locoEnableCheck = nullptr;
    QCheckBox* m_doubleLocoHalveCheck = nullptr;
    QCheckBox* m_coachEnableCheck = nullptr;
    QDoubleSpinBox* m_coachWeightSpin = nullptr;
    QPushButton* m_locoAddBtn = nullptr;
    QPushButton* m_locoDelBtn = nullptr;
    SpeedRangeBar* m_locoBar = nullptr;
    QHBoxLayout* m_locoCardsLayout = nullptr;
    QWidget* m_locoCardsHost = nullptr;
    QVector<QLabel*> m_locoTitleLabels;
};

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_STANDARDIZER_TAB_H
