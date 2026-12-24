// Runtime menu entries. This is not a copy of the complete game catalog.
#pragma once
#include <array>
#include <string_view>
namespace gatenx::career_catalog {
enum class Availability { ReferenceOnly, OfficePlayable, NoOfficeMelee, TestOnly };
struct Job { const char* id; const char* label; int row, points; bool hasPoints, hasOriginalStart, originalStart; int officeSlot; };
struct Trait { const char* id; const char* label; int row, points; bool hasPoints; const char* opposite; const char* stat; int rawModifier; bool hasModifier; int officeSlot; Availability availability; };
// Only rows implemented by the public menu are described here.
inline constexpr std::array<Job,2> Jobs{{
    {"NoPhD","Lab Assistant",-1,10,true,false,false,0},
    {"PhD_Intern","Summer Intern",-1,12,true,false,false,1},
}};
inline constexpr std::array<Trait,5> Traits{{
    {"Trait_LightEater","Light Eater",-1,3,true,"Trait_HeartyAppetite","",-20,true,0,Availability::OfficePlayable},
    {"Trait_Moist","Naturally Moist",-1,4,true,"Trait_Dry","",-20,true,1,Availability::OfficePlayable},
    {"Trait_SelfDefense","Self Defense",-1,5,true,"","",0,false,2,Availability::NoOfficeMelee},
    {"Trait_HeartyAppetite","Hearty Appetite",-1,-3,true,"Trait_LightEater","",60,true,3,Availability::OfficePlayable},
    {"Trait_Dry","Dry Skin",-1,-3,true,"Trait_Moist","",20,true,4,Availability::OfficePlayable},
}};
constexpr const Job* findJob(std::string_view id) { for(const auto& j : Jobs) if(j.id==id) return &j; return nullptr; }
constexpr const Trait* findTrait(std::string_view id) { for(const auto& t : Traits) if(t.id==id) return &t; return nullptr; }
}
