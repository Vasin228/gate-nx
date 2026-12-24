#pragma once
#include "GateNXOfficeContinueCore.h"
#include "OfficeContinueCP215/office_door_bundle.hpp"
namespace gatenx::office_continue {
#if __has_include("OfficeWorld.private.inl")
#include "OfficeWorld.private.inl"
#else
inline constexpr bool HasLocalOfficeWorld=false;
inline bool isAnnexCheckpoint(float){return false;}
inline constexpr unsigned PipeSeedKey=1,FirstDeskSeedKey=2,SecondDeskSeedKey=3;
inline constexpr uint32_t ExpectedDoorChecksum=0;
#endif

struct Sources {
    uint32_t vent=0;uint8_t picks=0;bool bandage=false;
    ps::Desktop desktops[2]{};
    bool toolEquipped=false,annex=false;
    ps::PipeState first{};ps::SecondPipe second{};
    bool extraCloth=false,extraBandage=false;
};
inline Sources sources(const Snapshot& n) noexcept {
    const auto p=n.base.progressState();
    return {p.ventState().bits,p.workshop().picks,p.workshop().bandage,
        {p.desktop(0),p.desktop(1)},p.equipped(),p.annex(),n.base.pipeState(),n.second,n.gear.extraPicked,n.gear.extraBandage};
}
inline bool put(Snapshot& n,const Sources& s) noexcept {
    const auto p=ps::State::make({s.vent},{s.picks,s.bandage},s.desktops[0],s.desktops[1],s.toolEquipped,s.annex);
    if(!p.valid()||!s.second.valid()||!s.first.valid(p,s.second.takenMetal()))return false;
    n.base.reserved=p.bits|s.first.bits();n.second=s.second;n.gear.extraPicked=s.extraCloth;n.gear.extraBandage=s.extraBandage;
    return true;
}
inline bool validPose(float x,float y,float z,float yaw,float pitch,int32_t preset) noexcept {
#if __has_include("OfficePoseRange.private.inl")
#include "OfficePoseRange.private.inl"
#else
    // Structural bounds only. Live scene admission also requires the local Office profile.
    return std::isfinite(x)&&std::isfinite(y)&&std::isfinite(z)&&std::isfinite(yaw)&&std::isfinite(pitch)&&preset>=0&&preset<=3&&std::abs(x)<=1024.f&&std::abs(y)<=1024.f&&std::abs(z)<=1024.f&&std::abs(yaw)<=360.f&&std::abs(pitch)<=90.f;
#endif

}
inline bool pose(Snapshot& n,float x,float y,float z,float yaw,float pitch,int32_t preset,bool door,bool crouched,bool grounded,bool clear) noexcept {
    if(!grounded||!clear||!validPose(x,y,z,yaw,pitch,preset))return false;
    auto old=sources(n);old.annex=isAnnexCheckpoint(y);old.vent=(old.vent&~office::vent::SaveState::Crouching)|(crouched?unsigned(office::vent::SaveState::Crouching):0u);
    if(!put(n,old))return false;
    n.base.x=x;n.base.y=y;n.base.z=z;n.base.yaw=yaw;n.base.pitch=pitch;n.base.preset=uint32_t(preset);n.base.door=uint32_t(door);
    return true;
}
inline bool begin(Snapshot& out,uint32_t careerWord,gear::WorldRule rule,uint64_t seed,float x,float y,float z,float yaw,float pitch) noexcept {
    const auto choice=static_cast<office::worldrules::Selection>(rule);
    if(!wire::career::Session::officeWord(careerWord)||!office::worldrules::valid(choice)||!validPose(x,y,z,yaw,pitch,0))return false;
    Snapshot n{};n.base.schemaVersion=rule==gear::WorldRule::LegacyUnknown?Record::CareerOfficeSchema:Record::WorldRulesSchema;
    n.base.headerPad=office::worldrules::wire::pack(careerWord,choice);
    for(auto& bot:n.base.bots)bot={12.f,-10.f,0u}; // CP215 disabled prototype actors, not a live enemy.
    n.clock={7.*3600.}; // FreshClock::startNew()
    const auto w=ps::rollWord(seed,PipeSeedKey);
    Sources s{};s.first.metal=ps::pipeWeight(w);s.second=ps::rolledSecond(w>>32);
    s.desktops[0].fans=1u+unsigned(ps::rollWord(seed,FirstDeskSeedKey)&1u);s.desktops[1].fans=1u+unsigned(ps::rollWord(seed,SecondDeskSeedKey)&1u);
    if(!put(n,s)||!pose(n,x,y,z,yaw,pitch,0,false,false,true,true))return false;
    Bytes b{};if(!encode(n,1,b))return false;out=n;return true;
}
inline bool setCareerWord(Snapshot& n,uint32_t word) noexcept {
    if(!n.base.careerStatePresent()||!wire::career::Session::officeWord(word))return false;
    const auto now=wire::career::Session::read(n.base.careerWord());
    const auto next=wire::career::Session::read(word);
    if(now.profile.job!=next.profile.job||now.profile.traits!=next.profile.traits)return false;
    n.base.headerPad=office::worldrules::wire::pack(word,n.base.worldRule());return true;
}
inline bool advances(const Sources& a,const Sources& b) noexcept {
    using namespace office::vent;
    const unsigned historyMask=SaveState::Tool|SaveState::Grate|SaveState::Scrap;
    if((a.vent&historyMask&~b.vent)||(a.picks&~b.picks)||(a.bandage&&!b.bandage)||
       a.first.metal!=b.first.metal||(a.first.harvested&&!b.first.harvested)||(a.first.bench&&!b.first.bench)||
       (a.second.initialized()&&(a.second.metal!=b.second.metal||unsigned(a.second.phase)>unsigned(b.second.phase)))||
       (a.extraCloth&&!b.extraCloth)||(a.extraBandage&&!b.extraBandage))return false;
    for(unsigned i=0;i<2;++i)
        if(a.desktops[i].fans!=b.desktops[i].fans||a.desktops[i].strikes>b.desktops[i].strikes||
            (a.desktops[i].claimed&&!b.desktops[i].claimed))return false;
    return true;
}
inline bool refreshSources(const Snapshot& state,const gear::Inventory& live,const Sources& src,bs::State placement,
                           office::worldclock::Snapshot clock,Snapshot& out,gear::Inventory& projected) noexcept {
    // Persist current craft/equip history before observing a new pickup/bench change; do not overwrite a recent craft.
    Snapshot n{};if(!capture(state,live,n)||!advances(sources(n),src)||!put(n,src))return false;
    n.bench=placement;n.clock=clock;Bytes bytes{};gear::Inventory next;
    if(!encode(n,1,bytes)||!rebuild(n,next))return false;
    out=n;projected=next;return true;
}

// Only commit a completed, in-world Office interaction; there is no "complete quest" or retired approach-zone shortcut.
inline wire::prog::EventResult story(Snapshot& n,uint32_t evt,uint32_t source) noexcept {
    using namespace wire::prog;
#if __has_include("OfficeStoryBindings.private.inl")
#include "OfficeStoryBindings.private.inl"
#else
    (void)source;const bool match=false;
#endif

    if(!match)return EventResult::Invalid;
    State next;if(!next.applySave(n.base.progression,n.base.trackedQuest,n.base.mapId))return EventResult::Invalid;
    const auto r=next.triggerEvent(evt);
    if(r==EventResult::Fired){n.base.progression=next.data;n.base.trackedQuest=next.trackedQuest;}
    return r;
}
inline bool eligibleZone(office::bench::Pose p,const gate_nx::office_doors::Bundle& doors,double westEdge) noexcept {
#if __has_include("OfficeBenchZone.private.inl")
#include "OfficeBenchZone.private.inl"
#else
    (void)p;(void)doors;(void)westEdge;return false;
#endif

}
} // namespace gatenx::office_continue
