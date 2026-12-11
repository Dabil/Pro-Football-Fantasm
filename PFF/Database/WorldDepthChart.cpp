#include "Database/WorldDepthChart.h"
#include "Database/RosterPresentation.h"
#include "GCE/Database/TeamDataSql.h"
#include <memory>
#include <tuple>

namespace PffDepthChart
{
namespace
{
namespace Sql = TeamDataSql;
using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;

Database open(const LoadedWorldContext& world,std::int64_t team,int flags)
{
    if(!world.hasActiveCompetitionSeason()||team<=0)
        throw std::runtime_error("Select a team in a loaded league.");
    sqlite3* raw=nullptr;
    const auto result=sqlite3_open_v2(world.databasePath.u8string().c_str(),&raw,flags,nullptr);
    Database db(raw,sqlite3_close);
    if(!db)throw std::runtime_error("Unable to open the league.");
    if(result!=SQLITE_OK||sqlite3_busy_timeout(db.get(),2000)!=SQLITE_OK)throw Sql::Error(db.get());
    if(Sql::scalar(db.get(),"SELECT count(*) FROM TeamSeasons, Worlds WHERE TeamSeasonID=? "
        "AND CompetitionSeasonID=? AND WorldID=1 AND WorldKey=?",
        {team,world.activeCompetitionSeasonId,world.worldKey})!=1)
        throw std::runtime_error("This team is unavailable in the active league and season.");
    return db;
}

Orders readOrders(sqlite3* db,std::int64_t team)
{
    Orders orders;
    if(!Sql::scalar(db,"SELECT count(*) FROM sqlite_master WHERE type='table' AND name='PffDepthChartSlots'"))
        return orders;
    Sql::Query rows(db,"SELECT Category, WorldPlayerSeasonID, DepthSlot FROM PffDepthChartSlots "
        "WHERE TeamSeasonID=? ORDER BY Category, DepthSlot",{team});
    while(rows.row())
    {
        const auto category=rows.text();
        auto& order=orders[category];
        if(!isCategory(category)||rows.integer(2)!=static_cast<std::int64_t>(order.size())+1)
            throw std::runtime_error("The saved depth chart has an invalid slot.");
        order.push_back(rows.integer(1));
    }
    return orders;
}
}
bool isPool(const std::string& category)
{
    return category=="OL"||category=="SP"||category=="DL"||category=="DB";
}

bool isCategory(const std::string& category)
{
    return isPool(category)||category=="QB"||category=="RB"||category=="WR"||category=="TE"||
        category=="C"||category=="G"||category=="T"||
        category=="DE"||category=="DT"||category=="LB"||category=="CB"||category=="S";
}

std::string individualCategory(const WorldRosterPlayer& player)
{
    const auto line=PffRoster::linePosition(player.position);
    if(!line.empty())return line;
    const auto specific=PffRoster::defensivePosition(player.position);
    return specific.empty()?PffRoster::group(player.position):specific;
}

std::vector<const WorldRosterPlayer*> orderPlayers(const std::vector<WorldRosterPlayer>& players,
    const std::string& category,const Orders& orders)
{
    std::vector<const WorldRosterPlayer*> result;
    for(const auto& player:players)
        if(PffRoster::matches(player,category))result.push_back(&player);

    const auto custom=orders.find(category);
    const auto key=[&](const WorldRosterPlayer& p) {
        int order=p.depth;
        auto position=p.position;
        if(category=="SP")order=p.skillPositionDepth.value_or(static_cast<int>(players.size())+1);
        if(custom!=orders.end())
        {
            const auto& ids=custom->second;
            const auto found=std::find(ids.begin(),ids.end(),p.playerSeasonId);
            if(found!=ids.end())return std::make_tuple(0,0,std::string{},
                static_cast<int>(found-ids.begin()),p.lastName,p.firstName,p.playerSeasonId);
        }
        if(!isCategory(category))
        {
            const auto individual=individualCategory(p);
            const auto depth=orders.find(individual);
            if(!isPool(individual)&&depth!=orders.end())
            {
                const auto& ids=depth->second;
                position=individual;
                const auto found=std::find(ids.begin(),ids.end(),p.playerSeasonId);
                order=found==ids.end()?static_cast<int>(ids.size())+p.depth:static_cast<int>(found-ids.begin());
            }
        }
        return std::make_tuple(1,PffRoster::groupOrder(PffRoster::group(p.position)),
            category=="SP"?std::string{}:position,order,p.lastName,p.firstName,p.playerSeasonId);
    };
    std::sort(result.begin(),result.end(),[&](auto a,auto b){return key(*a)<key(*b);});
    return result;
}

unsigned rank(const std::vector<const WorldRosterPlayer*>& ordered,const std::string& category,
    const Orders& orders,std::size_t index)
{
    if(isPool(category)||orders.count(category))return static_cast<unsigned>(index+1);
    if(std::all_of(ordered.begin(),ordered.end(),[&](const auto* player){return player->position==category;}))
        return static_cast<unsigned>(ordered.at(index)->depth);
    return static_cast<unsigned>(index+1);
}

const WorldRosterPlayer* resolve(const std::vector<WorldRosterPlayer>& players,const Orders& orders,
    const std::string& category,unsigned slot)
{
    if(!slot)return nullptr;
    if(!isCategory(category))
    {
        const auto found=std::find_if(players.begin(),players.end(),[&](const auto& player){
            return player.position==category&&static_cast<unsigned>(player.depth)==slot;
        });
        return found==players.end()?nullptr:&*found;
    }
    const auto ordered=orderPlayers(players,category,orders);
    for(std::size_t i=0;i<ordered.size();++i)
        if(rank(ordered,category,orders,i)==slot)return ordered[i];
    return nullptr;
}

Orders load(const LoadedWorldContext& world,std::int64_t team)
{
    const auto db=open(world,team,SQLITE_OPEN_READONLY);
    return readOrders(db.get(),team);
}

void save(const LoadedWorldContext& world,std::int64_t team,const Orders& baseline,const Orders& changes)
{
    if(baseline==changes)return;
    const auto db=open(world,team,SQLITE_OPEN_READWRITE);
    Sql::exec(db.get(),"PRAGMA foreign_keys=ON");
    Sql::Transaction transaction(db.get());
    if(readOrders(db.get(),team)!=baseline||
        !Sql::scalar(db.get(),"SELECT count(*) FROM Worlds WHERE WorldID=1 AND CurrentTimeUtc=?",{world.currentTimeUtc}))
        throw std::runtime_error("The league or depth chart changed. Reopen the editor before saving.");
    const auto roster=loadWorldRoster(world.databasePath,world.activeCompetitionSeasonId,team);
    if(!roster.success)throw std::runtime_error(roster.errorMessage);

    Sql::exec(db.get(),R"SQL(
CREATE TABLE IF NOT EXISTS PffDepthChartSlots (
    TeamSeasonID INTEGER NOT NULL REFERENCES TeamSeasons(TeamSeasonID),
    Category TEXT NOT NULL,
    DepthSlot INTEGER NOT NULL CHECK(DepthSlot > 0),
    WorldPlayerSeasonID INTEGER NOT NULL REFERENCES WorldPlayerSeasons(WorldPlayerSeasonID),
    PRIMARY KEY(TeamSeasonID,Category,DepthSlot),
    UNIQUE(TeamSeasonID,Category,WorldPlayerSeasonID)
)
)SQL");
    for(const auto& [category,order]:changes)
    {
        const auto original=baseline.find(category);
        if(original!=baseline.end()&&original->second==order)continue;
        std::vector<std::int64_t> eligible;
        for(const auto& player:roster.players)
            if(PffRoster::matches(player,category))eligible.push_back(player.playerSeasonId);
        if(!isCategory(category)||order.empty()||
            !std::is_permutation(eligible.begin(),eligible.end(),order.begin(),order.end()))
            throw std::runtime_error("Roster membership changed. Reopen the editor before saving.");
        Sql::run(db.get(),"DELETE FROM PffDepthChartSlots WHERE TeamSeasonID=? AND Category=?",{team,category});
        std::int64_t slot=0;
        for(const auto player:order)
            Sql::run(db.get(),"INSERT INTO PffDepthChartSlots(TeamSeasonID,Category,DepthSlot,WorldPlayerSeasonID) "
                "VALUES(?,?,?,?)",{team,category,++slot,player});
    }
    transaction.commit();
}
}
