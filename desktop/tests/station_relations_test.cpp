#include "data/station_relations.h"

#include <QCoreApplication>
#include <QDebug>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        qFatal("Station relation test failed: %s", message);
    }
}

tpft::StationNode station(const QString& id,
                          const QString& name,
                          const QString& building,
                          const QString& kind) {
    tpft::StationNode node;
    node.id = id;
    node.name = name;
    node.constructionId = building;
    node.railKind = kind;
    return node;
}

tpft::StationLayout yard(const QString& id,
                         const QString& name,
                         qint64 edgeId,
                         int platform,
                         qint64 nodeId) {
    tpft::StationLayout layout;
    layout.stationId = id;
    layout.name = name;
    layout.edges.append({edgeId, nodeId, nodeId + 1, 0, 0, 1, 0, 80,
                         true, true, platform, 0, false, id});
    return layout;
}

void testBuildingDiscoveryAndManualAssociation() {
    QMap<QString, tpft::StationNode> nodes;
    nodes.insert("101", station("101", "Suzhou West", "500", "passenger"));
    nodes.insert("102", station("102", "Suzhou West Freight Yard", "500", "cargo"));
    nodes.insert("201", station("201", "Danyang", "600", "passenger"));
    nodes.insert("202", station("202", "Danyang Freight Yard", "601", "cargo"));

    tpft::StationRelations relations;
    relations.discover(nodes);
    require(relations.find("101").members.size() == 2,
            "Passenger and freight stations in one building should be grouped automatically");
    require(relations.find("202").members.isEmpty(),
            "Stations in separate buildings must stay separate by default");

    tpft::StationRelation manual;
    manual.members = {"201", "202"};
    manual.name = "Danyang Joint";
    manual.joint = true;
    relations.put(manual);
    relations.discover(nodes);
    require(relations.find("201").members.contains("202") && relations.find("201").joint,
            "Manual association should persist across automatic discovery");

    tpft::StationRelations explicitlySeparate;
    explicitlySeparate.separate.insert(QStringList{"101", "102"}.join('_'));
    explicitlySeparate.discover(nodes);
    require(explicitlySeparate.find("101").members.isEmpty(),
            "An explicit split should override same-building discovery");

    tpft::RecordedTrack splitTrack;
    tpft::TrajectoryPoint splitThrough;
    splitThrough.inStationGroupId = 101;
    splitThrough.trackGroup = 102;
    splitTrack.points.append(splitThrough);
    tpft::SaveMapData splitData;
    splitData.nodes = nodes;
    splitData.tracks.append(splitTrack);
    explicitlySeparate.resolveVisits(splitData);
    require(splitData.tracks.first().points.first().inStationGroupId == 101,
            "An explicit split must prevent shared-building reassignment");
}

void testVisitResolution() {
    tpft::SaveMapData shared;
    shared.nodes.insert("101", station("101", "Passenger", "500", "passenger"));
    shared.nodes.insert("102", station("102", "Freight", "500", "cargo"));
    tpft::StationRelations relations;
    relations.discover(shared.nodes);

    tpft::RecordedTrack sharedTrack;
    tpft::TrajectoryPoint before;
    before.inStationGroupId = 101;
    tpft::TrajectoryPoint stop;
    stop.inStationGroupId = 101;
    stop.state = 2;
    stop.terminalGroup = 102;
    tpft::TrajectoryPoint after;
    after.inStationGroupId = 101;
    sharedTrack.points = {before, stop, after};
    shared.tracks.append(sharedTrack);
    relations.resolveVisits(shared);
    for (const auto& point : shared.tracks.first().points) {
        require(point.inStationGroupId == 102,
                "A stop terminal in a shared building should determine the visit station");
    }

    tpft::SaveMapData separate;
    separate.nodes.insert("201", station("201", "Danyang", "600", "passenger"));
    separate.nodes.insert("202", station("202", "Danyang Freight Yard", "601", "cargo"));
    tpft::RecordedTrack throughTrack;
    tpft::TrajectoryPoint through;
    through.inStationGroupId = 201;
    through.trackGroup = 202;
    throughTrack.points.append(through);
    separate.tracks.append(throughTrack);
    relations.resolveVisits(separate);
    require(separate.tracks.first().points.first().inStationGroupId == 201,
            "Manual map or yard association must not reassign a route across buildings");
}

void testLegacyDiscoveryAndPlatformOwnership() {
    QMap<QString, tpft::StationNode> nodes;
    nodes.insert("301", station("301", "Nanxun", "", "passenger"));
    nodes.insert("302", station("302", "Nanxun Freight Yard", "", "cargo"));
    nodes.insert("401", station("401", "Danyang", "", "passenger"));
    nodes.insert("402", station("402", "Danyang Freight Yard", "", "cargo"));

    tpft::StationLayoutLibrary library;
    library.stations.insert("301", yard("301", "Nanxun", 900, 1, 1));
    library.stations.insert("302", yard("302", "Nanxun Freight Yard", 900, 1, 1));
    library.stations.insert("401", yard("401", "Danyang", 901, 1, 3));
    library.stations.insert("402", yard("402", "Danyang Freight Yard", 902, 1, 5));

    tpft::StationRelations relations;
    relations.discover(nodes, &library);
    require(relations.find("301").members.size() == 2,
            "Legacy stations with exactly matching station-edge sets should be grouped");
    require(relations.find("401").members.isEmpty(),
            "Nearby or related station yards with different edges should not be auto-grouped");

    const auto merged = tpft::buildMergedStationLayout(
        {yard("P", "Passenger", 77, 1, 10), yard("Q", "Freight", 77, 1, 10)}, "Joint");
    require(merged.edges.size() == 1, "The shared physical rail edge should be stored once");
    require(merged.platformClaims.size() == 2,
            "Both station groups must retain their local platform claims on the shared edge");
    const auto restored = tpft::StationLayout::fromJson(merged.toJson());
    require(restored.platformClaims.size() == 2
                && restored.platformClaims[0].ownerStationId != restored.platformClaims[1].ownerStationId,
            "Platform ownership should survive project serialization");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    testBuildingDiscoveryAndManualAssociation();
    testVisitResolution();
    testLegacyDiscoveryAndPlatformOwnership();
    qInfo() << "Station relation tests passed";
    return 0;
}
