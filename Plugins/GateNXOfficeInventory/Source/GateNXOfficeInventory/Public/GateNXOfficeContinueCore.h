#pragma once
#include "GateNXOfficeWorkbenchCore.h"
#include "OfficeContinueCP215/record.hpp"
#include "OfficeContinueCP215/office_bench_clock.hpp"
#include "OfficeContinueCP215/office_bench_power_pinned.hpp"
#include <algorithm>
#include <limits>
#include <span>

namespace gatenx::office_continue {
namespace wire=gatenx::office_wire;
namespace bs=office::bench::save;
namespace rc=office::bench::craft::receipt_wire;
namespace ps=office::progress_save;
namespace pw=office::bench::power;
namespace cw=office::worldclock::wire;
namespace pp=office::progress_save::pipe_wire;
namespace cells=office::cells209;
using Record=wire::SlotRecord;
using Bytes=std::array<uint8_t,rc::ExactSize>;
static_assert(Bytes{}.size()==456);
enum class Status : uint8_t { Ready, Missing, Corrupt, Unsupported, Refused, IOFailure };
struct Snapshot {
    Record base{};
    bs::State bench{};
    office::worldclock::Snapshot clock{};
    ps::SecondPipe second{};
    office::bench::craft::Receipt gear{};
};
inline uint32_t word(std::span<const uint8_t> b,size_t at) noexcept {
    return uint32_t(b[at])|(uint32_t(b[at+1])<<8)|(uint32_t(b[at+2])<<16)|(uint32_t(b[at+3])<<24);
}
inline bool recipeSchema(uint32_t v) noexcept {return v>=Record::BackpackSchema&&v<=Record::OfficeEquippedSchema;}
inline Status decode(std::span<const uint8_t> b,Snapshot& out) noexcept {
    if(b.size()>=12&&word(b,0)==0x38534241u&&
       (!recipeSchema(word(b,4))||word(b,8)!=wire::prog::ContentVersion)) return Status::Unsupported;
    if(b.size()!=Bytes{}.size())return Status::Corrupt;
    Snapshot n{}; std::memcpy(&n.base,b.data(),sizeof(Record));
    if(n.base.magic!=0x38534241u||!recipeSchema(n.base.schemaVersion))return Status::Corrupt;
    bs::Bytes bench{}; cw::Bytes clock{}; pp::Bytes sec{}; rc::Bytes gear{};
    std::copy_n(b.begin()+sizeof(Record),bench.size(),bench.begin());
    std::copy_n(b.begin()+cw::PrefixSize,clock.size(),clock.begin());
    std::copy_n(b.begin()+cw::ExactSize,sec.size(),sec.begin());
    std::copy_n(b.begin()+pp::ExactSize,gear.size(),gear.begin());
    const auto prefix=cw::prefix(n.base,bench);
    bool known=!pp::zeroClock(clock);
    if(!rc::noSecond(sec)&&!pp::decode(prefix,clock,sec,n.second,known))return Status::Corrupt;
    const auto extra=n.second.takenMetal();
    if(!n.base.valid(extra)||!bs::decode(bench,n.base.checksum,n.bench)||
       (n.bench.placed()&&!n.base.pipeState().bench)||(known&&!cw::decode(prefix,clock,n.clock))||
       !rc::decode(prefix,clock,sec,gear,n.gear,n.base.equippedSchema())||!n.base.paidRecipe(n.gear,extra))
        return Status::Corrupt;
    out=n;return Status::Ready;
}
inline bool encode(Snapshot n,uint32_t generation,Bytes& out) noexcept {
    if(!generation||!recipeSchema(n.base.schemaVersion)||!n.second.valid()||!n.gear.valid()||!n.bench.valid()||
       (n.bench.placed()&&!n.base.pipeState().bench)||n.gear.equipped!=n.base.equippedSchema()||
       (!n.clock.known()&&n.clock.seconds!=-1.))return false;
    n.base.generation=generation;n.base.checksum=n.base.hash();
    const auto extra=n.second.takenMetal();
    if(!n.base.valid(extra)||!n.base.paidRecipe(n.gear,extra))return false;
    const auto bench=bs::encode(n.bench,n.base.checksum);const auto prefix=cw::prefix(n.base,bench);
    cw::Bytes clock{};pp::Bytes sec{};rc::Bytes gear{};
    if(n.clock.known()&&!cw::encode(prefix,n.clock,clock))return false;
    if(n.second.initialized()&&!pp::encode(prefix,clock,n.second,n.clock.known(),sec))return false;
    if(!rc::encode(prefix,clock,sec,n.gear,gear,n.base.equippedSchema()))return false;
    Bytes b{};
    std::copy(prefix.begin(),prefix.end(),b.begin());std::copy(clock.begin(),clock.end(),b.begin()+cw::PrefixSize);
    std::copy(sec.begin(),sec.end(),b.begin()+cw::ExactSize);std::copy(gear.begin(),gear.end(),b.begin()+pp::ExactSize);
    out=b;return true;
}
inline bool setEquippedSchema(Snapshot& n,bool wear) noexcept {
    if(wear&&!n.base.worldRulesPresent())return false;
    if(n.base.worldRulesPresent())n.base.schemaVersion=wear?Record::OfficeEquippedSchema:Record::WorldRulesSchema;
    n.gear.equipped=wear;return true;
}
// Original receipts are the only persistence authority; cell storage is an in-memory view.
inline bool rebuild(const Snapshot& n,gear::Inventory& out) noexcept {
    const auto state=n.base.progressState();const auto shop=state.workshop();const auto pipe=n.base.pipeState();
    const auto a=state.desktop(0),b=state.desktop(1);const auto total=(pipe.harvested?pipe.metal:0u)+n.second.takenMetal();
    if(!state.valid()||!n.second.valid()||!pipe.valid(state,n.second.takenMetal())||
       !n.gear.paid(bool(shop.picks&ps::State::ClothPick),shop.bandage,pipe.bench,total)||
       (n.bench.placed()&&!pipe.bench)||!n.bench.valid()||(n.gear.equipped&&!n.base.worldRulesPresent()))return false;
    office::bench::craft::Panel cp; if(!cp.restore(n.gear))return false;
    const unsigned spent=pipe.bench?1:0, boards=unsigned(a.claimed)+unsigned(b.claimed);
    const auto net=cp.available({unsigned(bool(shop.picks&ps::State::ClothPick)&&!shop.bandage),total-2*spent});
    const unsigned tape=unsigned(std::popcount(unsigned(shop.picks&15u)));
    gear::Counts counts{int(tape-4*spent),int(net.cloth),int(unsigned(shop.bandage)+cp.extraBandages()),
        int(net.metalPipe),int(unsigned(pipe.harvested)+n.second.takenGauge()),int(boards-spent),int(boards),
        int((a.claimed?a.fans:0u)+(b.claimed?b.fans:0u)),int(pipe.bench&&!n.bench.placed()),int(cp.backpack())};
    return out.sync(counts,n.gear.equipped,static_cast<gear::WorldRule>(n.base.worldRule()));
}
inline bool sameLedger(const gear::Inventory& a,const gear::Inventory& b) noexcept {
    auto x=a.view(),y=b.view();
    if(!x.ready||!y.ready||x.worn!=y.worn||x.size!=y.size||x.used!=y.used)return false;
    for(size_t i=0;i<cells::Rows.size();++i) if(a.count(cells::Item(i))!=b.count(cells::Item(i)))return false;
    return true;
}
inline bool capture(const Snapshot& state,const gear::Inventory& live,Snapshot& out) noexcept {
    if(!live.view().ready)return false;
    auto n=state; n.gear.backpack=live.count(cells::Item::Pack)==1;
    if(!setEquippedSchema(n,live.view().worn))return false;
    gear::Inventory rebuilt;
    if(!rebuild(n,rebuilt)||!sameLedger(live,rebuilt))return false;
    out=n;return true;
}
struct Image { Status status=Status::Missing;Bytes bytes{}; };
struct Choice {Status status=Status::Missing;int index=-1;Snapshot state{};};
inline Choice choose(const Image& a,const Image& b) noexcept {
    Snapshot x{},y{};const auto sx=a.status==Status::Ready?decode(a.bytes,x):a.status;
    const auto sy=b.status==Status::Ready?decode(b.bytes,y):b.status;
    if(sy==Status::Ready&&(sx!=Status::Ready||y.base.generation>x.base.generation))return {Status::Ready,1,y};
    if(sx==Status::Ready)return {Status::Ready,0,x};
    if(sx==Status::Unsupported||sy==Status::Unsupported)return {Status::Unsupported};
    if(sx==Status::IOFailure||sy==Status::IOFailure)return {Status::IOFailure};
    if(sx!=Status::Missing||sy!=Status::Missing)return {Status::Corrupt};
    return {};
}
template<class Store> Status save(Store& disk,const Snapshot& live,const gear::Inventory& inventory) {
    Snapshot next{};if(!capture(live,inventory,next))return Status::Refused;
    const Image slots[]{disk.read(0),disk.read(1)};
    const auto last=choose(slots[0],slots[1]);
    if(last.status!=Status::Ready&&last.status!=Status::Missing)return last.status;
    const unsigned target=last.index==0?1u:0u;
    if(last.index>=0){
        const auto& prev=last.state;
        if(prev.base.generation==std::numeric_limits<uint32_t>::max()||
           (prev.base.careerStatePresent()&&!next.base.careerStatePresent())||
           (prev.base.worldRulesPresent()&&!next.base.worldRulesPresent())||
           (prev.clock.known()&&!next.clock.known())||(prev.second.initialized()&&!next.second.initialized()))
            return Status::Refused;
    }
    const auto& before=slots[target];Snapshot former{};
    const auto st=before.status==Status::Ready?decode(before.bytes,former):before.status;
    if(st!=Status::Missing&&st!=Status::Ready)return st; // never erase a damaged/unsupported sibling
    Bytes bytes{};if(!encode(next,last.index<0?1:last.state.base.generation+1,bytes))return Status::Refused;
    if(!disk.replaceChecked(target,before,bytes))return Status::IOFailure;
    const auto actual=disk.read(target);return actual.status==Status::Ready&&actual.bytes==bytes?Status::Ready:Status::IOFailure;
}
inline const pw::Socket* findSocket(uint32_t id) noexcept {
    for(const auto& s:pw::pinned::Active)if(s.id==id)return &s;
    return nullptr;
}
template<class Sight> pw::Route route(const bs::State& seat,uint32_t id,Sight&& sight) {
    auto s=findSocket(id);if(!s||!seat.placed())return pw::Route::Invalid;
    auto p=seat.anchor.pose;const auto v=pw::pinned::BenchConnector;
    return pw::connectable(*s,s->origin+pw::front(*s)*pw::pinned::OutletFaceOffset,
        p.point(v.x,v.y,v.z),{-std::cos(p.yaw),-std::sin(p.yaw),0},sight);
}
template<class Sight> craft::Link linkState(const Snapshot& n,Sight&& sight) {
    if(!n.bench.socket||route(n.bench,n.bench.socket,sight)!=pw::Route::Ready)return craft::Link::Unpowered;
    pw::Link link;link.restore(n.bench.socket,pw::Route::Ready);
    pw::FreshClock clock;clock.restore(n.clock);
    switch(link.state(clock.phase(),true,n.base.worldRule())){
      case pw::State::LinkedDay:return craft::Link::LinkedDay;
      case pw::State::LinkedNight:return craft::Link::LinkedNight;
      case pw::State::LinkedUnknown:return craft::Link::LinkedUnknown;
      default:return craft::Link::Unpowered;
    }
}
enum class Placement : uint8_t { Packed, Restored, Repacked, Disconnected };
enum class PawnResume : uint8_t { SavedPose, AtriumFallback };
struct Resumed {Snapshot state{};gear::Inventory inventory{};Placement placement=Placement::Packed;PawnResume pawn=PawnResume::SavedPose;};
// Scene supplies actual build-zone/obstacle/trace checks; a false or unavailable proof cannot restore a bench/cord.
template<class Store,class Scene> Status resume(Store& disk,Scene& scene,Resumed& out) {
    const auto row=choose(disk.read(0),disk.read(1));if(row.status!=Status::Ready)return row.status;
    auto n=row.state;auto placed=Placement::Packed;
    if(!n.second.initialized())n.second=ps::migratedSecond(n.base.checksum,n.base.generation);
    PawnResume pawn=PawnResume::SavedPose;
    if(!scene.poseFits(n.base.x,n.base.y,n.base.z,n.base.ventState().crouch())){
#if __has_include("OfficeResumeArrival.private.inl")
#include "OfficeResumeArrival.private.inl"
#else
        return Status::Refused; // A rejected saved pose has no public fallback destination.
#endif

    }
    if(n.bench.placed()){
        const auto& r=n.base;const bool crouched=r.ventState().crouch();
        double x=r.x,y=r.y;office::bench::Slot slot;
        if(office::bench::blocksActor(n.bench.anchor.pose,x,y,r.z+(crouched?.15:.315)+.001,
               r.z+(crouched?.93:1.76)-.009,.285)||
           !slot.restore(r.pipeState().bench,n.bench.anchor,scene)){
            n.bench={};placed=Placement::Repacked;
        }else{
            placed=Placement::Restored;
            if(n.bench.socket&&route(n.bench,n.bench.socket,[&](auto a,auto b,unsigned mesh){return scene.cable(a,b,mesh);})!=pw::Route::Ready){
                n.bench.socket=0;placed=Placement::Disconnected;
            }
        }
    }
    gear::Inventory rebuilt;if(!rebuild(n,rebuilt)) return Status::Corrupt;
    out={n,rebuilt,placed,pawn};return Status::Ready;
}
} // namespace gatenx::office_continue
