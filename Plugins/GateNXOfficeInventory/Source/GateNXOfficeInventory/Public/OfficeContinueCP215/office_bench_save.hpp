#pragma once
#include "office_bench_rules.hpp"
#include <cstdint>
#include <cstring>
#include <limits>

// v8 appends a 48-byte little-endian tail to the unchanged 360-byte slot
// prefix. No native struct padding or narrowed poses in the added format.
namespace office::bench::save {
struct State {
    Anchor anchor{};
    uint32_t socket=0; // original outlet actor ID; 0 means disconnected
    bool placed()const{return anchor.support!=0;}
    bool valid()const{
        const auto p=anchor.pose;
        return placed()?finite(p.floor)&&std::isfinite(p.yaw)&&
            std::abs(p.floor.x)<=256.&&std::abs(p.floor.y)<=256.&&std::abs(p.floor.z)<=256.&&std::abs(p.yaw)<=Pi:
            !socket&&p.floor.x==0.&&p.floor.y==0.&&p.floor.z==0.&&p.yaw==0.;
    }
};
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559);
inline constexpr uint32_t Magic=0x48434e42u; // BNCH
inline constexpr size_t Size=48,CheckAt=44;
using Bytes=std::array<uint8_t,Size>;

inline void put(Bytes& out,size_t offset,uint64_t value,unsigned n){
    for(unsigned i=0;i<n;++i)out[offset+i]=uint8_t(value>>(8*i));
}
inline uint64_t get(const Bytes& in,size_t offset,unsigned n){
    uint64_t value=0;
    for(unsigned i=0;i<n;++i)value|=uint64_t(in[offset+i])<<(8*i);
    return value;
}
inline void putDouble(Bytes& out,size_t offset,double x){
    uint64_t raw=0;std::memcpy(&raw,&x,sizeof raw);put(out,offset,raw,8);
}
inline double getDouble(const Bytes& in,size_t offset){
    auto raw=get(in,offset,8);
    double x=0.;std::memcpy(&x,&raw,sizeof x);return x;
}
inline uint32_t checksum(const Bytes& b,uint32_t base){
    // Accidental damage / mismatched generation guard, not authentication.
    uint32_t h=2166136261u;
    for(unsigned i=0;i<4;++i)h=(h^uint8_t(base>>(8*i)))*16777619u;
    for(size_t i=0;i<CheckAt;++i)h=(h^b[i])*16777619u;
    return h;
}
inline Bytes encode(const State& state,uint32_t base){
    Bytes b{};
    put(b,0,Magic,4);put(b,4,state.anchor.support,4);put(b,8,state.socket,4);
    if(state.placed()){
        const auto p=state.anchor.pose;
        putDouble(b,12,p.floor.x);putDouble(b,20,p.floor.y);putDouble(b,28,p.floor.z);putDouble(b,36,p.yaw);
    }
    put(b,CheckAt,checksum(b,base),4);return b;
}
inline bool decode(const Bytes& bytes,uint32_t base,State& out){
    if(get(bytes,0,4)!=Magic||get(bytes,CheckAt,4)!=checksum(bytes,base))return false;
    State next{{{{getDouble(bytes,12),getDouble(bytes,20),getDouble(bytes,28)},getDouble(bytes,36)},
                 uint32_t(get(bytes,4,4))},uint32_t(get(bytes,8,4))};
    if(!next.valid()||encode(next,base)!=bytes)return false;
    out=next;return true;
}
}
