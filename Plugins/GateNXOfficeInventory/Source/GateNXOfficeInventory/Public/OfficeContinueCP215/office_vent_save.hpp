#pragma once
#include <cstdint>

namespace office::vent {
// Slot schema 4 owns the previous zero-only reserved word. State is atomic
// with pose/progression: a removed grate always owns one unspent scrap here.
struct SaveState {
    uint32_t bits=0;
    enum : uint32_t {Tool=1, Grate=2, Scrap=4, Crouching=8, Known=15};
    bool valid()const {
        const auto phase=bits&~Crouching;
        return !(bits&~Known)&&(phase==0||phase==Tool||phase==(Tool|Grate|Scrap));
    }
    bool tool()const{return bits&Tool;}
    bool removed()const{return bits&Grate;}
    bool scrap()const{return bits&Scrap;}
    bool crouch()const{return bits&Crouching;}
    static SaveState capture(bool tool,bool removed,bool scrap,bool crouch){
        return {uint32_t(tool)*Tool|uint32_t(removed)*Grate|
                uint32_t(scrap)*Scrap|uint32_t(crouch)*Crouching};
    }
};
}
