#pragma once
#include <array>
#include <cstdint>
namespace gatenx::office_wire::career {
enum class Job : unsigned { None=0, Lab=1, Intern=2 };
enum Trait : unsigned { Light=0, Moist=1, Defense=2, Hearty=3, Dry=4, Traits=5 };
struct JobRow { Job key; const char* nativeKey; const char* title; int points; };
inline constexpr std::array<JobRow,2> Jobs{{
    {Job::Lab,"NoPhD","Lab Assistant",10},
    {Job::Intern,"PhD_Intern","Summer Intern",12},
}};
struct TraitRow { const char* nativeKey; const char* title; const char* hint; int cost; uint32_t conflicts; };
inline constexpr uint32_t bit(Trait t){return 1u<<unsigned(t);}
inline constexpr std::array<TraitRow,Traits> Rows{{
    {"Trait_LightEater","Light Eater","Food decay: 0.8x",3,bit(Hearty)},
    {"Trait_Moist","Naturally Moist","Water decay: 0.8x",4,bit(Dry)},
    {"Trait_SelfDefense","Self Defense","Melee bonus (unavailable here)",5,0},
    {"Trait_HeartyAppetite","Hearty Appetite","Food decay: 1.6x",-3,bit(Light)},
    {"Trait_Dry","Dry Skin","Water decay: 1.2x",-3,bit(Moist)}
}};
inline constexpr unsigned jobIndex(Job j){
    for(unsigned n=0;n<Jobs.size();++n)if(Jobs[n].key==j)return n;
    return unsigned(Jobs.size());
}
inline constexpr const JobRow* lookup(Job j){const auto i=jobIndex(j);return i<Jobs.size()?&Jobs[i]:nullptr;}
// Office1 has no enabled player melee system. The original row remains
// visible but unavailable and cannot debit this local world's points.
inline constexpr bool officeTrait(Trait t){return unsigned(t)<Traits&&t!=Defense;}
struct Profile {
    Job job=Job::None;
    uint32_t traits=0;
    constexpr bool has(Trait t)const{return (traits&bit(t))!=0;}
    constexpr int points()const{
        const auto i=jobIndex(job);int n=i<Jobs.size()?Jobs[i].points:0;
        for(unsigned i=0;i<Traits;++i)if(traits&(1u<<i))n-=Rows[i].cost;
        return n;
    }
    constexpr bool known()const{
        if(jobIndex(job)>=Jobs.size()||(traits&~31u))return false;
        for(unsigned i=0;i<Traits;++i)if((traits&(1u<<i))&&(traits&Rows[i].conflicts))return false;
        return true;
    }
    constexpr bool valid()const{return known()&&points()>=0;}
    constexpr bool officePlayable()const{return valid()&&!has(Defense);}
    constexpr unsigned hungerFifths()const{return has(Light)?4:has(Hearty)?8:5;}
    constexpr unsigned thirstFifths()const{return has(Moist)?4:has(Dry)?6:5;}
    constexpr int melee()const{return has(Defense)?3:0;}
};
struct NeedStep {unsigned food,water;};
struct Session {
    Profile profile{};
    unsigned foodFraction=0,waterFraction=0;
    constexpr uint32_t word()const{
        return 0x4a000000u|profile.traits|(unsigned(profile.job)<<5)|(foodFraction<<8)|(waterFraction<<11);
    }
    static constexpr Session read(uint32_t w){
        return {{Job((w>>5)&7u),w&31u},(w>>8)&7u,(w>>11)&7u};
    }
    static constexpr bool validWord(uint32_t w){
        if((w&0xffffc000u)!=0x4a000000u)return false;
        const auto r=read(w);
        return r.profile.valid()&&r.foodFraction<5&&r.waterFraction<5;
    }
    static constexpr bool officeWord(uint32_t w){
        return validWord(w)&&read(w).profile.officePlayable();
    }
    static unsigned scale(unsigned tick,unsigned fifths,unsigned& fragment){
        const unsigned steps=tick*fifths+fragment;fragment=steps%5;return steps/5;
    }
    NeedStep needTick(bool sprinting){
        const unsigned step=sprinting?2u:1u;
        return {scale(step,profile.hungerFifths(),foodFraction),scale(step,profile.thirstFifths(),waterFraction)};
    }
};
static_assert(Profile{Job::Lab,bit(Light)|bit(Moist)|bit(Defense)}.points()==-2);
static_assert(Profile{Job::Intern,bit(Light)|bit(Moist)|bit(Defense)}.valid());
enum class Page { Closed, Job, Traits, Review };
enum class Result { None, Closed, Start };
enum class Error { None, Conflict, Budget, Unsupported };
struct Input { bool up=false,down=false,left=false,right=false,accept=false,back=false,focused=true;int stickY=0; };
struct Flow {
    Page page=Page::Closed;
    Profile draft{Job::Lab,0};
    unsigned cursor=0;
    bool tilted=false;
    Error error=Error::None;
    bool active()const{return page!=Page::Closed;}
    void enter(){*this={};page=Page::Job;}
    void close(){page=Page::Closed;error=Error::None;tilted=false;}
    bool toggle(Trait t){
        if(unsigned(t)>=Traits)return false;
        const auto flag=bit(t);
        if(draft.traits&flag){draft.traits&=~flag;error=Error::None;return true;}
        if(!officeTrait(t)){error=Error::Unsupported;return false;}
        if(draft.traits&Rows[t].conflicts){error=Error::Conflict;return false;}
        draft.traits|=flag;error=Error::None;return true;
    }
    Result input(Input i){
        if(!active())return Result::None;
        const bool tilt=i.stickY>16500||i.stickY< -16500,fresh=tilt&&!tilted;
        if(!tilt&&i.stickY<8200&&i.stickY> -8200)tilted=false;
        if(fresh||!i.focused)tilted=tilt;
        if(!i.focused)return Result::None;
        if(i.back){
            error=Error::None;
            if(page==Page::Job){close();return Result::Closed;}
            if(page==Page::Review){page=Page::Traits;cursor=Traits;return Result::None;}
            page=Page::Job;cursor=draft.job==Job::Intern?1u:0u;return Result::None;
        }
        // Accept and direction in a single frame never apply two actions.
        const int dir=int(i.down||(fresh&&i.stickY<0)||(page==Page::Job&&i.right))-
            int(i.up||(fresh&&i.stickY>0)||(page==Page::Job&&i.left));
        if(page!=Page::Review&&dir){
            const int count=page==Page::Job?int(Jobs.size()):int(Traits)+2;
            cursor=unsigned((int(cursor)+dir+count)%count);
            if(page==Page::Job)draft.job=Jobs[cursor].key;
            error=Error::None;
            return Result::None;
        }
        if(!i.accept)return Result::None;
        if(page==Page::Job){page=Page::Traits;cursor=0;return Result::None;}
        if(page==Page::Traits){
            if(cursor<Traits)toggle(Trait(cursor));
            else if(cursor==Traits){
                if(!draft.officePlayable())error=Error::Budget;
                else {page=Page::Review;error=Error::None;}
            }else {page=Page::Job;cursor=draft.job==Job::Intern?1u:0u;error=Error::None;}
            return Result::None;
        }
        if(!draft.officePlayable()){page=Page::Traits;cursor=Traits;error=Error::Budget;return Result::None;}
        close();return Result::Start;
    }
};
}
