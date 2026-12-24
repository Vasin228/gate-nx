#include "GateNXOfficeWorkbenchCore.h"
#include <iostream>
#include <stdexcept>
#include <string>
namespace g=gatenx::gear; namespace w=gatenx::craft; namespace c=office::cells209; namespace cp=office::bench::craft;
using R=w::Result; using T=c::Item;
static unsigned checks=0,groups=0,scenarios=0;
#define Q(x) do{++checks;if(!(x))throw std::runtime_error(std::string("line ")+std::to_string(__LINE__)+": " #x);}while(false)
void passed(const char* x){++groups;std::cout<<"PASS "<<x<<"\n";}
struct Setup {
    g::Inventory inv; w::Session session;
    w::Context world{true,false,w::Link::LinkedDay,true,true};
    w::ExtraCloth extra{true,false};
    g::Counts numbers()const{g::Counts b{};for(size_t i=0;i<b.size();++i)b[i]=static_cast<int>(inv.count(static_cast<T>(i)));return b;}
    bool stock(unsigned cloth=2,unsigned pipe=1,unsigned pack=0,bool worn=false) {
        g::Counts n{};n[c::index(T::Tape)]=5;n[c::index(T::Cloth)]=static_cast<int>(cloth);
        n[c::index(T::Pipe)]=static_cast<int>(pipe);n[c::index(T::Pack)]=static_cast<int>(pack);
        return inv.sync(n,worn,g::WorldRule::NightOff);
    }
    R open(){return session.enter(inv,world);}
    R press(bool confirm=true,bool cancel=false,bool held=false,bool edge=false){return session.input(inv,world,extra,cancel,held,edge,confirm);}
};
int main() try {
    Setup f; Q(f.open()==R::Unavailable);Q(f.stock());
    auto before=f.numbers();
    Q(f.open()==R::Opened);Q(f.press(false)==R::Ready);Q(f.numbers()==before);
    Q(f.press()==R::Crafted);auto after=f.numbers();auto expect=before;
    expect[c::index(T::Cloth)]-=2;expect[c::index(T::Pipe)]-=1;expect[c::index(T::Pack)]++;
    Q(after==expect && !f.inv.view().worn && f.inv.view().size==12 && f.session.open());
    Q(f.press()==R::AlreadyMade && f.numbers()==after);
    Q(f.inv.toggle(true,false,f.session.open())==c::Gear::Unavailable);
    Q(f.press(true,true)==R::Cancelled && f.numbers()==after);
    Q(f.inv.toggle(true,false,f.session.open())==c::Gear::Equipped && f.inv.view().size==15);
    Q(f.inv.count(T::Pack)==1 && f.inv.count(T::Tape)==5);
    passed("exact 2 Cloth + 1 Pipe -> 1 unequipped Pack, no repeat, and v2 equip 12 -> 15");
    for(auto x:{std::pair{0u,1u},std::pair{1u,1u},std::pair{2u,0u}}){
        Setup s;Q(s.stock(x.first,x.second));s.extra={x.first>0,false};Q(s.open()==R::Opened);
        auto b=s.numbers();Q(s.press()==R::NeedMaterials);Q(s.numbers()==b);
    }
    passed("insufficient cloth/pipe leaves every prior count intact");
    for(unsigned i=0;i<6;i++) {
        Setup s;Q(s.stock());Q(s.open()==R::Opened);auto b=s.numbers(); R exp=R::Unavailable;
        switch(i){case 0:s.world.targetPlacedBench=false;exp=R::NeedBench;break;case 1:s.world.carryingPowerCable=true;exp=R::Unpowered;break;
        case 2:s.world.power=w::Link::LinkedUnknown;exp=R::PowerUnknown;break;case 3:s.world.routeStillValid=false;exp=R::Unpowered;break;
        case 4:s.world.power=w::Link::Unpowered;exp=R::Unpowered;break;case 5:s.world.recipeResourcesReady=false;break;}
        Q(s.press()==exp && !s.session.open() && s.numbers()==b);Q(s.open()==exp);
    }
    {Setup s;Q(s.stock());s.world.power=w::Link::LinkedNight;Q(s.open()==R::Opened && s.press()==R::Crafted);}
    passed("unplaced target, carried cable, missing/unknown/lost power and lost resource context refuse; linked night works");
    for(bool held:{false,true}){
        Setup s;Q(s.stock());Q(s.open()==R::Opened);auto b=s.numbers();
        Q(s.press(true,false,held,true)==R::Cancelled && s.numbers()==b && !s.session.open());
        if(held)Q(s.press(true,false,true,false)==R::HeldCancelConsumed && s.numbers()==b);
        Q(s.press(false)==R::Closed);Q(s.press(true,false,true,true)==R::ReturnToTitleRequested);
        Q(s.numbers()==b);
    }
    { Setup s;Q(s.stock());Q(s.open()==R::Opened);auto b=s.numbers();s.world.routeStillValid=false;
      Q(s.press(true,true)==R::Cancelled && s.numbers()==b); }
    passed("same-frame Escape tap or hold and modal cancel win over confirm; held Escape cannot leak into title action");
    { Setup s;g::Counts b{};b[c::index(T::Tape)]=10*64;b[c::index(T::Cloth)]=3;b[c::index(T::Pipe)]=2;
      Q(s.inv.sync(b,false,g::WorldRule::NightOff));Q(s.inv.view().used==12);Q(s.open()==R::Opened);
      Q(s.press()==R::NoRoom && s.session.open() && s.numbers()==b);
      b[c::index(T::Cloth)]=2;Q(s.inv.sync(b,false,g::WorldRule::NightOff));Q(s.inv.view().used==12);
      Q(s.press()==R::Crafted && s.inv.view().used==12);
      Q(s.inv.count(T::Tape)==640 && s.inv.count(T::Cloth)==0 && s.inv.count(T::Pipe)==1 && s.inv.count(T::Pack)==1);
    }
    passed("full grid rejects only if final net transaction does not fit; consumed stack may free the required cell");
    for(auto history:{w::ExtraCloth{false,false},w::ExtraCloth{true,true},w::ExtraCloth{false,true}}){
        Setup s;Q(s.stock());s.extra=history;Q(s.open()==R::Opened);
        auto b=s.numbers();Q(s.press()==R::Unavailable && s.numbers()==b);
    }
    {Setup s;Q(s.stock(0,0));s.extra={true,false};Q(s.open()==R::Opened);auto b=s.numbers();Q(s.press()==R::Unavailable && s.numbers()==b);}
    {Setup s;Q(s.stock(0,0,1,true));Q(s.open()==R::Opened);auto b=s.numbers();Q(s.press()==R::AlreadyMade && s.numbers()==b && s.inv.view().worn);}
    passed("inconsistent old extra-cloth history fails closed; restored existing pack is never minted twice");
    for(unsigned cloth=1;cloth<=5;++cloth)for(unsigned pipe=0;pipe<=4;++pipe)for(unsigned filler=0;filler<=12;++filler)
    for(bool confirm:{false,true})for(bool cancel:{false,true}){
        Setup s;g::Counts b{};b[c::index(T::Cloth)]=cloth;b[c::index(T::Pipe)]=pipe;b[c::index(T::Tape)]=filler*64;
        if(!s.inv.sync(b,false,g::WorldRule::NightOn))continue;
        ++scenarios;Q(s.open()==R::Opened);
        c::Holdings h{};for(size_t i=0;i<b.size();++i)h.units[i]=static_cast<unsigned>(b[i]);
        cp::Panel original;Q(original.takeExtra());Q(original.enter(cp::Gate::Ready)==cp::Result::Opened);
        const cp::Inputs base{cloth-1,pipe};const auto flow=std::array{c::Delta{T::Cloth,-2},c::Delta{T::Pipe,-1},c::Delta{T::Pack,1}};
        R expected;
        if(cancel)expected=R::Cancelled;
        else if(!confirm) expected=R::Ready;
        else if(original.eligibility(cp::Gate::Ready,base)==cp::Result::Ready && !c::fits(h,flow))expected=R::NoRoom;
        else expected=w::map(original.craft(true,cp::Gate::Ready,base));
        Q(s.press(confirm,cancel)==expected);auto net=original.available(base);
        auto desired=b;desired[c::index(T::Cloth)]=net.cloth;desired[c::index(T::Pipe)]=net.metalPipe;desired[c::index(T::Pack)]=static_cast<int>(original.backpack());
        Q(s.numbers()==desired);
    }
    Q(scenarios>=800);
    passed("differential CP215 panel + fit oracle over independently rebuilt material ledgers and simultaneous input edges");
    std::cout<<"PASS groups="<<groups<<" differential_scenarios="<<scenarios<<" assertions="<<checks<<"\n";return 0;
} catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
