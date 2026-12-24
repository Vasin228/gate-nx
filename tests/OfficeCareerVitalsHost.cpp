#include "GateNXOfficeVitalsCore.h"
#include "GateNXOfficeSlotFiles.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <random>
namespace v=gatenx::office_vitals;
namespace oc=gatenx::office_continue;
using Rule=gatenx::gear::WorldRule;
using Action=v::Action;
unsigned assertions{};
#define Q(x) do { ++assertions; if(!(x)){std::cerr<<"FAIL line "<<__LINE__<<": "<<#x<<"\n";std::exit(1);} } while(0)
auto accept=[](uint32_t){return true;};
oc::Snapshot fresh(uint32_t w,Rule rule=Rule::NightOn){oc::Snapshot n;Q(oc::begin(n,w,rule,2345,1.f,2.f,0.f,0.f,0.f));return n;}
v::View read(const oc::Snapshot& n){v::View a;Q(v::view(n,a));return a;}
bool go(oc::Snapshot& s,unsigned n,bool sprint){v::View out;return v::change(s,Action::Ticks,n,sprint,s.base.careerStatePresent()?s.base.careerWord():0u,out,accept);}
bool stock(oc::Snapshot& s,bool drink){v::View out;return v::change(s,drink?Action::Drink:Action::Eat,0,false,s.base.careerStatePresent()?s.base.careerWord():0u,out,accept);}
void rules(){
    auto s=fresh(0x4a000031u); // Lab + Light Eater + Dry Skin.
    const auto init=read(s);Q(init.food==76&&init.water==68&&init.rations==2&&init.bottles==2&&init.hp==65);
    v::Clock c;for(int f=0;f<300;++f)Q(c.frame(.1,false,[&](unsigned n){return go(s,n,false);}));
    auto a=read(s);Q(a.food==72&&a.water==59&&a.hp==65&&a.foodTicks==0&&a.waterTicks==0);
    Q(stock(s,true)&&read(s).water==99&&read(s).bottles==1);Q(stock(s,false)&&read(s).food==100&&read(s).rations==1);
    Q(!stock(s,false)&&read(s).rations==1);Q(stock(s,true)&&read(s).water==100&&read(s).bottles==0);
    s.base.camp.water=55;Q(!stock(s,true)&&read(s).water==55);
    auto before=s;v::View out{250,250,250};Q(!v::change(s,Action::Ticks,2,true,0,out,accept));Q(out.food==250);
    Q(!v::change(s,Action::Ticks,11,true,s.base.careerWord(),out,accept));
    Q(!v::change(s,Action::Ticks,1,true,s.base.careerWord(),out,[](uint32_t){return false;}));
    Q(std::memcmp(&before.base.camp,&s.base.camp,sizeof(v::Camp))==0&&before.base.headerPad==s.base.headerPad&&before.base.progress.hp==s.base.progress.hp);
    Q(!v::change(s,Action::Eat,1,false,s.base.careerWord(),out,accept));
    Q(!v::change(s,static_cast<Action>(99),0,false,s.base.careerWord(),out,accept));
    const auto rule=s.base.worldRule();Q(go(s,1,false));Q(s.base.worldRule()==rule&&s.base.headerPad!=s.base.careerWord());
    auto legacy=fresh(0x4a000020u,Rule::LegacyUnknown);legacy.base.schemaVersion=oc::Record::BackpackSchema;legacy.base.headerPad=0;
    for(int f=0;f<300;++f)Q(go(legacy,10,false));
    auto l=read(legacy);Q(l.food==71&&l.water==61&&l.waterTicks==200&&!l.careerWord&&legacy.base.headerPad==0);
    for(int condition=0;condition<3;++condition){
        auto n=fresh(0x4a000020u);n.base.camp.food=condition!=1?0:1;n.base.camp.water=condition!=0?0:1;
        n.base.camp.damageTicks=299;n.base.progress.hp=65;Q(go(n,1,false));
        Q(read(n).hp==unsigned(65-(condition==0?3:condition==1?5:8)));
    }
    s.base.camp.food=s.base.camp.water=0;s.base.camp.damageTicks=299;s.base.progress.hp=1;Q(go(s,1,false));Q(!read(s).alive());
    Q(!go(s,1,false)&&!stock(s,false));oc::Bytes invalid;Q(!oc::encode(s,1,invalid));
    v::Clock timer;int hits=0;
    Q(timer.frame(.006,false,[&](unsigned n){hits+=int(n);return true;}));Q(!hits);
    Q(timer.frame(20.,true,[&](unsigned n){hits+=int(n);return true;}));Q(!hits&&std::abs(timer.elapsed-.006)<1e-10);
    Q(!timer.frame(.006,false,[](unsigned){return false;}));Q(std::abs(timer.elapsed-.006)<1e-10);
    Q(timer.frame(.004,false,[&](unsigned n){hits+=int(n);return true;}));Q(hits==1&&std::abs(timer.elapsed)<1e-9);
    Q(timer.frame(100.,false,[&](unsigned n){hits+=int(n);return true;}));Q(hits==11);
    Q(!timer.frame(-1.,false,[](unsigned){return true;})&&!timer.frame(std::numeric_limits<double>::quiet_NaN(),false,[](unsigned){return true;}));
}
void cold(const std::filesystem::path& dir){
    Q(std::filesystem::is_empty(dir));auto s=fresh(0x4a000031u);for(int i=0;i<75;i++)Q(go(s,10,false));
    Q(go(s,1,true));Q(stock(s,true));gatenx::gear::Inventory live;Q(oc::rebuild(s,live));
    oc::SlotFiles writer(dir);Q(oc::save(writer,s,live)==oc::Status::Ready);Q(std::filesystem::file_size(dir/"gate-office.sav0")==456);
    auto copy=oc::choose(oc::SlotFiles(dir).read(0),oc::SlotFiles(dir).read(1));Q(copy.status==oc::Status::Ready);
    Q(copy.state.base.camp.fedTicks==s.base.camp.fedTicks&&copy.state.base.camp.wetTicks==s.base.camp.wetTicks&&copy.state.base.careerWord()==s.base.careerWord());
    for(unsigned i=0;i<2024;++i){
        Q(go(s,1,i%3==0)&&go(copy.state,1,i%3==0));
        Q(std::memcmp(&copy.state.base.camp,&s.base.camp,sizeof(v::Camp))==0&&copy.state.base.progress.hp==s.base.progress.hp&&copy.state.base.headerPad==s.base.headerPad);
    }
    const auto stored=writer.read(0).bytes;s.base.camp.food=s.base.camp.water=0;s.base.camp.damageTicks=299;s.base.progress.hp=1;
    Q(go(s,1,false)&&!read(s).alive());Q(oc::save(writer,s,live)!=oc::Status::Ready);Q(writer.read(0).bytes==stored&&!std::filesystem::exists(dir/"gate-office.sav1"));
}
int main(int argc,char** argv){
    if(argc!=2)return 2;
    rules();cold(std::filesystem::canonical(argv[1]));
    std::cout<<"PASS Office vitals: "<<assertions<<" checks on synthetic state, cold slot recovery and invalid-action preservation. Host, not UE.\n";
}
