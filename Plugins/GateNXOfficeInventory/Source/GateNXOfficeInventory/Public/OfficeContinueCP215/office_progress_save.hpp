#pragma once
#include "office_vent_save.hpp"
#include "office_pipe_second.hpp"
#include <cstdint>

namespace office::progress_save {
// v6 uses the previous 32-bit Office word. Canonical flags reconstruct
// inventory; a slot cannot claim a second reward through a separate counter.
struct Desktop {
    unsigned strikes=0; // 0..5 portable contacts; 5 means depleted
    bool claimed=false;
    unsigned fans=1;    // precommitted 1..2 even before destruction
};
struct Workshop {uint8_t picks=0;bool bandage=false;};
struct State {
    uint32_t bits=0;
    enum : uint32_t {
        VentMask=15, PickShift=4, PickMask=31, ClothPick=16,
        Bandage=1u<<9, Desktop0=10, Desktop1=15,
        Equipped=1u<<20, Annex=1u<<21, Known=(1u<<22)-1, Invalid=1u<<31,
    };
    constexpr vent::SaveState ventState()const{return {bits&VentMask};}
    constexpr Workshop workshop()const{return {uint8_t((bits>>PickShift)&PickMask),bool(bits&Bandage)};}
    constexpr Desktop desktop(unsigned n)const{
        const auto v=(bits>>(n==0?Desktop0:Desktop1))&31u;
        return {v&7u,bool(v&8u),1u+((v>>4)&1u)};
    }
    constexpr bool equipped()const{return bits&Equipped;}
    constexpr bool annex()const{return bits&Annex;}
    static constexpr bool validPhase(Desktop v){
        return v.strikes<=5&&(!v.claimed||v.strikes==5)&&(v.fans==1||v.fans==2);
    }
    bool valid()const{
        const auto w=workshop();
        const auto a=desktop(0),b=desktop(1);
        return !(bits&~Known)&&ventState().valid()&&(!w.bandage||(w.picks&ClothPick))&&
               validPhase(a)&&validPhase(b)&&(!equipped()||ventState().tool())&&
               (!(a.strikes||b.strikes)||ventState().tool());
    }
    static State make(vent::SaveState v,Workshop w,Desktop a,Desktop b,bool equipped,bool annex){
        if(!v.valid()||w.picks>PickMask||!validPhase(a)||!validPhase(b))return {Invalid};
        const auto phase=[](Desktop p){return uint32_t(p.strikes)|(uint32_t(p.claimed)<<3)|((p.fans-1)<<4);};
        State result{v.bits|(uint32_t(w.picks)<<PickShift)|(w.bandage?Bandage:0u)|
                     (phase(a)<<Desktop0)|(phase(b)<<Desktop1)|(equipped?Equipped:0u)|(annex?Annex:0u)};
        return result.valid()?result:State{Invalid};
    }
};
static_assert(sizeof(State)==4);
// v7 retains the exact lower v6 word and adds one resolved source resource.
struct PipeState {
    unsigned metal=0;
    bool harvested=false,bench=false;
    enum : uint32_t { Shift=22, Harvested=1u<<24, Bench=1u<<25, Known=((1u<<26)-1)^State::Known };
    constexpr bool valid(unsigned extraTaken=0)const{
        return (metal==0||metal==3||metal==4)&&(extraTaken==0||extraTaken==3||extraTaken==4)&&
               (!bench||((harvested?metal:0u)+extraTaken>=2));
    }
    bool valid(State lower,unsigned extraTaken=0)const{
        return valid(extraTaken)&&(!bench||((lower.workshop().picks&15u)==15u&&
               (lower.desktop(0).claimed||lower.desktop(1).claimed)));
    }
    constexpr uint32_t bits()const {
        return ((metal==0?0u:metal==3?1u:metal==4?2u:3u)<<Shift)|
               (harvested?Harvested:0u)|(bench?Bench:0u);
    }
    static constexpr PipeState read(uint32_t all){
        const auto v=(all>>Shift)&3u;
        return {all&~(uint32_t(Known)|uint32_t(State::Known))?5u:v==0?0u:v==1?3u:v==2?4u:5u,
                bool(all&Harvested),bool(all&Bench)};
    }
};
}
