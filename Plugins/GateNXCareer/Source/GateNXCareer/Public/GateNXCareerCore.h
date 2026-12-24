#pragma once

#include <cstdint>
#include "CareerCP215/CareerRules.inl"
#include "CareerCP215/CareerCatalog.h"

namespace gatenx::career {
namespace wire = gatenx::career_wire;
namespace catalog = gatenx::career_catalog;

enum class Page : uint8_t { Closed, Job, Traits, Review, AwaitOffice };
enum class Event : uint8_t { None, ReturnedToWorldSetup, StartRequested };
struct Input {
    bool up{}, down{}, left{}, right{}, accept{}, back{}, focused{true};
    int stickY{}; // CP215 signed axis; positive is up.
};

class Controller
{
    wire::Flow flow_{};
    wire::Session live_{}, pending_{};
    bool awaiting_{false};

public:
    bool begin(int initialStickY=0) {
        if(flow_.active()||awaiting_) return false;
        flow_.enter();
        flow_.tilted=(initialStickY>16500||initialStickY< -16500);
        return true;
    }
    Page page() const {
        if(awaiting_) return Page::AwaitOffice;
        switch(flow_.page) {
            case wire::Page::Job: return Page::Job;
            case wire::Page::Traits: return Page::Traits;
            case wire::Page::Review: return Page::Review;
            default: return Page::Closed;
        }
    }
    int cursor() const { return (flow_.active()||awaiting_)?static_cast<int>(flow_.cursor):-1; }
    wire::Error error() const { return flow_.error; }
    const wire::Profile* draft() const { return (flow_.active()||awaiting_)?&flow_.draft:nullptr; }
    Event input(Input i) {
        if(awaiting_) return Event::None;
        const auto result=flow_.input({i.up,i.down,i.left,i.right,i.accept,i.back,i.focused,i.stickY});
        if(result==wire::Result::Closed) return Event::ReturnedToWorldSetup;
        if(result!=wire::Result::Start) return Event::None;
        // The CP215 loop then attempts startOfficeCareer. An unloaded UE office
        // must not erase the old active session or report a start that failed.
        pending_={flow_.draft,0,0}; awaiting_=true; return Event::StartRequested;
    }
    // Explicit row selection for a UMG widget; activation still goes through
    // the same CP215 accept path as keyboard/controller.
    bool focusRow(int row) {
        if(awaiting_||row<0) return false;
        if(flow_.page==wire::Page::Job) {
            if(row>=int(wire::Jobs.size())) return false;
            flow_.cursor=unsigned(row); flow_.draft.job=wire::Jobs[unsigned(row)].key;
        } else if(flow_.page==wire::Page::Traits){
            if(row>=int(wire::Traits)+2) return false;
            flow_.cursor=unsigned(row);
        } else return false;
        flow_.error=wire::Error::None; return true;
    }
    bool abandonDraft() {
        if(!awaiting_&&!flow_.active())return false;
        flow_.close();awaiting_=false;pending_={};return true;
    }
    bool pendingWord(uint32_t& word) const {
        if(!awaiting_)return false;
        word=pending_.word();return true;
    }
    bool resolveStart(bool officeAccepted) {
        if(!awaiting_) return false;
        if(officeAccepted) live_=pending_;
        else {flow_.page=wire::Page::Review;flow_.cursor=wire::Traits;flow_.error=wire::Error::None;flow_.tilted=false;}
        awaiting_=false;pending_={};return true;
    }
    bool liveWord(uint32_t& word) const {
        if(!live_.profile.officePlayable())return false;
        word=live_.word();return true;
    }
    // Successful Continue only. A 0/legacy-no-career is NOT a valid career
    // word, and is handled separately by the caller, never as bad-data recovery.
    bool restore(uint32_t word) {
        if(flow_.active()||awaiting_||!wire::Session::officeWord(word))return false;
        live_=wire::Session::read(word);return true;
    }
    bool clearForVerifiedLegacyContinue() {
        if(flow_.active()||awaiting_)return false;
        live_={};return true;
    }
    bool needTick(bool sprintHeld, bool movementAxisNonzero, uint32_t& food, uint32_t& water){
        if(flow_.active()||awaiting_||!live_.profile.officePlayable())return false;
        const auto n=live_.needTick(sprintHeld&&movementAxisNonzero);
        food=n.food;water=n.water;return true;
    }
};
}
