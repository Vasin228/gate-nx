#pragma once
#include "GateNXIntroProfile.h"
#include <algorithm>
#include <array>
#include <limits>
#include <utility>
#include <cmath>
#include <cctype>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
namespace gatevintro {
struct Lines {const char* ptr;bool bad=false;};
inline char* fgets(char* out,int size,Lines* in){if(!in||!in->ptr||!*in->ptr||in->bad)return nullptr;int i=0;while(*in->ptr&&i<size-1){const char v=*in->ptr++;out[i++]=v;if(v=='\n')break;}out[i]=0;if(i==size-1&&out[i-1]!='\n'&&*in->ptr)in->bad=true;return in->bad?nullptr:out;}
inline int ferror(const Lines* in){return in&&in->bad;}
namespace abfg6 {struct Instance{unsigned componentId=0,flags=1;float m[12]{};};using InstanceDesc=Instance;struct Sector{std::vector<Instance> instances;};}
namespace walk {
constexpr double Height=1.76, Rad=.017453292519943295;
struct Point{float x=0,y=0,z=0;};
struct SceneQueries {
    void* context=nullptr;
    double (*ray)(void*,Point,Point,unsigned,unsigned)=nullptr; // source metres, original component IDs (0=no exclusion), [0,1] segment.
    double (*floor)(void*,double,double,double,double)=nullptr; // walkable source height within [lower,upper] or NaN.
};
struct World{
    std::vector<unsigned> disabled;SceneQueries queries{};
    void enableComponent(unsigned id,bool enabled){if(!enabled&&id>=40000)disabled.push_back(id-40000);}
    double rayHit(Point a,Point b,unsigned ignore=0,unsigned* contact=nullptr,unsigned ignoreAttachment=0)const{
        if(contact)*contact=0;
        if(!queries.ray)return 0; // No scene query may never be mistaken for an unobstructed ray.
        double t=queries.ray(queries.context,a,b,ignore>=40000?ignore-40000:0,ignoreAttachment>=40000?ignoreAttachment-40000:0);
        return (std::isfinite(t)&&t>=0&&t<=1)?t:0;
    }
    void query(double,double,double) const{} // Engine/fixed host scene needs no speculative cache mutation.
    double surface(double x,double y,double lo,double hi)const{
        const double n=std::numeric_limits<double>::quiet_NaN(),h=queries.floor?queries.floor(queries.context,x,y,lo,hi):n;
        return std::isfinite(h)&&h>=lo&&h<=hi?h:n;
    }
};
struct Player{World& world;double x=0,y=0,z=0,yaw=0;bool grounded=false,crouched=false;double pitch=0;double eyeLevel()const{return crouched?.78:1.62;}};
}
#include "CP215SurfaceLower.inl"
// Host module projects state/effects only; old custom geometry, raycaster, world and renderer are not included.
struct Pose {double x=0,y=0,z=0,yaw=0;bool grounded=false,crouched=false;};
struct Input{bool use=false,cancel=false,inventory=false,strike=false,dialogAtLastPage=false;};
struct Runner {
    intro::Layout map{};intro::StoryLayout surface{};intro::LowerLayout lower{};
    intro::Story story;intro::Lower basement;walk::World output{};abfg6::Sector effectsOnly{};
    std::uint64_t last=0;bool loaded=false;double descent=0;
    Runner():story(map,surface),basement(lower){}
    Runner(const Runner&)=delete;Runner& operator=(const Runner&)=delete;
    bool configure(const char* spawn,const char* s,const char* low,const unsigned* live,std::size_t n){
        if(!::gatenx::intro_profile::Available||!spawn||!s||!low||!live||loaded||n>16000)return false;
        Lines a{spawn},b{s},c{low};intro::Layout m{};intro::StoryLayout ss{};intro::LowerLayout ll{};
        if(!m.read(&a)||!ss.read(&b)||!ll.read(&c)||m.shack.id!=::gatenx::intro_profile::Shack||m.guard.id!=::gatenx::intro_profile::ApproachGuard||ss.pal.p.id!=::gatenx::intro_profile::PalItem||
           ss.hat.p.id!=::gatenx::intro_profile::HatItem||ss.guardTwo.id!=::gatenx::intro_profile::GuardStage||ss.elevator.id!=::gatenx::intro_profile::StoryMarker||ss.landingId!=::gatenx::intro_profile::Booth||
           ll.instructor.id!=::gatenx::intro_profile::StoryGuard||ll.instructorZone.p.id!=::gatenx::intro_profile::EntryObject||!ll.crateCount)return false;
        abfg6::Sector available;for(std::size_t i=0;i<n;++i)available.instances.push_back({live[i],1,{}});
        if(!ss.matches(available,m)||!ll.matches(available))return false;
        bool correct=false;for(std::size_t i=0;i<ll.crateCount;++i)if(ll.crates[i].p.id==::gatenx::intro_profile::TargetCrate)correct=true;
        if(!correct)return false;
        map=m;surface=ss;lower=ll;loaded=true;basement.stage=intro::LowerStage::MeetInstructor;return true;
    }
    bool done()const{return loaded&&story.stage==intro::StoryStage::LowerTraining&&basement.stage==intro::LowerStage::Finish&&basement.correctCrateDestroyed();}
    bool landingReady()const{return loaded&&story.stage==intro::StoryStage::Descent&&descent>=.85;}
    int stage()const{if(!loaded)return -1;return story.stage==intro::StoryStage::LowerTraining?100+static_cast<int>(basement.stage):static_cast<int>(story.stage);}
    bool resolveLandingHeight(double& h)const{
        if(!landingReady()||!output.queries.floor)return false;
        // Exact search bands from CP215 walk::Player::place/resetAt: try the marker, then one metre lower, up to 4 bands.
        for(int i=0;i<4;++i){
            const auto& l=surface.landing;
            const double z=l.z-i,f=output.surface(l.x,l.y,z-1.1,z+.42);
            if(std::isfinite(f)){h=f;return true;}
        }
        return false;
    }
    bool confirmLanded(unsigned originalId,Pose p){
        if(!landingReady()||originalId!=::gatenx::intro_profile::Booth||!p.grounded||!std::isfinite(p.x+p.y+p.z))return false;
        // New integration guard only: actual successful placement by Unreal's movement/collision adapter, no invented floor.
        if(std::hypot(p.x-surface.landing.x,p.y-surface.landing.y)>.25)return false;
        double floor=surface.landing.z;
        if(output.queries.floor){if(!resolveLandingHeight(floor)||std::abs(p.z-floor)>.10)return false;}
        else if(std::abs(p.z-floor)>.25)return false; // Only the standalone legacy fixture has no scene query.
        story.stage=intro::StoryStage::LowerTraining;return true;
    }
    bool sample(std::uint64_t seq,Pose q,Input in,double dt){
        if(!loaded||!seq||seq<=last||done()||!std::isfinite(dt)||dt<0||dt>1.||!std::isfinite(q.x+q.y+q.z+q.yaw))return false;
        last=seq;output.disabled.clear();walk::Player p{output,q.x,q.y,q.z,q.yaw,q.grounded,q.crouched};
        using S=intro::StoryStage;using L=intro::LowerStage;const auto before=story.stage;
        if((before==S::GuardExchange||before==S::GuardTwoExchange||before==S::HatCheck||(before==S::LowerTraining&&basement.stage==L::Briefing))&&!in.dialogAtLastPage)in.use=false;
        if(before==S::LowerTraining){
            if(in.use&&story.usableDoor(p)>=0)return story.tick(p,&effectsOnly,true,in.cancel,in.inventory);
            return basement.tick(p,effectsOnly,in.use,in.strike,in.cancel);
        }
        const bool changed=story.tick(p,&effectsOnly,in.use,in.cancel,in.inventory);
        if(story.stage==S::Descent){const bool ready=landingReady();descent+=dt;if(!ready&&landingReady())return true;}
        return changed;
    }
};
}
