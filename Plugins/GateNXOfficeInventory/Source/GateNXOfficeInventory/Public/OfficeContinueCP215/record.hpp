#pragma once
#include "progression.hpp"
#include "career_cp150.hpp"
#include "office_janitor_pinned.hpp"
#include "office_progress_save.hpp"
#include "office_bench_save.hpp"
#include "receipt_tail.hpp"
#include "world_rules_196.hpp"
#include <bit>
namespace gatenx::office_wire {
static_assert(std::endian::native == std::endian::little, "CP215 slot prefix requires a little-endian target");
struct Camp {
    uint32_t food=76,water=68,rations=2,bottles=2;
    uint32_t fedTicks=0,wetTicks=0,damageTicks=0;
    uint32_t module[6]{},wait[6]{};
    static constexpr int Cost[4]={0,1,2,2};
    static constexpr const char* Names[4]={"Empty","Barricade","Purifier","Planter"};
    int parts() const {
        int n=8;
        for(auto kind:module)n-=Cost[kind];
        return n;
    }
    bool valid() const {
        if(food>100||water>100||rations>4||bottles>4||fedTicks>=600||wetTicks>=400||damageTicks>=300)return false;
        for(int i=0;i<6;i++)if(module[i]>3||wait[i]>4500||(module[i]<2&&wait[i]))return false;
        return parts()>=0;
    }
};
struct Progress {
    uint32_t taken=0,kit=0,hp=65;
    bool valid() const {
        return taken<=7 && kit<=3 && (!kit||taken==7) && hp>=1 && hp<=100;
    }
    bool visible(int i) const {return i==3?kit>=2:!(taken&(1u<<i));}
    bool has(int i) const {return !kit && (taken&(1u<<i));}
};
struct SlotRecord {
    static constexpr uint32_t LegacySchema=3,VentSchema=4,AnnexSchema=5,ResourceSchema=6,PipeSchema=7,BenchSchema=8,ClockSchema=9,SecondPipeSchema=10,BackpackSchema=11,CareerOfficeSchema=12,WorldRulesSchema=13,OfficeEquippedSchema=14,CurrentSchema=OfficeEquippedSchema;
    uint32_t magic=0x38534241,schemaVersion=3,contentVersion=prog::ContentVersion,generation=0;
    uint32_t mapId=prog::Map_Facility_Office1,preset=0,door=0;
    Progress progress{};
    float x=0,y=0,z=0,yaw=0,pitch=0;
    struct Enemy {float x,y;uint32_t hp;} bots[2]{};
    Camp camp{};
    uint32_t trackedQuest=0;
    uint32_t headerPad=0;
    prog::SaveState progression{};
    uint32_t reserved=0;
    uint32_t checksum=0;
    uint32_t hash() const {
        const auto* bytes=reinterpret_cast<const unsigned char*>(this);
        uint32_t h=2166136261u;
        for(size_t i=0;i<offsetof(SlotRecord,checksum);i++) h=(h^bytes[i])*16777619u;
        return h;
    }
    bool headerKnown() const {
        return magic==0x38534241 &&
            ((schemaVersion==LegacySchema&&(contentVersion==1||contentVersion==prog::ContentVersion))||
             (extended()&&contentVersion==prog::ContentVersion));
    }
    bool resourceStatePresent()const{return schemaVersion==ResourceSchema||pipeStatePresent();}
    // v14 retains the exact v13 prefix and chunk sizes, but owns bit 3 of BPCK.
    bool equippedSchema()const{return schemaVersion==OfficeEquippedSchema;}
    bool worldRulesPresent()const{return schemaVersion==WorldRulesSchema||equippedSchema();}
    bool careerStatePresent()const{return schemaVersion==CareerOfficeSchema||worldRulesPresent();}
    uint32_t careerWord()const{
        return worldRulesPresent()?office::worldrules::wire::careerWord(headerPad):headerPad;
    }
    office::worldrules::Selection worldRule()const{
        return worldRulesPresent()?office::worldrules::wire::choice(headerPad):office::worldrules::Selection::Legacy;
    }
    bool recipeStatePresent()const{return schemaVersion==BackpackSchema||careerStatePresent();}
    bool extraPipePresent()const{return schemaVersion==SecondPipeSchema||recipeStatePresent();}
    bool clockStatePresent()const{return schemaVersion==ClockSchema||extraPipePresent();}
    bool benchStatePresent()const{return schemaVersion==BenchSchema||clockStatePresent();}
    bool pipeStatePresent()const{return schemaVersion==PipeSchema||benchStatePresent();}
    office::progress_save::PipeState pipeState()const{return office::progress_save::PipeState::read(pipeStatePresent()?reserved:0u);}
    bool annex()const{return schemaVersion==AnnexSchema||(resourceStatePresent()&&progressState().annex());}
    bool extended()const{return schemaVersion==VentSchema||schemaVersion==AnnexSchema||resourceStatePresent();}
    bool positionAllowed()const{
#if __has_include("OfficeRecordRange.private.inl")
#include "OfficeRecordRange.private.inl"
#else
        return std::abs(x)<=1024.f&&validY()&&std::abs(z)<=1024.f;
#endif
    }
    bool validY()const{
#if __has_include("OfficeRecordY.private.inl")
#include "OfficeRecordY.private.inl"
#else
        return !annex()&&std::abs(y)<=1024.f;
#endif

    }
    office::progress_save::State progressState()const{return {resourceStatePresent()?(pipeStatePresent()?reserved&office::progress_save::State::Known:reserved):0u};}
    office::vent::SaveState ventState()const{
        return resourceStatePresent()?progressState().ventState():office::vent::SaveState{extended()?reserved:0u};
    }
    bool paidRecipe(const office::bench::craft::Receipt& receipt,unsigned secondTaken) const {
        const auto initial=pipeState();
        const auto cloth=progressState().workshop();
        const unsigned total=(initial.harvested?initial.metal:0u)+secondTaken;
        return receipt.paid((cloth.picks&office::progress_save::State::ClothPick)!=0,cloth.bandage,initial.bench,total);
    }
    bool valid(unsigned knownExtraMetal=0) const {
        for(auto b:bots) if(!(b.hp<=90 && b.x>=12 && b.x<32 && b.y>=-10 && b.y<10)) return false;
        prog::State probe;
        return headerKnown() && (extraPipePresent()||!knownExtraMetal) && generation && (careerStatePresent()?career::Session::officeWord(careerWord()):!headerPad) && checksum==hash() && camp.valid() &&
            (extended()?(mapId==prog::Map_Facility_Office1&&ventState().valid()):!reserved) &&
            (!resourceStatePresent()||progressState().valid()) && (!pipeStatePresent()||pipeState().valid(progressState(),knownExtraMetal)) &&
            progress.valid() && preset<=3 && door<=1 && positionAllowed() && std::abs(yaw)<=360 && std::abs(pitch)<=88 &&
            probe.validateSave(progression,trackedQuest,mapId);
    }
};
static_assert(sizeof(SlotRecord)==360);
static_assert(sizeof(SlotRecord)+office::bench::save::Size==office::worldclock::wire::PrefixSize);
static_assert(office::worldclock::wire::ExactSize==424);
static_assert(office::progress_save::pipe_wire::ExactSize==440);
static_assert(office::bench::craft::receipt_wire::ExactSize==456);
static_assert(offsetof(SlotRecord,progression)==168 && offsetof(SlotRecord,reserved)==352 &&
              offsetof(SlotRecord,checksum)==356);

}
