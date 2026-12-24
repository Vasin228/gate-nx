#pragma once
#include "GateNXVIntroContinuation.h"
namespace gatevintro {
#include "CP215Captions.inl"
struct Dialogue {
    intro::Captions book{};bool loaded=false;
    bool load(const char* surface,const char* lower,const char* end){
        if(loaded||!surface||!lower||!end)return false;
        Lines a{surface},b{lower},c{end};intro::Captions next{};
        if(!next.read(&a)||!next.read(&b)||!next.read(&c))return false;
        for(unsigned i=0;i<9;++i)if(next.item[i].count==0)return false; // original nine exported groups; no unsupported retry voice.
        book=next;loaded=true;return true;
    }
    static int key(const Session& s){
        using S=intro::StoryStage;using L=intro::LowerStage;using E=intro::LastStage;using C=intro::CaptionId;
        if(!s.early.loaded)return -1;
        switch(s.early.story.stage){
        case S::GuardExchange:return int(s.early.story.gotPal?C::AfterPal:C::BeforePal);
        case S::GuardTwoExchange:return int(C::GuardTwo);case S::HatCheck:return int(C::GuardTwoEquipped);
        default:break;}
        if(s.early.story.stage==S::LowerTraining&&s.early.basement.stage==L::Briefing)return int(C::GuardThree);
        if(s.aid.bleeding&&s.aid.brief)return int(C::BandageBrief);
        if(s.finish.stage==E::Brief)return int(C::HeaterBrief);
        if(s.finish.stage==E::Farewell)return int(C::HeaterFinish);
        return -1;
    }
    unsigned pages(int k)const{return loaded&&k>=0&&k<int(intro::CaptionId::Count)?unsigned((book.item[std::size_t(k)].count+2)/3):0;}
};
// Key-driven page-gating is shared between the project character & the real-source host tests.
struct DialogueCursor{
    int current=-1;unsigned page=0;
    void sync(int key){if(key!=current){current=key;page=0;}}
    bool last(unsigned pages)const{return current<0||(pages>0&&page+1==pages);}
    bool use(unsigned pages){if(!last(pages)&&pages>0&&page+1<pages){++page;return false;}return last(pages);}
};
}
