#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace office::worldclock {
inline constexpr double CycleSeconds=86400.;
struct Snapshot {
    double seconds=-1.; // Runtime-only unknown sentinel; prohibited on the wire.
    bool known()const noexcept {
        return std::isfinite(seconds)&&!std::signbit(seconds)&&seconds<CycleSeconds;
    }
};
namespace wire {
// v9 appends OCLK, one little-endian binary64 gameplay time, and CRC-32.
// The CRC covers all preceding bytes: legacy prefix, bench section, OCLK and clock.
// No phase, result, outlet power bit, date, sleep duration or offline clock.
inline constexpr std::size_t LegacyPrefixSize=360,BenchSize=48,PrefixSize=LegacyPrefixSize+BenchSize;
inline constexpr std::size_t ClockSize=16,CheckAt=12,ExactSize=PrefixSize+ClockSize;
inline constexpr std::uint32_t Magic=0x4b4c434fu; // OCLK
using Prefix=std::array<std::uint8_t,PrefixSize>;
using Bytes=std::array<std::uint8_t,ClockSize>;
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559);
template<class Record,class Bench>
inline Prefix prefix(const Record& record,const Bench& bench)noexcept {
    static_assert(sizeof(Record)==LegacyPrefixSize&&sizeof(Bench)==BenchSize);
    Prefix p{};
    std::memcpy(p.data(),&record,LegacyPrefixSize);
    std::memcpy(p.data()+LegacyPrefixSize,bench.data(),BenchSize);
    return p;
}
inline void put(Bytes& bytes,std::size_t at,std::uint64_t value,unsigned width)noexcept {
    for(unsigned i=0;i<width;++i)bytes[at+i]=std::uint8_t(value>>(8*i));
}
inline std::uint64_t get(const Bytes& bytes,std::size_t at,unsigned width)noexcept {
    std::uint64_t value=0;
    for(unsigned i=0;i<width;++i)value|=std::uint64_t(bytes[at+i])<<(8*i);
    return value;
}
inline std::uint32_t crcUpdate(std::uint32_t state,const std::uint8_t* data,std::size_t size)noexcept {
    while(size--){
        state^=*data++;
        for(unsigned bit=0;bit<8;++bit)state=(state>>1)^(0xedb88320u&(0u-(state&1u)));
    }
    return state;
}
inline std::uint32_t digest(const Prefix& prefixBytes,const Bytes& footer)noexcept {
    const auto start=crcUpdate(0xffffffffu,prefixBytes.data(),prefixBytes.size());
    return crcUpdate(start,footer.data(),CheckAt)^0xffffffffu;
}
inline bool encode(const Prefix& p,Snapshot state,Bytes& out)noexcept {
    if(!state.known())return false;
    Bytes next{};
    put(next,0,Magic,4);
    std::uint64_t value=0;
    std::memcpy(&value,&state.seconds,8);
    put(next,4,value,8);
    put(next,CheckAt,digest(p,next),4);
    out=next;
    return true;
}
inline bool decode(const Prefix& p,const Bytes& b,Snapshot& out)noexcept {
    if(get(b,0,4)!=Magic||get(b,CheckAt,4)!=digest(p,b))return false;
    const auto value=get(b,4,8);
    Snapshot next;
    std::memcpy(&next.seconds,&value,8);
    if(!next.known())return false;
    out=next;
    return true;
}
}
}
