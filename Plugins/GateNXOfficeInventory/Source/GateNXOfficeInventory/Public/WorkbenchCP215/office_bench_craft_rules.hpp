#pragma once
#include "office_backpack_save.hpp"

namespace office::bench::craft {
inline constexpr unsigned ClothNeeded=2,PipeNeeded=1,ProductCount=1;
// Bounds a single source-verified Office recipe. It is not a general crafting,
// equipment, or research system. One receipt records the complete material exchange.
struct Inputs {unsigned cloth=0,metalPipe=0;};
enum class Gate {Ready,NeedBench,Unpowered,PowerUnknown,ResourceUnavailable};
enum class Result {Closed,Opened,NeedBench,Unpowered,PowerUnknown,Unavailable,NeedMaterials,AlreadyMade,Ready,Crafted};
inline const char* text(Result r){
    switch(r){
      case Result::NeedBench:return "Need Bench";
      case Result::Unpowered:return "Unpowered";
      case Result::PowerUnknown:return "Power Unknown";
      case Result::Unavailable:return "Unavailable";
      case Result::NeedMaterials:return "Need Materials";
      case Result::AlreadyMade:return "Already Made";
      case Result::Crafted:return "Crafted";
      default:return nullptr;
    }
}
class Panel {
    bool open_=false,learned_=false;
    Receipt receipt_{};
    static constexpr Result blocked(Gate gate){
        switch(gate){
          case Gate::NeedBench:return Result::NeedBench;
          case Gate::Unpowered:return Result::Unpowered;
          case Gate::PowerUnknown:return Result::PowerUnknown;
          case Gate::ResourceUnavailable:return Result::Unavailable;
          default:return Result::Ready;
        }
    }
public:
    bool open()const{return open_;}
    bool learned()const{return learned_;}
    bool tookExtra()const{return receipt_.extraPicked;}
    unsigned backpack()const{return receipt_.backpack?ProductCount:0;}
    bool equipped()const{return receipt_.equipped;}
    bool setEquipped(bool next){
        if(open_||!receipt_.backpack)return false;
        receipt_.equipped=next;return true;
    }
    unsigned extraBandages()const{return receipt_.extraBandage?1u:0u;}
    Receipt capture()const{return receipt_;}
    void close(){open_=false;}
    void reset(){*this={};}
    bool restore(Receipt state){
        if(!state.valid())return false;
        receipt_=state;open_=false;learned_=state.backpack;return true;
    }
    bool takeExtra(){
        if(open_||receipt_.extraPicked)return false;
        receipt_.extraPicked=true;return true;
    }
    bool useExtraForBandage(){
        if(open_||!receipt_.extraPicked||receipt_.extraBandage||receipt_.backpack)return false;
        receipt_.extraBandage=true;return true;
    }
    bool reserveLegacyCloth()const{return receipt_.backpack;}
    Inputs available(Inputs base)const{
        const auto use=unsigned(receipt_.backpack);
        const auto cloth=(base.cloth>=use?base.cloth-use:0u)+unsigned(receipt_.extraPicked&&!receipt_.extraBandage&&!use);
        return {cloth,base.metalPipe>=use?base.metalPipe-use:0u};
    }
    Result enter(Gate gate){
        if(const auto r=blocked(gate);r!=Result::Ready){close();return r;}
        open_=learned_=true;return Result::Opened;
    }
    Result keep(Gate gate){
        if(!open_)return Result::Closed;
        const auto r=blocked(gate);
        if(r!=Result::Ready)close();
        return r;
    }
    Result eligibility(Gate gate,Inputs base)const{
        if(!open_||!learned_)return Result::Closed;
        if(const auto r=blocked(gate);r!=Result::Ready)return r;
        if(receipt_.backpack)return Result::AlreadyMade;
        const auto m=available(base);
        return m.cloth<ClothNeeded||m.metalPipe<PipeNeeded?Result::NeedMaterials:Result::Ready;
    }
    Result craft(bool pressed,Gate gate,Inputs base){
        if(!pressed||!open_)return Result::Closed;
        if(const auto r=keep(gate);r!=Result::Ready)return r;
        const auto can=eligibility(gate,base);
        if(can!=Result::Ready)return can;
        // Sole atomic in-memory commit flag: debit both real sources and credit
        // one result at the same time, never a separately incremented counter.
        receipt_.backpack=true;return Result::Crafted;
    }
};
}
