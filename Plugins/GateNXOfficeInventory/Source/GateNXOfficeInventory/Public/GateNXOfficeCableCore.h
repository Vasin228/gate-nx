#pragma once
#include "GateNXOfficeSessionCore.h"
namespace gatenx::office_cable {
namespace oc=gatenx::office_continue;
namespace bench=office::bench;
namespace power=bench::power;
enum class Event:uint8_t { NoTarget, Held, Cancelled, Linked, Unplugged, AlreadyLinked, NeedBench, NeedSource,
    TooFar, ThroughWall, WrongSide, Unavailable, AimAtRecipe };
struct Hit { Event event=Event::NoTarget; uint32_t source=0; bool consumed()const noexcept{return event!=Event::NoTarget;} };
struct Aim {bench::V eye{},direction{};bool grounded=false,standing=false;};
inline bool view(Aim a) noexcept {
    const auto n=bench::dot(a.direction,a.direction);
    return a.grounded&&bench::finite(a.eye)&&bench::finite(a.direction)&&n>.999&&n<1.001;
}
template<class Scene> bool aimedAtBench(const oc::Snapshot& s,Aim aim,Scene& scene){
    if(!view(aim)||!s.bench.placed()||!scene.receiverReady(s.bench.anchor))return false;
    const auto center=s.bench.anchor.pose.point(0,0,.92);const auto d=center-aim.eye;const auto q=bench::dot(d,d);
    return q>.01&&q<bench::MaxRange*bench::MaxRange&&bench::dot(d,aim.direction)>.84*std::sqrt(q)&&scene.receiverSight(aim.eye,center);
}
template<class Scene> unsigned aimedAtOutlet(Aim a,Scene& scene) {
    if(!view(a)||!a.standing)return 0;
    bench::Look look{a.eye,a.direction,{},0.,true};unsigned id=0;double best=0;
    for(const auto& s:power::pinned::Active){
        if(!scene.registered(s))continue;
        const auto face=s.origin+power::front(s)*power::pinned::OutletFaceOffset;
        if(!power::visibleTarget(look,face,power::front(s)))continue;
        const auto d=face-a.eye;auto score=bench::dot(d,a.direction)/std::sqrt(bench::dot(d,d));
        if(score>best&&scene.outletSight(a.eye,face,s.mesh)){best=score;id=s.id;}
    }
    return id;
}
inline Event result(power::Action a) noexcept {
    switch(a){
      case power::Action::Held:return Event::Held;case power::Action::Cancelled:return Event::Cancelled;
      case power::Action::Linked:return Event::Linked;case power::Action::Unplugged:return Event::Unplugged;
      case power::Action::AlreadyLinked:return Event::AlreadyLinked;case power::Action::NeedBench:return Event::NeedBench;
      case power::Action::NeedSource:return Event::NeedSource;case power::Action::TooFar:return Event::TooFar;
      case power::Action::ThroughWall:return Event::ThroughWall;case power::Action::WrongSide:return Event::WrongSide;
      case power::Action::Unavailable:return Event::Unavailable;default:return Event::NoTarget;
    }
}
// The only authoritative connected ID remains in Snapshot::bench. The in-hand plug exists only for this focused play session.
class Input {
    uint32_t held_=0;
public:
    bool carrying() const noexcept {return held_!=0;}
    uint32_t held() const noexcept {return held_;}
    void clear() noexcept {held_=0;}
    template<class Scene> Hit press(oc::Snapshot& state,Aim aim,Scene& scene,bool useEdge,bool cancelEdge,
                                    bool gameplayActive,bool otherUseClaimed) {
        if(!gameplayActive){clear();return {};}
        if(cancelEdge&&held_){const auto previous=held_;clear();return {Event::Cancelled,previous};}
        if(!useEdge)return {};
        if(held_){
            if(state.bench.socket){clear();return {Event::AlreadyLinked,state.bench.socket};}
            if(!aimedAtBench(state,aim,scene))return {Event::NeedBench,held_};
            const auto* socket=oc::findSocket(held_);if(!socket||!scene.registered(*socket))return {Event::Unavailable,held_};
            const auto proof=oc::route(state.bench,held_,[&](auto a,auto b,unsigned m){return scene.cable(a,b,m);});
            power::Link verify;
            if(verify.useOutlet(held_)!=power::Action::Held)return {Event::Unavailable,held_};
            const auto r=verify.useReceiver(true,held_,proof);const uint32_t previous=held_;
            if(r==power::Action::Linked){state.bench.socket=verify.connected();clear();}
            return {result(r),previous};
        }
        // In the native controller, supplies, retained drops and keypad are handled before workbench/outlet.
        if(otherUseClaimed)return {};
        if(aimedAtBench(state,aim,scene))return {Event::AimAtRecipe,state.bench.socket};
        const auto source=aimedAtOutlet(aim,scene);if(!source)return {};
        if(state.bench.socket){
            if(state.bench.socket!=source)return {Event::AlreadyLinked,source};
            state.bench.socket=0;return {Event::Unplugged,source};
        }
        held_=source;return {Event::Held,source};
    }
};
}
