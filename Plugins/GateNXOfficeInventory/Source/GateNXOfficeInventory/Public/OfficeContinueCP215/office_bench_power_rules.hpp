#pragma once
#include "office_bench_rules.hpp"
#include "world_rules_196.hpp"
#include <cstdint>

namespace office::bench::power {
struct Socket {unsigned id,mesh;V origin;double yaw;};
inline constexpr double PortMaxCable=4.,EyeReach=1.80,EyeDot=.88;
enum class Grid {Unknown,Day,Night,Blackout,Interrupted};
enum class State {NoCable,Held,LinkedUnknown,LinkedOff,LinkedDay,LinkedNight};
enum class Route {Ready,TooFar,ThroughWall,WrongSide,Invalid};
enum class Action {NoTarget,Held,Cancelled,Linked,Unplugged,AlreadyLinked,NeedBench,NeedSource,TooFar,ThroughWall,WrongSide,Unavailable};
inline const char* text(Action a){
    switch(a){
      case Action::Held:return "Held";
      case Action::Cancelled:return "Cancelled";
      case Action::Linked:return "Linked";
      case Action::Unplugged:return "Unplugged";
      case Action::AlreadyLinked:return "Already Linked";
      case Action::NeedBench:return "Need Bench";
      case Action::NeedSource:return "Need Source";
      case Action::TooFar:return "Too Far";
      case Action::ThroughWall:return "Through Wall";
      case Action::WrongSide:return "Wrong Side";
      case Action::Unavailable:return "Unavailable";
      default:return nullptr;
    }
}
inline const char* useText(State s){
    switch(s){
      case State::LinkedDay:return "Linked Day";
      case State::LinkedNight:return "Linked Night";
      case State::LinkedOff:return "Linked Off";
      case State::LinkedUnknown:return "Linked Unknown";
      default:return "No power";
    }
}
inline const char* prompt(State s){
    switch(s){
      case State::LinkedDay:return "Linked Day";
      case State::LinkedNight:return "Linked Night";
      case State::LinkedOff:return "Linked Off";
      case State::LinkedUnknown:return "Linked Unknown";
      default:return "A  WORKBENCH (UNPOWERED)";
    }
}
inline bool visibleTarget(Look view,V at,V front,double nearMeters=EyeReach){
    const auto d=at-view.eye;
    const auto r=dot(d,d);
    return view.grounded&&finite(view.eye)&&finite(view.direction)&&finite(at)&&finite(front)&&
        r>.01&&r<=nearMeters*nearMeters&&dot(d,view.direction)>EyeDot*std::sqrt(r)&&
        dot(view.eye-at,front)>.025;
}
inline V front(const Socket& s){
    const double r=s.yaw*Pi/180.;
    return {std::cos(r),std::sin(r),0.};
}
template<class Sight> Route connectable(const Socket& s,V face,V connector,V benchFront,Sight clear){
    if(!s.id||!s.mesh||!finite(face)||!finite(connector)||!finite(benchFront)||!std::isfinite(s.yaw))return Route::Invalid;
    const V d=connector-face;
    const double l=dot(d,d);
    if(l<.001||l>PortMaxCable*PortMaxCable)return Route::TooFar;
    // Conservative port-only physical straight cable checks; no native cable
    // alignment, rerouting or server reach is inferred from the source radius.
    if(dot(d,front(s))<-.04||dot(face-connector,benchFront)<.015)return Route::WrongSide;
    return clear(face,connector,s.mesh)?Route::Ready:Route::ThroughWall;
}
class Link {
    unsigned held_=0,linked_=0;
public:
    unsigned held()const{return held_;}
    unsigned connected()const{return linked_;}
    bool carrying()const{return held_!=0;}
    void reset(){held_=linked_=0;}
    bool restore(unsigned known,Route proof){
        reset();
        if(!known||proof!=Route::Ready)return false;
        linked_=known;return true; // restore a physical link, never a power state
    }
    Action cancel(){if(!held_)return Action::NoTarget;held_=0;return Action::Cancelled;}
    Action useOutlet(unsigned known){
        if(!known)return Action::NoTarget;
        if(linked_==known){linked_=held_=0;return Action::Unplugged;}
        if(linked_)return Action::AlreadyLinked;
        if(held_==known)return cancel();
        held_=known;return Action::Held;
    }
    Action useReceiver(bool placed,unsigned source,Route proof){
        if(linked_)return Action::AlreadyLinked;
        if(!held_)return Action::NeedSource;
        if(!placed)return Action::NeedBench;
        if(source!=held_)return Action::Unavailable;
        switch(proof){
          case Route::Ready:linked_=held_;held_=0;return Action::Linked;
          case Route::TooFar:return Action::TooFar;
          case Route::ThroughWall:return Action::ThroughWall;
          case Route::WrongSide:return Action::WrongSide;
          default:return Action::Unavailable;
        }
    }
    State state(Grid grid,bool placed,office::worldrules::Selection rules=office::worldrules::Selection::Legacy)const{
        if(!placed||!linked_)return held_?State::Held:State::NoCable;
        if(grid==Grid::Unknown)return State::LinkedUnknown;
        if(grid==Grid::Day)return State::LinkedDay;
        // This is the socket night cut only. Blackout and interruption still win.
        if(grid==Grid::Night&&!office::worldrules::cutAtNight(rules))return State::LinkedNight;
        return State::LinkedOff;
    }
};
}
