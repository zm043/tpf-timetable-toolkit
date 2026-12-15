#pragma once
#include "data/station_layout.h"
#include "data/save_loader.h"
#include <QSet>

namespace tpft {
struct StationRelation {
    QStringList members;
    QString name, through;
    QString display = "auto"; // auto, together, apart
    bool joint = false;
    bool automatic = false;
    QString key() const;
};

struct StationRelations {
    QMap<QString, StationRelation> groups;
    QSet<QString> separate;
    static StationRelations read(const QJsonObject& root);
    static StationRelations load(const QString& path);
    void discover(const QMap<QString, StationNode>& nodes, const StationLayoutLibrary* yards = nullptr);
    void put(StationRelation group);
    StationRelation find(const QString& id) const;
    bool save(const QString& path, const StationLayoutLibrary* yards, QString* error) const;
    void resolveVisits(SaveMapData& data) const;
};
bool freightNode(const StationNode& node);
bool joinYards(StationLayoutLibrary& lib, const StationRelation& group);
}
