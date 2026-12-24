#pragma once
#include "GateNXCareerCore.h"

namespace gatenx::career_bridge {
#if __has_include("OfficeArrival.private.inl")
#include "OfficeArrival.private.inl"
#else
inline constexpr double AtriumXCm=0.,AtriumYCm=0.,AtriumFloorCm=0.,AtriumPitch=0.,AtriumYaw=0.;
constexpr bool atriumFloor(unsigned,unsigned){return false;}
#endif
inline bool validOfficeWord(uint32_t w){return career_wire::Session::officeWord(w);}
// A pending proposal isn't a new run until both the real scene/Office accept.
// On invalid event, preserve the proposal; only the originally issued word can resolve it.
template<class Start,class Resolve>
bool start(bool hasPending,uint32_t pending,uint32_t eventWord,Start&& realStart,Resolve&& resolve) {
    if(!hasPending||pending!=eventWord||!validOfficeWord(eventWord))return false;
    const bool accepted=realStart(eventWord);
    const bool resolved=resolve(accepted);return resolved&&accepted;
}
// Skip writing when a career-less legacy Office and a stale active career disagree, or vice versa.
template<class PutWord,class Pose,class Write,class R>
R save(bool idle,bool hasActive,uint32_t active,uint32_t office,PutWord&& putWord,Pose&& pose,Write&& write,R refused) {
    if(!idle||((office!=0)!=hasActive))return refused;
    if(hasActive){
        if(!validOfficeWord(active)||!validOfficeWord(office))return refused;
        const auto old=career_wire::Session::read(office),next=career_wire::Session::read(active);
        if(old.profile.job!=next.profile.job||old.profile.traits!=next.profile.traits)return refused;
    }
    if(!pose())return refused;
    if(hasActive&&!putWord(active))return refused;
    return write();
}
// Called by Office's validated pre-commit callback. Zero is authoritative only
// after successful decode of a legacy record, never as a malformed-word fallback.
template<class Place,class Restore,class Revert>
bool adopt(bool idle,uint32_t officeWord,Place&& place,Restore&& restore,Revert&& revert) {
    if(!idle||(officeWord!=0&&!validOfficeWord(officeWord)))return false;
    if(!place())return false;
    if(restore(officeWord))return true;
    revert();return false;
}
}
