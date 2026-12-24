#pragma once
#include "office_bench_power_rules.hpp"
#include "office_clock_save.hpp"

namespace office::bench::power {
// Stock Office time rules confirmed by the earlier audit, minus every
// security-bot actor, spawn hook, and legacy test interaction.
class FreshClock {
    static constexpr double Hour=3600., Morning=6*Hour, Night=21*Hour, Start=7*Hour, End=office::worldclock::CycleSeconds;
    static constexpr double DayRate=30., NightRate=120.;
    double at_=-1.;
public:
    void startNew() noexcept {at_=Start;}
    void forget() noexcept {at_=-1.;}
    office::worldclock::Snapshot snapshot()const noexcept {return {at_};}
    bool restore(office::worldclock::Snapshot saved)noexcept {
        if(!saved.known()){forget();return false;}
        at_=saved.seconds;
        return true;
    }
    Grid phase()const noexcept {
        if(!snapshot().known())return Grid::Unknown;
        return at_>=Morning&&at_<Night?Grid::Day:Grid::Night;
    }
    void advance(double dt,bool active,bool focused,bool paused,bool alive) noexcept {
        if(!active||!focused||paused||!alive||!std::isfinite(dt)||dt<=0.||phase()==Grid::Unknown)return;
        double remain=std::min(dt,.1);
        while(remain>0.){
            const auto part=phase();
            const auto rate=part==Grid::Day?DayRate:NightRate;
            const auto boundary=part==Grid::Day?Night:at_<Morning?Morning:End;
            const auto until=std::max(0.,(boundary-at_)/rate);
            if(remain<until){
                const auto next=at_+remain*rate;
                if(next<boundary){at_=next;break;}
            }
            remain=std::max(0.,remain-until);
            at_=boundary==End?0.:boundary;
        }
    }
};
}
