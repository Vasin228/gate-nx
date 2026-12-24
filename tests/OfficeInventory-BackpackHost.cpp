#include "GateNXOfficeInventoryCore.h"
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <string>
namespace g=gatenx::gear; namespace c=office::cells209;
static unsigned checks=0, cases=0, diffStates=0, fitQueries=0;
#define CHECK(q) do { ++checks; if(!(q)) throw std::runtime_error(std::string("failed line ") + std::to_string(__LINE__) + ": " #q); } while(false)
static void done(const char* label){ ++cases; std::cout<<"PASS "<<label<<"\n"; }
static void compare(const g::Inventory& a,const c::Holdings& ref) {
    auto x=a.view(); auto y=c::project(ref);
    CHECK(x.ready==y.ready && x.size==y.size && x.used==y.used && x.worn==y.worn);
    for(unsigned i=0;i<y.used;i++) CHECK(x.cells[i].item==y.cells[i].item && x.cells[i].quantity==y.cells[i].quantity);
    for(size_t i=0;i<c::Rows.size();i++) CHECK(a.count(static_cast<c::Item>(i))==ref.units[i]);
}
int main() try {
    using R=g::WorldRule; using T=c::Item; using G=c::Gear;
    g::Inventory a; g::Counts b{}; auto set=[&](T item,int v){b[c::index(item)]=v;};
    CHECK(!a.view().ready && a.view().size==0); CHECK(!a.canFit(T::Tape,1));
    CHECK(a.toggle(true,false,false)==G::Unavailable);
    CHECK(a.sync(b,false,R::NightOff)); CHECK(a.toggle(true,false,false)==G::None);
    CHECK(a.view().size==12 && a.view().used==0);
    done("new adapter has no ledger; valid empty known Office cannot equip a nonexistent bag");
    set(T::Tape,65); set(T::Bandage,2); set(T::Gauge,4); set(T::Pack,1);
    CHECK(a.sync(b,false,R::NightOff)); CHECK(a.view().size==12 && a.view().used==5);
    CHECK(a.view().cells[0].quantity==64 && a.view().cells[1].quantity==1);
    CHECK(a.toggle(true,false,false)==G::Equipped);
    CHECK(a.view().size==15 && a.view().used==4 && a.view().worn);
    for(size_t i=0;i<b.size();i++) CHECK(a.count(static_cast<T>(i))==static_cast<unsigned>(b[i]));
    CHECK(a.toggle(true,false,false)==G::Removed); CHECK(a.view().size==12 && a.view().used==5 && !a.view().worn);
    for(size_t i=0;i<b.size();i++) CHECK(a.count(static_cast<T>(i))==static_cast<unsigned>(b[i]));
    done("12 -> 15 -> 12, equipped pack leaves the grid, all owned quantities preserved");
    CHECK(a.toggle(false,false,false)==G::Unavailable);
    CHECK(a.toggle(true,true,false)==G::Unavailable);
    CHECK(a.toggle(true,false,true)==G::Unavailable); CHECK(!a.view().worn);
    done("inventory closed, paused, or recipe panel open cannot equip");
    CHECK(a.sync(b,false,R::LegacyUnknown)); CHECK(a.view().ready&&a.view().size==12);
    CHECK(a.toggle(true,false,false)==G::Unavailable && !a.view().worn);
    CHECK(!a.sync(b,true,R::LegacyUnknown)); CHECK(!a.sync(b,false,static_cast<R>(99)));
    CHECK(a.count(T::Pack)==1 && !a.view().worn);
    CHECK(a.sync(b,false,R::NightOn)); CHECK(a.toggle(true,false,false)==G::Equipped);
    done("old unknown-rule snapshot is readable but gear toggle is locked; NightOn and NightOff both work");
    b={}; set(T::Tape,64*11); set(T::Pack,1); CHECK(a.sync(b,false,R::NightOff));
    CHECK(a.view().size==12 && a.view().used==12);
    CHECK(!a.canFit(T::Tape,1)); CHECK(!a.canFit(T::Gauge,1)); CHECK(a.canFit(T::Tape,-1));
    set(T::Tape,64*11+1); CHECK(!a.sync(b,false,R::NightOff)); CHECK(a.count(T::Tape)==64*11);
    CHECK(a.toggle(true,false,false)==G::Equipped); CHECK(a.canFit(T::Tape,1));
    done("full 12-slot grid denies overflow atomically; fitting change after equip");
    set(T::Tape,64*12); CHECK(a.sync(b,true,R::NightOff)); CHECK(a.view().used==12);
    CHECK(a.toggle(true,false,false)==G::OccupiedTail);
    CHECK(a.view().worn && a.count(T::Pack)==1 && a.count(T::Tape)==64*12);
    set(T::Tape,64*15); CHECK(a.sync(b,true,R::NightOff));
    CHECK(!a.canFit(T::Gauge,1) && !a.canFit(T::Tape,1));
    CHECK(a.toggle(true,false,false)==G::OccupiedTail && a.view().used==15);
    set(T::Tape,64*11); CHECK(a.sync(b,true,R::NightOff)); CHECK(a.toggle(true,false,false)==G::Removed);
    done("removal needs a free cell for the pack itself; no truncation at 12 or 15 occupied stacks");
    b={}; set(T::Pack,2); CHECK(!a.sync(b,false,R::NightOff));
    b={}; set(T::Bench,2); CHECK(!a.sync(b,false,R::NightOff));
    b={}; CHECK(!a.sync(b,true,R::NightOn)); set(T::Pipe,-1); CHECK(!a.sync(b,false,R::NightOff));
    set(T::Pipe,std::numeric_limits<int>::max()); CHECK(!a.sync(b,false,R::NightOff));
    CHECK(a.count(T::Tape)==64*11 && !a.view().worn);
    CHECK(!a.canFit(T::Tape,std::numeric_limits<int>::min()) && !a.canFit(T::Tape,std::numeric_limits<int>::max()));
    CHECK(!a.canFit(static_cast<T>(255),1)); CHECK(a.count(static_cast<T>(255))==0);
    a.clear(); CHECK(!a.view().ready && a.count(T::Tape)==0);
    done("malformed snapshots and deltas do not clobber holdings; explicit unload clears state");
    std::mt19937 rand(215209);
    for(unsigned k=0;k<2500;++k){
        c::Holdings ref; g::Counts counts{};
        for(size_t i=0;i<counts.size();++i) {
            unsigned n=i<8?(rand()%(2*c::Rows[i].cap+1)):(rand()%2);
            counts[i]=static_cast<int>(n); ref.units[i]=n;
        }
        ref.worn=ref.count(T::Pack)!=0 && (rand()%2==1);
        R rule=(k%3==0)?R::LegacyUnknown:(k%3==1?R::NightOff:R::NightOn);
        a.clear();
        bool expected = (!ref.worn || rule!=R::LegacyUnknown) && c::project(ref).ready;
        CHECK(a.sync(counts,ref.worn,rule)==expected);
        if(!expected) continue;
        ++diffStates; compare(a,ref);
        for(size_t i=0;i<counts.size();++i) for(int d:{-1,0,1,16,64}) {
            ++fitQueries; CHECK(a.canFit(static_cast<T>(i),d)==c::fitsOne(ref,static_cast<T>(i),d));
        }
        auto before=ref.units;
        CHECK(a.toggle(true,false,false)==c::toggle(ref,rule!=R::LegacyUnknown)); compare(a,ref);
        CHECK(ref.units==before);
    }
    CHECK(diffStates>500 && fitQueries>25000);
    done("2,500 deterministic quantity ledgers checked against CP215 projection/fit/toggle");
    std::cout<<"PASS groups="<<cases<<" assertions="<<checks<<" valid_reference_states="<<diffStates<<" fit_queries="<<fitQueries<<"\n";
    return 0;
} catch(const std::exception& e){ std::cerr<<e.what()<<"\n"; return 1;}
