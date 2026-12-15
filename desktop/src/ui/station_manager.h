#pragma once
#include "data/project_model.h"
class QWidget;
namespace tpft {
class MapCanvas;
bool manageStations(QWidget* parent, const QString& project, const ProfilerModel& model,
                    MapCanvas* map, const QString& initial = {});
}
