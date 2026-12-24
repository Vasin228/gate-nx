#pragma once
#include "office_clock_save.hpp"
#include <cstdint>

namespace office::progress_save {
enum class PipePhase : unsigned { Unseeded, Rolled, Pending, Taken };
struct SecondPipe {
    PipePhase phase=PipePhase::Unseeded;
    unsigned metal=0;
    constexpr bool initialized()const noexcept{return phase!=PipePhase::Unseeded;}
    constexpr bool valid()const noexcept{
        return unsigned(phase)<=unsigned(PipePhase::Taken)&&
            (metal==0||metal==3||metal==4)&&(initialized()||metal==0);
    }
    constexpr bool depleted()const noexcept{return phase==PipePhase::Pending||phase==PipePhase::Taken;}
    constexpr unsigned takenMetal()const noexcept{return phase==PipePhase::Taken?metal:0u;}
    constexpr unsigned takenGauge()const noexcept{return phase==PipePhase::Taken?1u:0u;}
    constexpr std::uint32_t packed()const noexcept{
        return unsigned(phase)|(metal==3?4u:metal==4?8u:metal==0?0u:12u);
    }
    static constexpr SecondPipe unpack(std::uint32_t bits) noexcept{
        const auto roll=bits>>2;
        return {PipePhase(bits&3u),roll==0?0u:roll==1?3u:roll==2?4u:5u};
    }
};
inline constexpr std::uint64_t rollWord(std::uint64_t seed,unsigned primaryActor) noexcept {
    // The same bijective SplitMix permutation as the existing first pipe.
    // Separate pairs of output bits carry the two rolls: no sequence advance,
    // shared counter, or order dependence when either instance is played first.
    std::uint64_t z=seed+std::uint64_t(primaryActor)*0x9E3779B97F4A7C15ULL;
    z=(z^(z>>30))*0xBF58476D1CE4E5B9ULL;z=(z^(z>>27))*0x94D049BB133111EBULL;
    return z^(z>>31);
}
inline constexpr unsigned pipeWeight(std::uint64_t sample) noexcept{
    return (sample&1u)?0u:((sample&2u)?4u:3u);
}
inline constexpr SecondPipe rolledSecond(std::uint64_t independentSample) noexcept {
    return {PipePhase::Rolled,pipeWeight(independentSample)};
}
inline constexpr SecondPipe migratedSecond(std::uint32_t recordedChecksum,std::uint32_t generation) noexcept {
    // Older slots did not store this node or the original 64-bit session seed.
    // Re-reading exactly the same old generation (including v2) is stable.
    // After the first new-format save the explicit untouched roll is used.
    return rolledSecond(rollWord((std::uint64_t(recordedChecksum)<<32)|generation,2u)>>32);
}
namespace pipe_wire {
// v10 occupies 440 bytes: 360 unchanged prefix bytes, 48 bench bytes,
// 16 original clock bytes (all-zero iff the historical clock remains unknown),
// and this 16-byte PIP2 footer. CRC detects damage; it is not authentication.
namespace cw=office::worldclock::wire;
inline constexpr std::size_t Size=16,CheckAt=12,ExactSize=cw::ExactSize+Size;
inline constexpr std::uint32_t Magic=0x32504950u;
using Bytes=std::array<std::uint8_t,Size>;
inline bool zeroClock(const cw::Bytes& t) noexcept {
    return t==cw::Bytes{};
}
inline std::uint32_t digest(const cw::Prefix& p,const cw::Bytes& t,const Bytes& q) noexcept{
    auto h=cw::crcUpdate(0xffffffffu,p.data(),p.size());
    h=cw::crcUpdate(h,t.data(),t.size());
    return cw::crcUpdate(h,q.data(),CheckAt)^0xffffffffu;
}
inline bool encode(const cw::Prefix& p,const cw::Bytes& t,SecondPipe state,
                   bool known,Bytes& out) noexcept {
    if(!state.valid()||!state.initialized()||known==zeroClock(t))return false;
    Bytes next{};
    cw::put(next,0,Magic,4);
    cw::put(next,4,state.packed(),4);
    cw::put(next,8,known?1u:0u,4);
    cw::put(next,CheckAt,digest(p,t,next),4);
    out=next;return true;
}
inline bool decode(const cw::Prefix& p,const cw::Bytes& t,const Bytes& q,
                   SecondPipe& state,bool& known) noexcept {
    if(cw::get(q,0,4)!=Magic||cw::get(q,CheckAt,4)!=digest(p,t,q))return false;
    const auto flag=cw::get(q,8,4);
    if(flag>1||bool(flag)==zeroClock(t))return false;
    const auto v=SecondPipe::unpack(std::uint32_t(cw::get(q,4,4)));
    if(!v.valid()||!v.initialized())return false;
    state=v;known=bool(flag);return true;
}
}
}
