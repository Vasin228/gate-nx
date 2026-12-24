#pragma once
#include <array>
#include <bit>
#include <cerrno>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <limits>
#include <initializer_list>
#include <span>

namespace gate_nx::office_doors {
struct Door {
    std::uint32_t actor,mesh;
    float x,y,z,cx,cy,cz,inward,outward,frontX,frontY,backX,backY;
    bool oneWay;
    std::uint32_t linked;
    bool replacesStatic;
};
struct ServiceFloor {std::uint32_t component;float x,y,z;};
struct Trigger {double x,y,z,hx,hy,hz,yaw;};
struct Binding {std::uint32_t actor,button;Trigger volume;};
static_assert(sizeof(float)==4&&std::numeric_limits<float>::is_iec559&&
              std::numeric_limits<float>::radix==2&&std::numeric_limits<float>::digits==24);
static_assert(sizeof(double)==8&&std::numeric_limits<double>::is_iec559&&
              std::numeric_limits<double>::radix==2&&std::numeric_limits<double>::digits==53);

inline constexpr char FileName[]="data/office_doors.gndr";
inline constexpr std::uint16_t Version=1,HeaderBytes=40,DoorBytes=64,FloorBytes=16,TriggerBytes=64;
inline constexpr std::size_t DoorCount=11,FloorCount=4;
inline constexpr std::size_t FloorOff=DoorCount*DoorBytes,TriggerOff=FloorOff+FloorCount*FloorBytes;
inline constexpr std::size_t PayloadBytes=TriggerOff+TriggerBytes, FileBytes=HeaderBytes+PayloadBytes;
inline constexpr std::uint32_t LayoutTag=0x4431464fu,MaxId=0x00ffffffu; // OF1D
inline constexpr std::uint32_t OneWayFlag=1u,ReplacesFlag=2u;
enum class Status {Missing, Ready, WrongMap, IO, BadSize, BadHeader, BadCRC, WrongSource, BadId, BadValue, BadTopology};
inline constexpr const char* statusName(Status s) noexcept {
    switch(s){
        case Status::Missing:return "MISSING";
        case Status::Ready:return "READY";
        case Status::WrongMap:return "WRONG_MAP";
        case Status::IO:return "IO";
        case Status::BadSize:return "BAD_SIZE";
        case Status::BadHeader:return "BAD_HEADER";
        case Status::BadCRC:return "BAD_CRC";
        case Status::WrongSource:return "WRONG_SOURCE";
        case Status::BadId:return "BAD_ID";
        case Status::BadValue:return "BAD_VALUE";
        case Status::BadTopology:return "BAD_TOPOLOGY";
    }
    return "UNKNOWN";
}
inline constexpr std::uint32_t u32(const std::uint8_t* p) noexcept {
    return std::uint32_t(p[0])|(std::uint32_t(p[1])<<8)|(std::uint32_t(p[2])<<16)|(std::uint32_t(p[3])<<24);
}
inline constexpr std::uint16_t u16(const std::uint8_t* p) noexcept {
    return std::uint16_t(std::uint32_t(p[0])|(std::uint32_t(p[1])<<8));
}
inline constexpr std::uint64_t u64(const std::uint8_t* p) noexcept {
    return std::uint64_t(u32(p))|(std::uint64_t(u32(p+4))<<32);
}
inline float f32(const std::uint8_t* p) noexcept{return std::bit_cast<float>(u32(p));}
inline double f64(const std::uint8_t* p) noexcept{return std::bit_cast<double>(u64(p));}
// Corruption check plus a build pin. CRC-32 is not an authenticity guarantee.
inline constexpr std::uint32_t crc32(const std::uint8_t* p,std::size_t n) noexcept {
    std::uint32_t h=0xffffffffu;
    for(std::size_t i=0;i<n;++i){
        h^=p[i];
        for(unsigned j=0;j<8;++j)h=(h>>1)^(h&1u?0xEDB88320u:0u);
    }
    return ~h;
}
inline constexpr bool validId(std::uint32_t v) noexcept{return v&&v<=MaxId;}
inline bool finiteBound(double x,double limit) noexcept{return std::isfinite(x)&&std::abs(x)<=limit;}
inline bool sane(const Door& d) noexcept {
    for(float a:{d.x,d.y,d.z,d.cx,d.cy,d.cz,d.frontX,d.frontY,d.backX,d.backY})
        if(!finiteBound(a,512.))return false;
    if(!finiteBound(d.inward,180.)||!finiteBound(d.outward,180.)||d.inward*d.outward>=0.f)return false;
    const auto hinge=std::hypot(double(d.cx)-d.x,double(d.cy)-d.y);
    if(!(hinge>.02)||hinge>6.)return false;
    const auto side=std::hypot(double(d.frontX)-d.backX,double(d.frontY)-d.backY);
    return !d.oneWay||side>.0001;
}
inline bool sane(const Trigger& b) noexcept {
    return finiteBound(b.x,512.)&&finiteBound(b.y,512.)&&finiteBound(b.z,512.)&&
           finiteBound(b.hx,64.)&&finiteBound(b.hy,64.)&&finiteBound(b.hz,64.)&&
           b.hx>0.&&b.hy>0.&&b.hz>0.&&finiteBound(b.yaw,360.);
}

class Bundle {
    const std::uint32_t expectedBodyCrc;
    std::array<Door,DoorCount> doorRows{};
    std::array<ServiceFloor,FloorCount> floorRows{};
    Binding edges{};
    Status current=Status::Missing;
    Status clear(Status s) noexcept {doorRows={};floorRows={};edges={};return current=s;}
public:
    explicit constexpr Bundle(std::uint32_t sourceCrc) noexcept:expectedBodyCrc(sourceCrc){}
    Status status() const noexcept{return current;}
    bool ready()const noexcept{return current==Status::Ready;}
    std::span<const Door> doors()const noexcept{return ready()?std::span<const Door>(doorRows):std::span<const Door>{};}
    std::span<const ServiceFloor> floors()const noexcept{return ready()?std::span<const ServiceFloor>(floorRows):std::span<const ServiceFloor>{};}
    const Binding* binding()const noexcept{return ready()?&edges:nullptr;}

    Status read(const std::uint8_t* raw,std::size_t n) noexcept {
        if(!raw||n!=FileBytes)return clear(Status::BadSize);
        if(std::memcmp(raw,"GNDR",4)||u16(raw+4)!=Version||u16(raw+6)!=HeaderBytes||
           u16(raw+8)!=DoorBytes||u16(raw+10)!=FloorBytes||u16(raw+12)!=TriggerBytes||u16(raw+14)!=0||
           u32(raw+16)!=DoorCount||u32(raw+20)!=FloorCount||u32(raw+24)!=PayloadBytes||
           u32(raw+32)!=LayoutTag||u32(raw+36)!=0)return clear(Status::BadHeader);
        const auto* body=raw+HeaderBytes;
        const auto checksum=crc32(body,PayloadBytes);
        if(checksum!=u32(raw+28))return clear(Status::BadCRC);
        if(checksum!=expectedBodyCrc)return clear(Status::WrongSource);
        std::array<Door,DoorCount> doors{};
        std::array<ServiceFloor,FloorCount> floors{};
        unsigned oneWay=0, linked=0, replacements=0;
        for(std::size_t i=0;i<DoorCount;++i){
            const auto* p=body+i*DoorBytes;
            const auto link=u32(p+56),flags=u32(p+60);
            if(flags&~(OneWayFlag|ReplacesFlag))return clear(Status::BadTopology);
            if(!validId(u32(p))||!validId(u32(p+4))||(link&&!validId(link)))return clear(Status::BadId);
            Door d{u32(p),u32(p+4),f32(p+8),f32(p+12),f32(p+16),f32(p+20),f32(p+24),f32(p+28),
                   f32(p+32),f32(p+36),f32(p+40),f32(p+44),f32(p+48),f32(p+52),
                   bool(flags&OneWayFlag),link,bool(flags&ReplacesFlag)};
            for(std::size_t j=0;j<i;++j)
                if(doors[j].actor==d.actor||doors[j].mesh==d.mesh)return clear(Status::BadId);
            if(!sane(d))return clear(Status::BadValue);
            if((d.linked&&(!d.oneWay||d.linked==d.actor))||(d.replacesStatic&&d.linked))return clear(Status::BadTopology);
            oneWay+=d.oneWay;linked+=d.linked!=0;replacements+=d.replacesStatic;
            doors[i]=d;
        }
        if(oneWay!=3||linked!=2||replacements!=1)return clear(Status::BadTopology);
        for(const auto& d:doors)if(d.linked){
            bool reciprocal=false;
            for(const auto& partner:doors)
                if(partner.actor==d.linked&&partner.linked==d.actor&&partner.oneWay)reciprocal=true;
            if(!reciprocal)return clear(Status::BadTopology);
        }
        for(std::size_t i=0;i<FloorCount;++i){
            const auto* p=body+FloorOff+i*FloorBytes;
            ServiceFloor f{u32(p),f32(p+4),f32(p+8),f32(p+12)};
            if(!validId(f.component))return clear(Status::BadId);
            for(const auto& d:doors)if(d.mesh==f.component)return clear(Status::BadId);
            for(std::size_t j=0;j<i;++j)if(floors[j].component==f.component)return clear(Status::BadId);
            if(!finiteBound(f.x,512.)||!finiteBound(f.y,512.)||!finiteBound(f.z,512.))return clear(Status::BadValue);
            floors[i]=f;
        }
        const auto* p=body+TriggerOff;
        Binding v{u32(p),u32(p+4),{f64(p+8),f64(p+16),f64(p+24),f64(p+32),f64(p+40),f64(p+48),f64(p+56)}};
        if(!validId(v.actor)||!validId(v.button)||v.actor==v.button)return clear(Status::BadId);
        for(const auto& d:doors)if(d.actor==v.actor||d.actor==v.button)return clear(Status::BadId);
        if(!sane(v.volume))return clear(Status::BadValue);
        doorRows=doors;floorRows=floors;edges=v;
        return current=Status::Ready;
    }

    Status loadFile(bool isVerifiedOffice1,const char* path=FileName) noexcept {
        if(!isVerifiedOffice1)return clear(Status::WrongMap);
        if(!path||!*path)return clear(Status::IO);
        errno=0;auto f=std::fopen(path,"rb");
        if(!f)return clear(errno==ENOENT?Status::Missing:Status::IO);
        std::array<std::uint8_t,FileBytes+1> raw{};
        const auto n=std::fread(raw.data(),1,raw.size(),f);
        const bool ok=!std::ferror(f);
        const bool closed=std::fclose(f)==0;
        return ok&&closed?read(raw.data(),n):clear(Status::IO);
    }
};

inline bool officeEntry(const Bundle& map,bool prepared,bool attached) noexcept {
    return prepared&&attached&&map.ready();
}
inline bool authoredButton(const Bundle& map,bool attached,std::uint32_t button,bool activated) noexcept {
    const auto* event=map.binding();
    return attached&&activated&&event&&event->button==button;
}
inline bool legalSide(const Bundle& map,bool attached,std::size_t k,bool unlocked,double x,double y) noexcept {
    const auto doors=map.doors();
    if(!attached||k>=doors.size())return false;
    const auto& d=doors[k];
    if(!d.oneWay||unlocked)return true;
    const auto fx=x-d.frontX,fy=y-d.frontY,bx=x-d.backX,by=y-d.backY;
    return fx*fx+fy*fy+1.e-7<bx*bx+by*by;
}
} // namespace gate_nx::office_doors
