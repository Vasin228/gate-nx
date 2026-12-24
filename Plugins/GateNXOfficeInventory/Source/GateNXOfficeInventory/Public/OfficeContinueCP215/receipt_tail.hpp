#pragma once
#include "office_pipe_second.hpp"
#include "WorkbenchCP215/office_backpack_save.hpp"
namespace office::bench::craft {
namespace receipt_wire {
namespace cw=office::worldclock::wire;
namespace pp=office::progress_save::pipe_wire;
inline constexpr std::uint32_t Magic=0x4b435042u; // BPCK
inline constexpr std::size_t Size=16,CheckAt=12,ExactSize=pp::ExactSize+Size;
using Bytes=std::array<std::uint8_t,Size>;
constexpr bool noSecond(const pp::Bytes& bytes) noexcept{return bytes==pp::Bytes{};}
inline std::uint32_t digest(const cw::Prefix& p,const cw::Bytes& c,const pp::Bytes& s,const Bytes& r) noexcept {
    auto h=cw::crcUpdate(0xffffffffu,p.data(),p.size());
    h=cw::crcUpdate(h,c.data(),c.size());
    h=cw::crcUpdate(h,s.data(),s.size());
    return cw::crcUpdate(h,r.data(),CheckAt)^0xffffffffu;
}
inline bool encode(const cw::Prefix& p,const cw::Bytes& c,const pp::Bytes& s,const Receipt& r,Bytes& out,bool equippedSchema=false) noexcept{
    if(!r.valid()||r.equipped!=equippedSchema)return false;
    Bytes q{};
    cw::put(q,0,Magic,4);
    cw::put(q,4,r.bits(),4);
    cw::put(q,CheckAt,digest(p,c,s,q),4);
    out=q;return true;
}
inline bool decode(const cw::Prefix& p,const cw::Bytes& c,const pp::Bytes& s,const Bytes& q,Receipt& out,bool equippedSchema=false) noexcept{
    const auto bits=cw::get(q,4,4);
    if(cw::get(q,0,4)!=Magic||bits>15||bool(bits&8u)!=equippedSchema||cw::get(q,8,4)||cw::get(q,CheckAt,4)!=digest(p,c,s,q))return false;
    const auto r=Receipt::unpack(std::uint32_t(bits));
    if(!r.valid())return false;
    out=r;return true;
}
}
}
