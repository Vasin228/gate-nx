// Asset-free protocol checks. The chosen values are synthetic test inputs, not map evidence.
#include "GateNXOfficeCareerTransaction.h"
#include "GateNXOfficeCableCore.h"
#include "GateNXOfficeSessionCore.h"
#include "GateNXVIntroDialogue.h"
#include <cstdlib>
#include <iostream>
namespace oc=gatenx::office_continue;
namespace tx=gatenx::career_bridge;
namespace catalog=gatenx::career_catalog;
int main() {
    unsigned checks=0;
    auto expect=[&](bool ok,const char* why){++checks;if(!ok){std::cerr<<why<<'\n';std::exit(1);}};
    expect(!oc::HasLocalOfficeWorld,"public tree must not admit unbound Office data");
    expect(!gatenx::intro_profile::Available,"public tree must not claim prologue bindings");
    expect(!tx::atriumFloor(1,1) && oc::findSocket(1)==nullptr,"no synthetic floor or socket may certify a world");
    expect(catalog::Jobs.size()==2 && catalog::Traits.size()==5,"only implemented and disabled menu rows are exposed");
    expect(!tx::start(false,0,0,[](auto){return true;},[](bool){return true;}),"no start from an unverified career");
    for(unsigned job=1;job<=2;++job)for(unsigned mask=0;mask<=31;++mask){
        unsigned career=0x4a000000u|(job<<5)|mask;
        for(auto rule:{gatenx::gear::WorldRule::LegacyUnknown,gatenx::gear::WorldRule::NightOn,gatenx::gear::WorldRule::NightOff}){
            oc::Snapshot start{},read{}; oc::Bytes record{};
            bool supported=tx::validOfficeWord(career);
            bool started=oc::begin(start,career,rule,17,1.f,2.f,0.f,0.f,0.f);
            expect(started==supported,"world-rule/profile rejected incorrectly");
            if(!started)continue;
            expect(oc::encode(start,7,record) && record.size()==456,"bad local slot size");
            expect(oc::decode(record,read)==oc::Status::Ready && read.base.careerWord()==career,"round-trip lost profile");
            record.back()^=1;expect(oc::decode(record,read)==oc::Status::Corrupt && read.base.generation==7,"corrupt slot adopted");
        }
    }
    gatevintro::DialogueCursor cursor;cursor.sync(1);expect(!cursor.last(3),"page gate skipped");
    expect(!cursor.use(3) && !cursor.use(3) && cursor.use(3),"page gate lost final page");
    expect(!gatevintro::Session{}.complete(),"unconfigured prologue reported completion");
    std::cout<<"PASS public runtime: "<<checks<<" checks; synthetic transport only, no level or game assets\n";
}
