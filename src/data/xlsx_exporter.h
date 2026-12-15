#ifndef TPF_TIMETABLE_TOOLKIT_XLSX_EXPORTER_H
#define TPF_TIMETABLE_TOOLKIT_XLSX_EXPORTER_H

#include "data/project_model.h"

#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

namespace tpft {

struct ExportRoutePlan {
    QString trainName;
    QString rulerId;
    QStringList fullNodeIds;    // Ordered station/waypoint sequence: size = N (>= 2)
    QSet<QString> stopNodeIds;  // Legacy STOP set (used when stopFlags is empty)
    QVector<bool> stopFlags;    // Optional per-position STOP flags (size == N); supports multi-leg turnback routes
    QStringList segmentIds;     // Ordered PhysicalSegment IDs: size = N - 1
    // Optional per-train door animation overrides (< 0 means use ruler's effective door animation)
    double overrideDoorOpenSec = -1.0;
    double overrideDoorCloseSec = -1.0;
    QString vehicleAnimLabel;  // e.g. "CR400AF" or "手动输入" (empty = ruler default)
};

struct ExportResult {
    bool ok = false;
    QString outputPath;
    QString errorSummary;
    QStringList missingItems;
};

// Strictly checks whether the locked ruler has all required stop/pass-through/segment data
// for the requested route. Never silently guesses missing segments; returns itemized missing list.
ExportResult validateExportRoute(const ProfilerModel& model, const ExportRoutePlan& plan);

// Estimates directional leg running times (size == fullNodeIds.size(), index 0 = 0.0, < 0 if unavailable)
// using the exact same physics engine & directional boxes as XLSX export.
QVector<double> estimatePlanLegTimesSec(const ProfilerModel& model, const ExportRoutePlan& plan);

// Validates and writes the formatted .xlsx timetable file via QXlsx.
ExportResult exportRouteToXlsx(const ProfilerModel& model,
                               const ExportRoutePlan& plan,
                               const QString& outputXlsxPath);

}  // namespace tpft

#endif  // TPF_TIMETABLE_TOOLKIT_XLSX_EXPORTER_H
