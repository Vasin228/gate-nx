#pragma once
#include <cstdint>

namespace office::worldrules {
// One sourced Sandbox rule. Legacy is the unchanged behavior without an
// explicit per-world choice. This does not set the clock or assert mains power.
enum class Selection : std::uint8_t { Legacy=0, NightOff=1, NightOn=2 };
inline constexpr Selection Default=Selection::NightOff;
inline constexpr const char* Label="Power Sockets Off at Night";
inline constexpr bool valid(Selection s){
    return s==Selection::Legacy||s==Selection::NightOff||s==Selection::NightOn;
}
inline constexpr bool explicitChoice(Selection s){
    return s==Selection::NightOff||s==Selection::NightOn;
}
inline constexpr bool cutAtNight(Selection s){return s!=Selection::NightOn;}

namespace wire {
// v13 ONLY: v12 career tag followed by one version-specific formerly-reserved
// bit, captured by both the unchanged record and bound-tail checksums.
// An unset bit in v13 means the explicit stock choice. In v12 it is not a rule.
inline constexpr std::uint32_t KeepNightSockets=0x00004000u;
inline constexpr std::uint32_t careerWord(std::uint32_t word){return word&~KeepNightSockets;}
inline constexpr std::uint32_t pack(std::uint32_t career,Selection rule){
    return careerWord(career)|(rule==Selection::NightOn?KeepNightSockets:0u);
}
inline constexpr Selection choice(std::uint32_t word){
    return (word&KeepNightSockets)?Selection::NightOn:Selection::NightOff;
}
}

struct Keys {bool up=false,down=false,left=false,right=false,accept=false,back=false,focused=true;int stickY=0;};
enum class Result {None,Changed,Cancelled,Next};

class Setup {
    Selection draft_=Default;
    unsigned cursor_=0;
    bool open_=false,tilted_=false;
public:
    bool active()const{return open_;}
    unsigned cursor()const{return cursor_;}
    Selection draft()const{return draft_;}
    void begin(int stickY,bool resume=false){
        if(!resume)draft_=Default;
        cursor_=0;open_=true;tilted_=stickY>16500||stickY< -16500;
    }
    void clear(){*this={};}
    Result input(Keys k){
        if(!open_)return Result::None;
        const bool tilt=k.stickY>16500||k.stickY< -16500;
        const bool fresh=tilt&&!tilted_;
        if(!k.focused){tilted_=tilt;return Result::None;}
        if(fresh)tilted_=true;
        else if(k.stickY<8200&&k.stickY> -8200)tilted_=false;
        if(k.back){clear();return Result::Cancelled;}
        const bool u=k.up||(fresh&&k.stickY>0),d=k.down||(fresh&&k.stickY<0);
        if(u||d){
            if(u==d)return Result::None;
            cursor_^=1u;return Result::Changed;
        }
        if(cursor_==0){
            if(k.left||k.right){
                if(k.left==k.right)return Result::None;
                const auto next=k.left?Selection::NightOn:Selection::NightOff;
                if(next==draft_)return Result::None;
                draft_=next;return Result::Changed;
            }
            if(k.accept){
                draft_=cutAtNight(draft_)?Selection::NightOn:Selection::NightOff;
                return Result::Changed;
            }
        }else if(k.accept&&!k.left&&!k.right){open_=false;return Result::Next;}
        return Result::None;
    }
};
}
