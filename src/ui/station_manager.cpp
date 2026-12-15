#include "ui/station_manager.h"
#include "ui/map_canvas.h"
#include "core/i18n.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

namespace tpft {
bool manageStations(QWidget* parent, const QString& project, const ProfilerModel& model,
                    MapCanvas* map, const QString& initial) {
    using i18n::tr;
    auto yards = loadStationLayoutsFromProject(project);
    auto relations = StationRelations::load(project);
    auto nodes = model.nodes;
    for (const auto& s : yards.stations) {
        auto add = [&](const StationLayout& source) {
            if (source.stationId.isEmpty() || nodes.contains(source.stationId)) return;
            StationNode n;
            n.id = source.stationId;
            n.name = source.name;
            n.x = source.x; n.y = source.y;
            nodes.insert(n.id,n);
        };
        if (s.isMerged()) for (const auto& id : s.mergedSourceIds) add(yards.originalStations.value(id));
        else add(s);
    }
    relations.discover(nodes,&yards);
    QStringList ids;
    for (const auto& n : nodes) if (!n.isWaypoint && !n.id.startsWith("merged_")) ids.append(n.id);
    std::sort(ids.begin(),ids.end(),[&](const QString& a,const QString& b){
        return QString::localeAwareCompare(nodes[a].name,nodes[b].name)<0;
    });
    if (ids.isEmpty()) {
        QMessageBox::information(parent,tr("车站管理","Stations"),tr("请先导入站点。","Import station IDs first."));
        return false;
    }
    QDialog dlg(parent);
    dlg.setWindowTitle(tr("车站管理","Manage stations"));
    dlg.resize(780,540);
    auto* outer = new QVBoxLayout(&dlg);
    auto* columns = new QHBoxLayout;
    outer->addLayout(columns,1);
    auto* left = new QVBoxLayout;
    columns->addLayout(left,2);
    auto* search = new QLineEdit;
    search->setPlaceholderText(tr("搜索站名或 ID","Search by name or ID"));
    left->addWidget(search);
    auto* stations = new QListWidget;
    left->addWidget(stations);
    for (const auto& id : ids) {
        const auto g = relations.find(id);
        auto* row = new QListWidgetItem(nodes[id].name + "  ·  " + id,stations);
        if (!g.members.isEmpty()) row->setText(row->text() + (g.automatic ? tr("  自动","  Auto") : tr("  已关联","  Linked")));
        row->setData(Qt::UserRole,id);
    }
    auto* locate = new QPushButton(tr("在地图上定位","Locate on map"));
    left->addWidget(locate);
    auto* right = new QVBoxLayout;
    columns->addLayout(right,3);
    auto* title = new QLabel;
    title->setTextFormat(Qt::PlainText);
    title->setStyleSheet("font-size:17px;font-weight:600");
    right->addWidget(title);
    auto* details = new QLabel;
    details->setWordWrap(true);
    details->setTextFormat(Qt::PlainText);
    right->addWidget(details);
    auto* filter = new QLineEdit;
    filter->setPlaceholderText(tr("勾选关联车站，按距离排列。可搜索站名或 ID","Check members by distance, or filter by name / ID"));
    right->addWidget(filter);
    auto* nearby = new QListWidget;
    right->addWidget(nearby,1);
    auto* form = new QFormLayout;
    right->addLayout(form);
    auto* name = new QLineEdit;
    form->addRow(tr("地图组名","Map label"),name);
    auto* display = new QComboBox;
    display->addItem(tr("按缩放自动聚合","Group by zoom"),"auto");
    display->addItem(tr("始终聚合","Always group"),"together");
    display->addItem(tr("始终展开","Always expand"),"apart");
    form->addRow(tr("地图显示","Map display"),display);
    auto* through = new QComboBox;
    form->addRow(tr("共用正线通过节点","Shared through track"),through);
    auto* joint = new QCheckBox(tr("联合排台，分别保留原站台号","Schedule jointly, retain local platform numbers"));
    right->addWidget(joint);
    auto* note = new QLabel;
    note->setWordWrap(true);
    right->addWidget(note);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
    auto* unlink = buttons->addButton(tr("解除关联","Unlink"),QDialogButtonBox::DestructiveRole);
    outer->addWidget(buttons);
    QString current;
    StationRelation before;
    auto members = [&] {
        QStringList selected{current};
        for (int i=0;i<nearby->count();++i) {
            auto* row = nearby->item(i);
            if (row->checkState()==Qt::Checked) selected.append(row->data(Qt::UserRole).toString());
        }
        return selected;
    };
    auto update = [&] {
        const auto selected = members();
        const auto old = through->currentData().toString();
        through->clear();
        through->addItem(tr("自动","Automatic"),QString());
        const auto con = nodes[current].constructionId;
        bool ready = true;
        for (const auto& id : selected) {
            if (!con.isEmpty() && nodes[id].constructionId == con) through->addItem(nodes[id].name,id);
            if (!yards.stations.contains(id) && !yards.originalStations.contains(id)) ready = false;
        }
        through->setEnabled(through->count()>2);
        through->setCurrentIndex(through->isEnabled() ? std::max(0,through->findData(old)) : 0);
        buttons->button(QDialogButtonBox::Save)->setEnabled(selected.size()>1);
        QString tip = through->isEnabled()
            ? tr("只影响新导入、无法确定归属的同建筑通过记录。","Only new ambiguous passes in this building use this fallback.")
            : tr("独立建筑按各自轨道测线。旧档缺少建筑 ID 时保留原始归属。","Separate buildings keep their routes. Legacy recordings without building IDs retain their original assignments.");
        if (!ready) tip += tr(" 尚未同步全部站场，联合排台设置会保留至同步时。"," Scheduling preferences apply after yard sync.");
        note->setText(tip);
    };
    auto select = [&](int index) {
        if (index<0) return;
        current = ids[index];
        before = relations.find(current);
        const auto n = nodes.value(current);
        title->setText(n.name + "  ·  " + current);
        QStringList links;
        for (const auto& seg : model.segments) {
            if (seg.fromNodeId == current) links.append(nodes.value(seg.toNodeId).name);
            if (seg.toNodeId == current) links.append(nodes.value(seg.fromNodeId).name);
        }
        const auto kind = n.railKind=="cargo" ? tr("货运","Cargo") :
                          n.railKind=="passenger" ? tr("客运","Passenger") : tr("类型未确认","Type unknown");
        details->setText(kind + tr("  ·  建筑 ","  ·  Building ") + (n.constructionId.isEmpty()?QStringLiteral("—"):n.constructionId)
            + tr("\n已测相邻站  ","\nMeasured links  ") + (links.isEmpty()?tr("暂无","None"):links.join(" / ")));
        name->setText(before.name.isEmpty()?n.name:before.name);
        display->setCurrentIndex(before.members.isEmpty()?1:std::max(0,display->findData(before.display)));
        joint->setChecked(before.joint);
        unlink->setEnabled(!before.members.isEmpty());
        locate->setEnabled(map && model.nodes.contains(current));
        filter->clear();
        QSignalBlocker block(nearby);
        nearby->clear();
        auto distance = [&](const QString& id){return std::hypot(n.x-nodes[id].x,n.y-nodes[id].y);};
        auto ordered = ids;
        std::stable_sort(ordered.begin(),ordered.end(),[&](const QString& a,const QString& b){
            if (before.members.contains(a)!=before.members.contains(b)) return before.members.contains(a);
            return distance(a)<distance(b);
        });
        for (const auto& id : ordered) {
            if (id==current) continue;
            const auto g = relations.find(id);
            auto* item = new QListWidgetItem(nodes[id].name + "  ·  " + id + "    " + QString::number(qRound(distance(id))) + " m", nearby);
            item->setData(Qt::UserRole,id);
            item->setCheckState(before.members.contains(id)?Qt::Checked:Qt::Unchecked);
            if (!g.members.isEmpty() && g.key()!=before.key()) {
                item->setFlags(Qt::NoItemFlags);
                item->setText(item->text()+tr("  已关联","  Linked"));
            }
        }
        update();
        if (through->isEnabled()) through->setCurrentIndex(std::max(0,through->findData(before.through)));
    };
    auto searchList = [&](QLineEdit* field,QListWidget* list) {
        QObject::connect(field,&QLineEdit::textChanged,&dlg,[list](const QString& query) {
            int first = -1;
            for (int i=0;i<list->count();++i) {
                auto* row = list->item(i);
                row->setHidden(!row->text().contains(query.trimmed(),Qt::CaseInsensitive));
                if (!row->isHidden() && first<0) first=i;
            }
            if (list->currentItem() && list->currentItem()->isHidden() && first>=0) list->setCurrentRow(first);
        });
    };
    searchList(search,stations);
    searchList(filter,nearby);
    QObject::connect(stations,&QListWidget::currentRowChanged,&dlg,select);
    QObject::connect(nearby,&QListWidget::itemChanged,&dlg,update);
    QObject::connect(locate,&QPushButton::clicked,&dlg,[&]{ map->locateStation(current); dlg.reject(); });
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dlg,&QDialog::reject);
    auto apply = [&](bool remove) {
        auto next = relations;
        auto copy = yards;
        StationRelation g;
        if (!remove) {
            g.members = members();
            g.name = name->text().trimmed();
            if (g.name.isEmpty()) g.name = nodes[current].name;
            g.display = display->currentData().toString();
            g.joint = joint->isChecked();
            g.through = through->currentData().toString();
        }
        const auto mergedId = "merged_"+before.key();
        bool changed = false;
        if (copy.stations.contains(mergedId) && (!g.joint || before.key()!=g.key())) {
            if (QMessageBox::question(&dlg,dlg.windowTitle(),tr("将拆分联合站场并恢复原站场。继续吗？","Split this yard and restore its original stations?"))!=QMessageBox::Yes) return;
            if (!splitMergedStationLayout(copy,mergedId)) {
                QMessageBox::warning(&dlg,dlg.windowTitle(),tr("缺少原站场备份，无法拆分。","Original yards missing. Cannot split."));
                return;
            }
            changed = true;
        }
        if (!before.members.isEmpty()) {
            next.groups.remove(before.key());
            if (before.key()!=g.key()) next.separate.insert(before.key());
        }
        if (!remove) {
            next.put(g);
            if (g.joint && joinYards(copy,g)) changed=true;
        }
        QString error;
        if (!next.save(project,changed?&copy:nullptr,&error)) {
            QMessageBox::warning(&dlg,dlg.windowTitle(),error);
            return;
        }
        dlg.accept();
    };
    QObject::connect(unlink,&QPushButton::clicked,&dlg,[&]{apply(true);});
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dlg,[&]{apply(false);});
    stations->setCurrentRow(std::max<qsizetype>(0,ids.indexOf(initial)));
    return dlg.exec()==QDialog::Accepted;
}
}
