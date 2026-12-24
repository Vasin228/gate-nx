// Net and final training sequence, adapted from the project runtime. See docs/STATUS.md for the public verification scope.
namespace intro {
struct NetMaterial { Pickup item; unsigned qty=0; };
struct NetLayout {
    unsigned consumed=0,produced=0,netMesh=0,trappedMesh=0;
    NetMaterial cloth;
    Pickup dummy,roomButton;
    Anchor room,guide;
    UseBox roomBox;
    Door door,roomDoor;
    double lift=0,roomLift=0;
    bool read(Lines* file){
        if(!file)return false;
        NetLayout next{};
        char line[256];
        int n=0,rows=0;
        if(!fgets(line,sizeof line,file)||sscanf(line," INTRO_NET_1 %n",&n)!=0||!Layout::end(line,n))return false;
        while(fgets(line,sizeof line,file)&&++rows<=12){
            char kind[16]{};
            n=0;
            if(sscanf(line,"%15s %n",kind,&n)!=1||!n)return false;
            const auto* rest=line+n;n=0;
            if(!strcmp(kind,"RECIPE")){
                if(next.consumed||sscanf(rest," scrap_cloth %u %u %n",&next.consumed,&next.produced,&n)!=2||
                   !Layout::end(rest,n)||next.consumed!=1||next.produced!=3)return false;
            }else if(!strcmp(kind,"MAT")){
                auto& item=next.cloth.item;
                if(item.p.id||sscanf(rest," scrap_cloth %u %u %lf %lf %lf %lf %u %n",&item.p.id,&item.component,
                  &item.p.x,&item.p.y,&item.p.z,&item.p.radius,&next.cloth.qty,&n)!=7||
                  !Layout::end(rest,n)||!StoryLayout::point(item.p)||item.p.id!=::gatenx::intro_profile::TargetCrate||!item.component||
                  item.component>65535||!next.cloth.qty||next.cloth.qty>9)return false;
            }else if(!strcmp(kind,"DUMMY")){
                auto& item=next.dummy;
                if(item.p.id||sscanf(rest,"%u %u %lf %lf %lf %lf %n",&item.p.id,&item.component,&item.p.x,&item.p.y,
                    &item.p.z,&item.p.radius,&n)!=6||!Layout::end(rest,n)||item.p.id!=::gatenx::intro_profile::TrainingDummy||!StoryLayout::point(item.p)||
                    !item.component||item.component>65535||item.p.radius>1.3)return false;
            }else if(!strcmp(kind,"NET_MESH")){
                if(next.netMesh||sscanf(rest,"%u %n",&next.netMesh,&n)!=1||!Layout::end(rest,n)||
                   !next.netMesh||next.netMesh>65535)return false;
            }else if(!strcmp(kind,"TRAPPED_MESH")){
                if(next.trappedMesh||sscanf(rest,"%u %n",&next.trappedMesh,&n)!=1||!Layout::end(rest,n)||
                   next.trappedMesh!=::gatenx::intro_profile::NetPartA)return false;
            }else if(!strcmp(kind,"GUIDE")){
                auto& a=next.guide;
                if(a.id||sscanf(rest,"%u %lf %lf %lf %lf %n",&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=5||
                   !Layout::end(rest,n)||!StoryLayout::point(a)||a.id!=::gatenx::intro_profile::NetMarker)return false;
            }else if(!strcmp(kind,"NEXT_BOX")){
                auto& b=next.roomBox;
                if(b.p.id||sscanf(rest,"%u %lf %lf %lf %lf %lf %lf %lf %n",&b.p.id,&b.p.x,&b.p.y,&b.p.z,
                   &b.hx,&b.hy,&b.hz,&b.yaw,&n)!=8||!Layout::end(rest,n)||b.p.id!=::gatenx::intro_profile::LastRoom||!Layout::finite(b.p.x,b.p.y,b.p.z)||
                   !(b.hx>.1&&b.hx<=12&&b.hy>.1&&b.hy<=12&&b.hz>.2&&b.hz<=8&&std::abs(b.yaw)<=3600))return false;
                b.p.radius=std::min(5.,std::max(b.hx,b.hy));
            }else if(!strcmp(kind,"NEXT")){
                auto& a=next.room;
                if(a.id||sscanf(rest,"%u %lf %lf %lf %lf %n",&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=5||
                   !Layout::end(rest,n)||!StoryLayout::point(a)||(a.id!=::gatenx::intro_profile::LastRoom&&a.id!=::gatenx::intro_profile::NetMarker))return false;
            }else if(!strcmp(kind,"ROOM_BUTTON")){
                auto& b=next.roomButton;
                if(b.p.id||sscanf(rest,"%u %u %lf %lf %lf %lf %n",&b.p.id,&b.component,&b.p.x,&b.p.y,&b.p.z,
                    &b.p.radius,&n)!=6||!Layout::end(rest,n)||b.p.id!=::gatenx::intro_profile::EndGate||b.component!=::gatenx::intro_profile::RoomMarker||!StoryLayout::point(b.p))return false;
            }else if(!strcmp(kind,"ROOM_SLIDE")){
                auto& d=next.roomDoor;
                if(d.actor||sscanf(rest,"%u %u %lf %lf %lf %lf %lf %n",&d.actor,&d.component,&d.panel.x,&d.panel.y,
                    &d.panel.z,&d.panel.radius,&next.roomLift,&n)!=7||!Layout::end(rest,n)||
                   !(next.roomLift>=1.8&&next.roomLift<=8)||d.actor!=::gatenx::intro_profile::NetAnchor||d.component!=::gatenx::intro_profile::DummyMesh)return false;
                d.panel.id=d.actor;if(!StoryLayout::point(d.panel))return false;
            }else if(!strcmp(kind,"NEXT_SLIDE")){
                auto& d=next.door;
                if(d.actor||sscanf(rest,"%u %u %lf %lf %lf %lf %lf %n",&d.actor,&d.component,&d.panel.x,&d.panel.y,
                    &d.panel.z,&d.panel.radius,&next.lift,&n)!=7||!Layout::end(rest,n)||
                    !(next.lift>=1.8&&next.lift<=8)||d.actor!=::gatenx::intro_profile::NetTarget||d.component!=::gatenx::intro_profile::DummyRoot)return false;
                d.panel.id=d.actor;if(!StoryLayout::point(d.panel))return false;
            }else return false;
        }
        if(ferror(file)||rows>12||!next.consumed||!next.cloth.item.p.id||next.cloth.qty<next.consumed||
           bool(next.dummy.p.id)!=bool(next.netMesh)||bool(next.dummy.p.id)!=bool(next.trappedMesh)||
           (bool(next.room.id)!=bool(next.door.actor))||
           (next.room.id&&!next.dummy.p.id)||((next.guide.id||next.roomBox.p.id||next.roomDoor.actor)&&!next.room.id)||
           bool(next.roomButton.p.id)!=bool(next.roomDoor.actor))return false;
        *this=next;
        return true;
    }
    bool matches(const abfg6::Sector& map)const{
        auto present=[&](unsigned c){size_t n=0;for(auto& i:map.instances)n+=i.componentId==c;return n==1;};
        const unsigned ids[]={cloth.item.component,dummy.component,netMesh,trappedMesh,door.component,roomDoor.component,roomButton.component};
        for(size_t i=0;i<7;++i)if(ids[i]){
            if(!present(ids[i]))return false;
            for(size_t j=0;j<i;++j)if(ids[i]==ids[j])return false;
        }
        return true;
    }
};
enum class NetStage { Inactive, Gather, Aim, Flight, Stomp, Door, ReachNext, Done };
struct NetTraining {
    const NetLayout& data;
    NetStage stage=NetStage::Inactive;
    unsigned cloth=0,nets=0,reserve=0;
    bool tookCloth=false,menu=false,wallMiss=false,netted=false,stomped=false,opened=false,guided=false,roomOpened=false,aidBlocked=false;
    walk::Point position{},velocity{};
    double flight=0;
    static constexpr float throwSpeed=9.0f;
    explicit NetTraining(const NetLayout& d):data(d){}
    static walk::Point point(const Anchor& a){return {float(a.x),float(a.y),float(a.z)};}
    static walk::Point eye(const walk::Player& p){return {float(p.x),float(p.y),float(p.z+p.eyeLevel())};}
    static void show(abfg6::Sector& map,unsigned component,bool visible){
        for(auto& i:map.instances)if(i.componentId==component)i.flags=visible?1:2;
    }
    static void move(abfg6::Sector& map,unsigned component,walk::Point xyz){
        for(auto& i:map.instances)if(i.componentId==component){i.m[3]=xyz.y;i.m[7]=xyz.z;i.m[11]=-xyz.x;}
    }
    static bool reachable(const walk::Player& p,const Pickup& item){
        if(!item.p.id||!Story::canPick(p,item))return false;
        return p.world.rayHit(eye(p),point(item.p),CollisionIdBase+item.component)>.97;
    }
    bool begin(abfg6::Sector& map,bool originalCrateBroken){
        if(!originalCrateBroken||stage!=NetStage::Inactive||!data.matches(map))return false;
        stage=NetStage::Gather;
        show(map,data.cloth.item.component,true);
        show(map,data.netMesh,false);
        show(map,data.trappedMesh,false);
        return true;
    }
    const Anchor* target(const walk::Player& p)const{
        if(stage==NetStage::Gather&&!tookCloth)return &data.cloth.item.p;
        if(stage==NetStage::Aim||stage==NetStage::Stomp)return &data.dummy.p;
        if(stage==NetStage::Door)return &data.door.panel;
        if(stage==NetStage::ReachNext){
            if(data.guide.id&&!guided&&!Flow::near(p,data.guide))return &data.guide;
            if(data.roomDoor.actor&&!roomOpened)return &data.roomButton.p;
            return &data.room;
        }
        return nullptr;
    }
    static double intersect(walk::Point a,walk::Point b,walk::Point c,double radius){
        const double dx=b.x-a.x,dy=b.y-a.y,dz=b.z-a.z,u=a.x-c.x,v=a.y-c.y,w=a.z-c.z;
        const double d=dx*dx+dy*dy+dz*dz;
        if(d<=1e-10)return 2;
        const double dot=u*dx+v*dy+w*dz,ct=u*u+v*v+w*w-radius*radius;
        if(ct<=0)return 0;
        const double disc=dot*dot-d*ct;
        if(disc<0)return 2;
        const double t=(-dot-std::sqrt(disc))/d;
        return t>=0&&t<=1?t:2;
    }
    bool projectile(walk::Player& p,abfg6::Sector& map,double dt){
        if(stage!=NetStage::Flight)return false;
        dt=std::clamp(dt,0.,.075);
        while(dt>1e-6){
            const float step=float(std::min(dt,.0125));
            dt-=step;flight+=step;
            const walk::Point end{position.x+velocity.x*step,position.y+velocity.y*step,
                position.z+velocity.z*step-4.9f*step*step};
            velocity.z-=9.8f*step;
            const double wall=p.world.rayHit(position,end,CollisionIdBase+data.dummy.component);
            const double hit=intersect(position,end,point(data.dummy.p),data.dummy.p.radius);
            if(hit<=1&&hit<wall){
                netted=true;stage=NetStage::Stomp;
                show(map,data.netMesh,false);
                show(map,data.trappedMesh,true);
                return true;
            }
            if(wall<1||flight>1.55){
                wallMiss=wall<1;stage=NetStage::Aim;
                show(map,data.netMesh,false);
                return true;
            }
            position=end;
            move(map,data.netMesh,position);
        }
        return false;
    }
    bool use(walk::Player& p,abfg6::Sector& map,bool a,bool inventory,bool launch,bool cancel){
        if(stage==NetStage::Inactive||stage==NetStage::Flight||stage==NetStage::Done)return false;
        if(menu){
            if(inventory||cancel){menu=false;return true;}
            if(!a)return false;
            if(cloth>=data.consumed+reserve&&nets<3){
                cloth-=data.consumed;
                nets+=data.produced;
                menu=false;stage=data.dummy.p.id?NetStage::Aim:NetStage::Done;
                return true;
            }
            return false;
        }
        if(stage==NetStage::Gather){
            if(inventory){menu=true;return true;}
            if(a&&!tookCloth&&reachable(p,data.cloth.item)){
                tookCloth=true;cloth+=data.cloth.qty;Story::take(p,&map,data.cloth.item);
                return true;
            }
        }else if(stage==NetStage::Aim){
            if(inventory){
                if(nets==0&&cloth<data.consumed+reserve&&tookCloth){
                    // Explicit tutorial restart after all three throws are spent; no save side effects.
                    tookCloth=false;cloth=0;wallMiss=false;
                    show(map,data.cloth.item.component,true);
                    stage=NetStage::Gather;return true;
                }
                menu=true;return true;
            }
            if(launch&&nets){
                const double yaw=p.yaw*walk::Rad,pitch=p.pitch*walk::Rad;
                position=eye(p);
                velocity={float(throwSpeed*std::cos(pitch)*std::cos(yaw)),float(throwSpeed*std::cos(pitch)*std::sin(yaw)),float(throwSpeed*std::sin(pitch))};
                --nets;flight=0;wallMiss=false;stage=NetStage::Flight;
                move(map,data.netMesh,position);show(map,data.netMesh,true);
                return true;
            }
        }else if(stage==NetStage::Stomp&&a&&netted&&!stomped){
            auto stomp=data.dummy;
            stomp.p.radius=std::max(1.05,stomp.p.radius);
            if(!reachable(p,stomp))return false;
            stomped=true;
            Story::take(p,&map,data.dummy);
            show(map,data.trappedMesh,false);
            stage=data.door.actor?NetStage::Door:NetStage::Done;
            return true;
        }else if(stage==NetStage::Door&&a&&stomped&&!aidBlocked&&Flow::near(p,data.door.panel)&&facing(p,data.door.panel)){
            for(auto& i:map.instances)if(i.componentId==data.door.component)i.m[7]+=float(data.lift);
            p.world.enableComponent(CollisionIdBase+data.door.component,false);
            opened=true;stage=NetStage::ReachNext;
            return true;
        }else if(stage==NetStage::ReachNext&&opened){
            if(data.guide.id&&Flow::near(p,data.guide))guided=true;
            if(data.roomDoor.actor&&!roomOpened){
                const auto& d=data.roomDoor;
                if(a&&(!data.guide.id||guided)&&reachable(p,data.roomButton)){
                    for(auto& i:map.instances)if(i.componentId==d.component)i.m[7]+=float(data.roomLift);
                    p.world.enableComponent(CollisionIdBase+d.component,false);
                    roomOpened=true;return true;
                }
            }else if(data.roomBox.p.id?data.roomBox.contains(p):Flow::near(p,data.room)){
                stage=NetStage::Done;return true;
            }
        }
        return false;
    }
};
}

namespace intro {
struct EndLayout {
    enum class Bleed { None, Stomp, Touch };
    Pickup heater,socket,tool,exitButton;
    Anchor place,exitGuide;
    Door gate,exitDoors;
    unsigned rightDoor=0,bleedActor=0,bandageCost=0,bandageYield=0,powerPlug=0;
    double gateLift=0,liftSlide=0;
    Bleed bleed=Bleed::None;
    bool read(Lines* file){
        if(!file)return false;
        EndLayout e;
        char line[256];
        int n=0,rows=0;
        if(!fgets(line,sizeof line,file)||sscanf(line," INTRO_END_1 %n",&n)!=0||!Layout::end(line,n))return false;
        while(fgets(line,sizeof line,file)&&++rows<=18){
            char kind[20]{};
            n=0;
            if(sscanf(line,"%19s %n",kind,&n)!=1||!n)return false;
            const auto* rest=line+n;n=0;
            auto readPickup=[&](Pickup& p,unsigned actor,unsigned component){
                return !p.p.id&&sscanf(rest,"%u %u %lf %lf %lf %lf %n",&p.p.id,&p.component,&p.p.x,&p.p.y,&p.p.z,&p.p.radius,&n)==6&&
                    Layout::end(rest,n)&&p.p.id==actor&&p.component&&p.component<=65535&&
                    (!component||p.component==component)&&StoryLayout::point(p.p);
            };
            auto readAnchor=[&](Anchor& p,unsigned id){
                return !p.id&&sscanf(rest,"%u %lf %lf %lf %lf %n",&p.id,&p.x,&p.y,&p.z,&p.radius,&n)==5&&
                    Layout::end(rest,n)&&p.id==id&&StoryLayout::point(p);
            };
            if(!strcmp(kind,"HEATER")){if(!readPickup(e.heater,::gatenx::intro_profile::Heater,::gatenx::intro_profile::HeaterMesh))return false;}
            else if(!strcmp(kind,"SOCKET")){if(!readPickup(e.socket,::gatenx::intro_profile::EndOutlet,::gatenx::intro_profile::OutletMesh))return false;}
            else if(!strcmp(kind,"TOOL")){if(!readPickup(e.tool,::gatenx::intro_profile::LowerMarker,0))return false;}
            else if(!strcmp(kind,"PLACEMENT")){if(!readAnchor(e.place,::gatenx::intro_profile::NetGate))return false;}
            else if(!strcmp(kind,"EXIT_GUIDE")){if(!readAnchor(e.exitGuide,::gatenx::intro_profile::NetBox))return false;}
            else if(!strcmp(kind,"EXIT_BUTTON")){if(!readPickup(e.exitButton,::gatenx::intro_profile::EndButton,0))return false;}
            else if(!strcmp(kind,"POWER_PLUG")){
                if(e.powerPlug||sscanf(rest,"%u %n",&e.powerPlug,&n)!=1||!Layout::end(rest,n)||e.powerPlug!=::gatenx::intro_profile::NetPartB)return false;
            }else if(!strcmp(kind,"BLEED_STOMP")||!strcmp(kind,"BLEED_TOUCH")){
                if(e.bleedActor||sscanf(rest,"%u %n",&e.bleedActor,&n)!=1||!Layout::end(rest,n)||e.bleedActor!=::gatenx::intro_profile::TrainingDummy)return false;
                e.bleed=!strcmp(kind,"BLEED_STOMP")?Bleed::Stomp:Bleed::Touch;
            }else if(!strcmp(kind,"BANDAGE")){
                if(e.bandageCost||sscanf(rest," scrap_cloth %u %u %n",&e.bandageCost,&e.bandageYield,&n)!=2||
                   !Layout::end(rest,n)||e.bandageCost!=1||e.bandageYield!=1)return false;
            }else if(!strcmp(kind,"GATE")){
                auto& d=e.gate;
                if(d.actor||sscanf(rest,"%u %u %lf %lf %lf %lf %lf %n",&d.actor,&d.component,&d.panel.x,&d.panel.y,
                    &d.panel.z,&d.panel.radius,&e.gateLift,&n)!=7||!Layout::end(rest,n)||
                   d.actor!=::gatenx::intro_profile::NetTrigger||d.component!=::gatenx::intro_profile::DummyJoint||!(e.gateLift>=1.8&&e.gateLift<=5))return false;
                d.panel.id=d.actor;if(!StoryLayout::point(d.panel))return false;
            }else if(!strcmp(kind,"EXIT_DOORS")){
                auto& d=e.exitDoors;
                if(d.actor||sscanf(rest,"%u %u %u %lf %lf %lf %lf %lf %n",&d.actor,&d.component,&e.rightDoor,&d.panel.x,
                    &d.panel.y,&d.panel.z,&d.panel.radius,&e.liftSlide,&n)!=8||!Layout::end(rest,n)||
                   d.actor!=::gatenx::intro_profile::PowerPart||d.component!=::gatenx::intro_profile::HeaterPart||e.rightDoor!=::gatenx::intro_profile::HeaterPlug||!(e.liftSlide>=.65&&e.liftSlide<=5))return false;
                d.panel.id=d.actor;if(!StoryLayout::point(d.panel))return false;
            }else return false;
        }
        if(ferror(file)||rows>18||!e.heater.p.id||!e.socket.p.id||!e.place.id||!e.bandageCost||e.bleed!=Bleed::Stomp||!e.gate.actor||
           !e.exitDoors.actor||!e.exitGuide.id||!e.exitButton.p.id||
           std::hypot(e.socket.p.x-e.place.x,e.socket.p.y-e.place.y)>2.0)return false;
        *this=e;return true;
    }
    bool matches(const abfg6::Sector& map)const{
        const unsigned needed[]={heater.component,socket.component,tool.component,powerPlug,gate.component,
            exitDoors.component,rightDoor,exitButton.component};
        for(size_t j=0;j<8;++j)if(needed[j]){
            size_t n=0;
            for(const auto& item:map.instances)n+=item.componentId==needed[j];
            if(n!=1)return false;
            for(size_t k=0;k<j;++k)if(needed[k]==needed[j])return false;
        }
        return true;
    }
};
struct FirstAid {
    const EndLayout& d;
    bool wounded=false,bleeding=false,treated=false,menu=false,brief=false;
    unsigned bandages=0;
    double health=100;
    explicit FirstAid(const EndLayout& cfg):d(cfg){}
    void injury(unsigned actor){
        if(!wounded&&actor&&actor==d.bleedActor&&d.bleed!=EndLayout::Bleed::None){
            wounded=bleeding=brief=true;
            health=95;
        }
    }
    void afterStomp(NetTraining& net){
        if(net.stomped){injury(net.data.dummy.p.id);net.aidBlocked=bleeding;}
    }
    void advance(double dt){
        if(bleeding)health=std::max(1.,health-std::clamp(dt,0.,.075)*1.5);
    }
    bool use(NetTraining& net,bool a,bool y,bool b){
        const bool changed=use(net.cloth,a,y,b);
        net.aidBlocked=bleeding;
        return changed;
    }
    bool use(unsigned& cloth,bool a,bool y,bool b){
        if(!bleeding)return false;
        if(brief){if(a){brief=false;return true;}return false;}
        if(y){menu=!menu;return true;}
        if(!menu)return false;
        if(b){menu=false;return true;}
        if(!a)return false;
        if(!bandages&&cloth>=d.bandageCost&&d.bandageCost){
            cloth-=d.bandageCost;bandages+=d.bandageYield;return true;
        }
        if(bandages&&bleeding){
            --bandages;bleeding=false;treated=true;menu=false;return true;
        }
        return false;
    }
};
enum class LastStage { Inactive, Brief, Package, Carry, Assemble, Plug, Farewell, EndingButton, MainMenu };
struct FinishTraining {
    const EndLayout& d;
    LastStage stage=LastStage::Inactive;
    bool tool=false,packaged=false,deployed=false,built=false,powered=false,gateOpen=false,doorsOpen=false,ended=false;
    Anchor heaterPlaced;
    double buildProgress=0;
    explicit FinishTraining(const EndLayout& cfg):d(cfg){}
    bool begin(bool reachedLastRoom){
        if(!reachedLastRoom||stage!=LastStage::Inactive)return false;
        stage=LastStage::Brief;return true;
    }
    const Anchor* target()const{
        switch(stage){
        case LastStage::Package:return &d.heater.p;
        case LastStage::Carry:return &d.place;
        case LastStage::Assemble:return !tool&&d.tool.p.id?&d.tool.p:&heaterPlaced;
        case LastStage::Plug:return &d.socket.p;
        case LastStage::EndingButton:return &d.exitButton.p;
        default:return nullptr;
        }
    }
    static bool atFloor(walk::Player& p,const Anchor& a,double& actualFloor){
        if(!p.grounded||std::hypot(a.x-p.x,a.y-p.y)>a.radius)return false;
        p.world.query(a.x,a.y,p.z);
        actualFloor=p.world.surface(a.x,a.y,a.z-.35,a.z+.35);
        if(!std::isfinite(actualFloor))return false;
        return p.world.rayHit(NetTraining::eye(p),{float(a.x),float(a.y),float(actualFloor+.17)})>.97;
    }
    bool socketReach(const walk::Player& p)const{
        if(!Story::canPick(p,d.socket))return false;
        // The socket actor owns both the socket and its short visible plug.
        // Neither one should occlude interaction with that same actor.
        return p.world.rayHit(NetTraining::eye(p),NetTraining::point(d.socket.p),
            CollisionIdBase+d.socket.component,nullptr,d.powerPlug?CollisionIdBase+d.powerPlug:0)>.97;
    }
    bool tick(walk::Player& p,abfg6::Sector& map,double dt,bool a,bool held){
        if(stage==LastStage::Inactive||stage==LastStage::MainMenu)return false;
        if(stage==LastStage::Brief){if(a){stage=LastStage::Package;return true;}return false;}
        if(a&&!tool&&NetTraining::reachable(p,d.tool)){
            tool=true;Story::take(p,&map,d.tool);return true;
        }
        if(stage==LastStage::Package&&a&&NetTraining::reachable(p,d.heater)){
            Story::take(p,&map,d.heater);packaged=true;stage=LastStage::Carry;return true;
        }
        if(stage==LastStage::Carry&&a&&packaged){
            double floor=0;
            if(!atFloor(p,d.place,floor))return false;
            heaterPlaced=d.place;
            heaterPlaced.z=floor+::gatenx::intro_profile::HeaterZBias;
            heaterPlaced.radius=1.65;
            NetTraining::move(map,d.heater.component,{float(d.place.x),float(d.place.y),float(floor)});
            NetTraining::show(map,d.heater.component,true);
            deployed=true;stage=LastStage::Assemble;return true;
        }
        if(stage==LastStage::Assemble){
            const Pickup ghost{heaterPlaced,d.heater.component};
            if(!held||!deployed||(d.tool.p.id&&!tool)||!NetTraining::reachable(p,ghost))return false;
            buildProgress+=std::clamp(dt,0.,.075);
            if(buildProgress<.7)return false;
            built=true;stage=LastStage::Plug;return true;
        }
        if(stage==LastStage::Plug&&a&&built&&socketReach(p)){
            powered=true;
            // The original socket plug stays at the outlet, not the heater center.
            if(d.powerPlug)NetTraining::show(map,d.powerPlug,true);
            stage=LastStage::Farewell;
            return true;
        }
        if(stage==LastStage::Farewell&&a&&powered){
            for(auto& inst:map.instances)if(inst.componentId==d.gate.component)inst.m[7]+=float(d.gateLift);
            p.world.enableComponent(CollisionIdBase+d.gate.component,false);
            // Original tutorial_end phase sets the gate and paired elevator doors by script.
            gateOpen=true;
            for(auto& inst:map.instances){
                if(inst.componentId==d.exitDoors.component)inst.m[3]-=float(d.liftSlide);
                if(inst.componentId==d.rightDoor)inst.m[3]+=float(d.liftSlide);
            }
            p.world.enableComponent(CollisionIdBase+d.exitDoors.component,false);
            p.world.enableComponent(CollisionIdBase+d.rightDoor,false);
            doorsOpen=true;stage=LastStage::EndingButton;return true;
        }
        if(stage==LastStage::EndingButton&&a&&powered&&gateOpen&&doorsOpen&&NetTraining::reachable(p,d.exitButton)){
            ended=true;stage=LastStage::MainMenu;return true;
        }
        return false;
    }
};
constexpr int OriginalMainMenuReturn=46;
}
