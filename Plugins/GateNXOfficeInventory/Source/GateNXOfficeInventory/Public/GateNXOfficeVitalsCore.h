#pragma once
#include "GateNXOfficeSessionCore.h"
#include <algorithm>
#include <cmath>

namespace gatenx::office_vitals {
namespace oc=gatenx::office_continue;
using Camp=oc::wire::Camp;
enum class Action : uint8_t { Ticks, Eat, Drink };
struct View {
    uint32_t food{},water{},hp{},rations{},bottles{},foodTicks{},waterTicks{},damageTicks{},careerWord{};
    bool alive()const{return hp!=0;}
};
struct CampRules: Camp {
    // These are the exact CP215 member bodies. No independent stock storage survives a transaction.
    #include "OfficeVitalsCP215/OriginalCampNeeds.inl"
};
inline bool view(const oc::Snapshot& state, View& out) {
    const auto& base=state.base;const auto& c=base.camp;
    if(!c.valid()||base.progress.hp>100)return false;
    const auto w=base.careerStatePresent()?base.careerWord():0u;
    if((base.careerStatePresent()&&!oc::wire::career::Session::officeWord(w))||(!base.careerStatePresent()&&base.headerPad))return false;
    out={c.food,c.water,base.progress.hp,c.rations,c.bottles,c.fedTicks,c.wetTicks,c.damageTicks,w};return true;
}
inline bool change(oc::Snapshot& state,Action action,unsigned ticks,bool movingSprint,uint32_t expectedWord,View& out,
                   auto&& adoptCareer) {
    View old{};if(!view(state,old)||!old.alive()||old.careerWord!=expectedWord)return false;
    // Keep the Office snapshot + the menu's career fraction on the same game-thread transaction.
    CampRules next;static_cast<Camp&>(next)=state.base.camp;auto hp=old.hp;
    auto session=old.careerWord?oc::wire::career::Session::read(old.careerWord):oc::wire::career::Session{};
    if(action==Action::Ticks){
        if(ticks>10)return false;
        for(unsigned t=0;t<ticks;++t){const auto step=session.needTick(movingSprint);next.tickNeeds(step.food,step.water,hp);}
    } else if(action==Action::Eat||action==Action::Drink) {
        if(ticks||!next.consume(action==Action::Drink))return false;
    } else return false;
    oc::Snapshot draft=state;draft.base.camp=static_cast<Camp&>(next);draft.base.progress.hp=hp;
    const auto newWord=old.careerWord?session.word():0u;
    if(old.careerWord&&!oc::setCareerWord(draft,newWord))return false;
    View read{};if(!view(draft,read)||!adoptCareer(newWord))return false;
    state.base.camp=draft.base.camp;state.base.progress.hp=hp;state.base.headerPad=draft.base.headerPad;out=read;return true;
}
// Fixed step used by CP215 Game::advance. Fractional frame time is transient, not part of the save schema.
struct Clock {
    double elapsed{};
    bool frame(double dt,bool gameplayBlocked, auto&& transact) {
        if(!std::isfinite(dt)||dt<0.)return false;
        if(gameplayBlocked)return true;
        double next=elapsed+std::clamp(dt,0.,.1);unsigned n=0;
        while(next+1e-10>=.01){next-=.01;++n;}
        if(n>10||(n&&!transact(n)))return false;
        elapsed=next;return true;
    }
};
}
