#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace office::cells209 {
// Only existing Office material paths (not the tutorial's prototype rations,
// screws/tools or an invented view of the original game's complete bag).
enum class Item : unsigned char {Tape,Cloth,Bandage,Pipe,Gauge,PowerSupply,Board,Fan,Bench,Pack,Count};
constexpr std::size_t index(Item i){return static_cast<std::size_t>(i);}
constexpr unsigned Base=12,Equipped=15; // Source Sandbox default 12; clamp(15,12,42).
struct Row {const char* label;unsigned cap;};
inline constexpr std::array<Row,index(Item::Count)> Rows{{
    {"TAPE",64},{"CLOTH",64},{"BAND",16},{"PIPE",16},{"GAUGE",64},{"PSU",16},
    {"BOARD",64},{"FAN",64},{"BENCH",1},{"PACK",1}}};
struct Holdings {
    std::array<unsigned,index(Item::Count)> units{};
    bool worn=false;
    unsigned count(Item item)const{return units[index(item)];}
    friend bool operator==(const Holdings&,const Holdings&)=default;
};
struct Cell {Item item=Item::Count;unsigned quantity=0;};
struct Grid {
    std::array<Cell,Equipped> cells{};
    unsigned size=0,used=0;
    bool ready=false,worn=false;
};
// This projection is authoritative for capacity but never debits a second copy.
// Actual quantities, spends and source visibility remain in the game ledgers.
// No manual reorder yet: rebuild the same bounded occupied cells from them.
inline Grid project(const Holdings& owned){
    Grid g;
    if(owned.count(Item::Pack)>1||owned.count(Item::Bench)>1||(owned.worn&&owned.count(Item::Pack)!=1))return g;
    g.size=owned.worn?Equipped:Base;
    for(std::size_t i=0;i<Rows.size();++i){
        unsigned amount=owned.units[i];
        if(i==index(Item::Pack)&&owned.worn)--amount;
        while(amount){
            if(g.used>=g.size)return {};
            const unsigned n=amount<Rows[i].cap?amount:Rows[i].cap;
            g.cells[g.used++]={static_cast<Item>(i),n};
            amount-=n;
        }
    }
    g.ready=true;g.worn=owned.worn;return g;
}
struct Delta {Item item;int amount;};
template<std::size_t N> inline bool fits(const Holdings& before,const std::array<Delta,N>& changes){
    if(!project(before).ready)return false;
    Holdings future=before;
    for(const auto& d:changes){
        const auto i=index(d.item);
        if(i>=Rows.size())return false;
        const auto next=std::int64_t(future.units[i])+d.amount;
        if(next<0||next>Rows[i].cap*Equipped)return false;
        future.units[i]=unsigned(next);
    }
    return project(future).ready;
}
inline bool fitsOne(const Holdings& before,Item what,int amount=1){return fits(before,std::array{Delta{what,amount}});}
enum class Gear {Unavailable,None,OccupiedTail,Equipped,Removed};
inline Gear toggle(Holdings& live,bool knownNewWorldRules){
    if(!knownNewWorldRules||!project(live).ready)return Gear::Unavailable;
    if(!live.count(Item::Pack))return Gear::None;
    Holdings next=live;next.worn=!live.worn;
    if(!project(next).ready)return Gear::OccupiedTail;
    live=next;return live.worn?Gear::Equipped:Gear::Removed;
}
} // namespace office::cells209
