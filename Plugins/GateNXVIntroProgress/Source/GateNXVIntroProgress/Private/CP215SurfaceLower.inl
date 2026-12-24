// Training state and input validation, adapted from the project runtime. The public source contains no level or renderer.
namespace intro {
constexpr uint32_t CollisionIdBase=40000;
constexpr uint32_t SectorId=5;
constexpr uint32_t SpawnExport=::gatenx::intro_profile::PlayerStart;
constexpr double MaxReach=125;
constexpr unsigned MaxTriangles=600000;
constexpr double ObjectiveHeight=1.8;
struct Origin { double x=0,y=0,z=0,yaw=0; };
struct Anchor { unsigned id=0; double x=0,y=0,z=0,radius=0; };
struct Layout {
    Origin spawn;
    Anchor shack,guard;
    double extraReach=0;
    double reach()const{
        double r=std::max(44.,extraReach);
        for(const auto& a:{shack,guard})if(a.id)
            r=std::max(r,6+std::max(std::abs(a.x-spawn.x),std::abs(a.y-spawn.y)));
        return r;
    }
    static bool end(const char* line,int n){
        if(!n)return false;
        for(auto p=line+n;*p;++p)if(!std::isspace(static_cast<unsigned char>(*p)))return false;
        return true;
    }
    static bool finite(double a,double b,double c){return std::abs(a)<5000&&std::abs(b)<5000&&std::abs(c)<5000;}
    bool read(Lines* file){
        if(!file)return false;
        Layout next{};
        unsigned id=0;
        char line[256];
        int n=0;
        if(!fgets(line,sizeof line,file)||
           sscanf(line,"ABF_INTRO_1 %u %lf %lf %lf %lf %n",&id,&next.spawn.x,&next.spawn.y,&next.spawn.z,&next.spawn.yaw,&n)!=5||
           id!=SpawnExport||!end(line,n)||!finite(next.spawn.x,next.spawn.y,next.spawn.z)||!(std::abs(next.spawn.yaw)<=3600))return false;
        unsigned lines=0;
        while(fgets(line,sizeof line,file)){
            if(++lines>2)return false;
            Anchor a{};
            char name[16]{};
            n=0;
            if(sscanf(line,"%15s %u %lf %lf %lf %lf %n",name,&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=6||
               !end(line,n)||!a.id||a.id>=::gatenx::intro_profile::FinalExport||!finite(a.x,a.y,a.z)||
               std::abs(a.x-next.spawn.x)>MaxReach-6||std::abs(a.y-next.spawn.y)>MaxReach-6||
               std::abs(a.z-next.spawn.z)>15||!(a.radius>=.25&&a.radius<=5))return false;
            if(!strcmp(name,"SHACK")&&a.id==::gatenx::intro_profile::Shack&&!next.shack.id&&!next.guard.id)next.shack=a;
            else if(!strcmp(name,"GUARD")&&a.id==::gatenx::intro_profile::ApproachGuard&&next.shack.id&&!next.guard.id)next.guard=a;
            else return false;
        }
        if(ferror(file))return false;
        *this=next;
        return true;
    }
};
enum class Stage { Walk, ApproachShack, ApproachGuard, Complete };
struct Flow {
    const Layout& data;
    Stage stage;
    explicit Flow(const Layout& l):data(l),stage(l.shack.id?Stage::ApproachShack:Stage::Walk){}
    static bool near(const walk::Player& p,const Anchor& a){
        return p.grounded&&std::hypot(p.x-a.x,p.y-a.y)<=a.radius&&std::abs(p.z-a.z)<=ObjectiveHeight;
    }
    bool advance(const walk::Player& p,bool interact){
        if(stage==Stage::ApproachShack&&near(p,data.shack)){
            stage=data.guard.id?Stage::ApproachGuard:Stage::Complete;
            return true;
        }
        if(stage==Stage::ApproachGuard&&interact&&near(p,data.guard)&&
           (data.guard.x-p.x)*std::cos(p.yaw*walk::Rad)+(data.guard.y-p.y)*std::sin(p.yaw*walk::Rad)>.05){
            stage=Stage::Complete;
            return true;
        }
        return false;
    }
    const Anchor* target()const{
        return stage==Stage::ApproachShack?&data.shack:stage==Stage::ApproachGuard?&data.guard:nullptr;
    }
};
}

namespace intro {

struct UseBox {
    Anchor p;
    double hx=0,hy=0,hz=0,yaw=0;
    bool contains(const walk::Player& player)const{
        if(!player.grounded||!p.id)return false;
        const double dx=player.x-p.x,dy=player.y-p.y,c=std::cos(yaw*walk::Rad),s=std::sin(yaw*walk::Rad);
        return std::abs(c*dx+s*dy)<=hx&&std::abs(-s*dx+c*dy)<=hy&&std::abs(player.z+walk::Height*.5-p.z)<=hz+.2;
    }
};
struct Door {
    unsigned actor=0,component=0;
    Anchor panel;
    double hingeX=0,hingeY=0,yawDelta=0;
    bool locksUntilGuard=false;
};
inline void openDoorTransform(abfg6::InstanceDesc& panel,const Door& d){
    const float c=float(std::cos(d.yawDelta*walk::Rad)),s=float(std::sin(d.yawDelta*walk::Rad)),x=float(d.hingeY),z=float(-d.hingeX);
    auto* m=panel.m;
    for(int col=0;col<4;++col){
        const float u=m[col]-(col==3?x:0),v=m[8+col]-(col==3?z:0);
        m[col]=c*u-s*v+(col==3?x:0);m[8+col]=s*u+c*v+(col==3?z:0);
    }
}
enum class StoryStage { EnterShack, Guard, GuardExchange, HeadIn, GuardTwo, GuardTwoExchange, Hardhat, HatCheck, Elevator, Descent, LowerTraining, EndOfSlice, Office1 };
struct Pickup {Anchor p;unsigned component=0;};
struct StoryLayout {
    std::array<Door,4> doors{};
    size_t doorCount=0;
    Anchor headIn,guardTwo,elevator;
    Origin landing;
    unsigned landingId=0;
    Pickup pal,hat;
    UseBox firstUse,secondUse;
    static bool end(const char* x,int n){return Layout::end(x,n);}
    static bool point(const Anchor& p){
        return p.id>0&&p.id<::gatenx::intro_profile::FinalExport&&Layout::finite(p.x,p.y,p.z)&&p.radius>0&&p.radius<=5;
    }
    bool read(Lines* file){
        if(!file)return false;
        StoryLayout next;
        char line[256];
        int n=0,lines=0;
        if(!fgets(line,sizeof line,file)||sscanf(line," INTRO_STORY_1 %n",&n)!=0||!end(line,n))return false;
        while(fgets(line,sizeof line,file)&&++lines<=16){
            n=0;
            char tag[16]{};
            if(sscanf(line,"%15s %n",tag,&n)!=1||!n)return false;
            const auto* rest=line+n;
            n=0;
            if(!strcmp(tag,"DOOR")){
                if(next.doorCount>=next.doors.size())return false;
                Door d{};
                unsigned locked=0;
                if(sscanf(rest,"%u %u %lf %lf %lf %lf %lf %lf %lf %u %n",&d.actor,&d.component,
                    &d.panel.x,&d.panel.y,&d.panel.z,&d.panel.radius,&d.hingeX,&d.hingeY,&d.yawDelta,&locked,&n)!=10||
                    !end(rest,n)||!d.actor||d.actor>=::gatenx::intro_profile::FinalExport||!d.component||d.component>=::gatenx::intro_profile::FinalExport||locked>1||
                    !Layout::finite(d.hingeX,d.hingeY,d.yawDelta)||std::abs(d.yawDelta)<45||std::abs(d.yawDelta)>120||
                    std::hypot(d.hingeX-d.panel.x,d.hingeY-d.panel.y)>2.0)return false;
                d.panel.id=d.actor;d.locksUntilGuard=locked!=0;
                if(!point(d.panel))return false;
                for(size_t i=0;i<next.doorCount;++i)if(next.doors[i].component==d.component)return false;
                next.doors[next.doorCount++]=d;
            }else if(!strcmp(tag,"GUARD_BOX")||!strcmp(tag,"GUARD2_BOX")){
                auto& box=!strcmp(tag,"GUARD_BOX")?next.firstUse:next.secondUse;
                if(box.p.id||sscanf(rest,"%u %lf %lf %lf %lf %lf %lf %lf %n",&box.p.id,&box.p.x,&box.p.y,&box.p.z,
                    &box.hx,&box.hy,&box.hz,&box.yaw,&n)!=8||!end(rest,n)||!Layout::finite(box.p.x,box.p.y,box.p.z)||
                    !(box.hx>=.2&&box.hx<=5&&box.hy>=.2&&box.hy<=5&&box.hz>=.25&&box.hz<=4&&std::abs(box.yaw)<=3600))return false;
                box.p.radius=std::max(box.hx,box.hy);if(!point(box.p))return false;
            }else if(!strcmp(tag,"GATEPAL")||!strcmp(tag,"HARDHAT")){
                const bool pal=!strcmp(tag,"GATEPAL");
                auto& item=pal?next.pal:next.hat;
                if(item.p.id||sscanf(rest,"%u %u %lf %lf %lf %lf %n",&item.p.id,&item.component,&item.p.x,&item.p.y,&item.p.z,&item.p.radius,&n)!=6||
                   !end(rest,n)||!point(item.p)||item.p.id!=unsigned(pal ? ::gatenx::intro_profile::PalItem : ::gatenx::intro_profile::HatItem)||item.component!=unsigned(pal ? ::gatenx::intro_profile::PalMesh : ::gatenx::intro_profile::HatMesh))return false;
            }else if(!strcmp(tag,"LANDING")){
                auto& l=next.landing;
                if(next.landingId||sscanf(rest,"%u %lf %lf %lf %lf %n",&next.landingId,&l.x,&l.y,&l.z,&l.yaw,&n)!=5||
                   !end(rest,n)||next.landingId!=::gatenx::intro_profile::Booth||!Layout::finite(l.x,l.y,l.z)||!(std::abs(l.yaw)<=3600))return false;
            }else if(!strcmp(tag,"HEADIN")||!strcmp(tag,"GUARD2")||!strcmp(tag,"ELEVATOR")){
                auto& a=!strcmp(tag,"HEADIN")?next.headIn:!strcmp(tag,"ELEVATOR")?next.elevator:next.guardTwo;
                if(a.id||sscanf(rest,"%u %lf %lf %lf %lf %n",&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=5||!end(rest,n)||!point(a))return false;
            }else return false;
        }
        if(ferror(file)||lines>16||!next.doorCount||next.doors[0].actor!=::gatenx::intro_profile::DoorGroup||
           next.doors[0].component!=::gatenx::intro_profile::SwingMeshA||next.doors[0].locksUntilGuard||next.firstUse.p.id!=::gatenx::intro_profile::FirstGuard||
           (next.headIn.id&&next.headIn.id!=::gatenx::intro_profile::EntryDoor)||bool(next.guardTwo.id)!=bool(next.secondUse.p.id)||
           (next.guardTwo.id&&(!next.headIn.id||next.guardTwo.id!=::gatenx::intro_profile::GuardStage||next.secondUse.p.id!=::gatenx::intro_profile::NextGuard))||
           (next.hat.p.id&&!next.guardTwo.id)||
           (next.elevator.id&&(!next.hat.p.id||next.elevator.id!=::gatenx::intro_profile::StoryMarker))||
           (next.landingId&&!next.elevator.id))return false;
        *this=next;
        return true;
    }
    bool matches(abfg6::Sector& map,const Layout& d)const{
        if(d.shack.id!=::gatenx::intro_profile::Shack||d.guard.id!=::gatenx::intro_profile::ApproachGuard)return false;
        for(size_t i=0;i<doorCount;++i){
            unsigned found=0;
            for(const auto& item:map.instances)found+=item.componentId==doors[i].component&&item.flags==1;
            if(found!=1)return false;
        }
        for(const auto& part:{pal,hat})if(part.p.id){
            unsigned found=0;
            for(const auto& item:map.instances)found+=item.componentId==part.component&&item.flags==1;
            if(found!=1)return false;
        }
        return true;
    }
};
inline bool facing(const walk::Player& p,const Anchor& a){
    const double dx=a.x-p.x,dy=a.y-p.y,d=std::hypot(dx,dy);
    return d<.2||(dx*std::cos(p.yaw*walk::Rad)+dy*std::sin(p.yaw*walk::Rad))>=.4*d;
}
struct Story {
    const Layout& map;
    const StoryLayout& content;
    StoryStage stage=StoryStage::EnterShack;
    std::array<bool,4> opened{};
    bool gotPal=false,gotHat=false,equippedHat=false,gear=false,gateOpen=false;
    static bool canPick(const walk::Player& p,const Pickup& item){return item.p.id&&Flow::near(p,item.p)&&facing(p,item.p);}
    static void take(walk::Player& p,abfg6::Sector* scene,const Pickup& item){
        if(scene)for(auto& i:scene->instances)if(i.componentId==item.component)i.flags=2;
        p.world.enableComponent(CollisionIdBase+item.component,false);
    }
    explicit Story(const Layout& l,const StoryLayout& s):map(l),content(s){}
    const Anchor* target()const{
        switch(stage){
        case StoryStage::EnterShack:return &content.doors[0].panel;
        case StoryStage::Guard:return content.pal.p.id&&!gotPal?&content.pal.p:&content.firstUse.p;
        case StoryStage::HeadIn:return &content.headIn;
        case StoryStage::GuardTwo:return &content.secondUse.p;
        case StoryStage::Hardhat:return !gotHat?&content.hat.p:nullptr;
        case StoryStage::Elevator:return &content.elevator;
        default:return nullptr;
        }
    }
    int usableDoor(const walk::Player& p)const{
        int best=-1;double distance=9;
        for(size_t i=0;i<content.doorCount;++i){
            const auto& d=content.doors[i];
            if(opened[i]||(d.actor==::gatenx::intro_profile::DoorEnd&&!equippedHat)||(d.locksUntilGuard&&stage<StoryStage::HeadIn)||
               !Flow::near(p,d.panel)||!facing(p,d.panel))continue;
            const double n=std::hypot(p.x-d.panel.x,p.y-d.panel.y);
            if(n<distance){best=int(i);distance=n;}
        }
        return best;
    }
    bool canTalk(const walk::Player& p)const{
        if(stage==StoryStage::Guard)return content.firstUse.contains(p)&&facing(p,map.guard);
        if(stage==StoryStage::GuardTwo)return content.secondUse.contains(p)&&facing(p,content.guardTwo);
        return false;
    }
    bool tick(walk::Player& p,abfg6::Sector* scene,bool a,bool b=false,bool inventory=false){
        if(stage==StoryStage::GuardExchange||stage==StoryStage::GuardTwoExchange){
            if(b)stage=stage==StoryStage::GuardExchange?StoryStage::Guard:StoryStage::GuardTwo;
            else if(a){
                if(stage==StoryStage::GuardExchange){
                    if(content.pal.p.id&&!gotPal)stage=StoryStage::Guard;
                    else stage=content.headIn.id?StoryStage::HeadIn:StoryStage::EndOfSlice;
                }else stage=content.hat.p.id?StoryStage::Hardhat:StoryStage::EndOfSlice;
            }else return false;
            return true;
        }
        if(stage==StoryStage::HatCheck){
            if(!a)return false;
            stage=content.elevator.id?StoryStage::Elevator:StoryStage::EndOfSlice;
            return true;
        }
        if(stage==StoryStage::EndOfSlice){
            // Deliberate new Office1 session, not a fictional original tutorial completion.
            if(a){stage=StoryStage::Office1;return true;}
            return false;
        }
        if(stage==StoryStage::Hardhat&&gotHat&&inventory){gear=!gear;return true;}
        if(stage==StoryStage::Hardhat&&gear){
            if(b)gear=false;
            else if(a){equippedHat=true;gear=false;stage=StoryStage::HatCheck;}
            else return false;
            return true;
        }
        if(a){
            const int door=usableDoor(p);
            if(door>=0){
                const auto& d=content.doors[size_t(door)];
                opened[size_t(door)]=true;
                p.world.enableComponent(CollisionIdBase+d.component,false);
                if(scene)for(auto& i:scene->instances)if(i.componentId==d.component)openDoorTransform(i,d);
                return true;
            }
        }
        switch(stage){
        case StoryStage::EnterShack:
            // Player must pass the actual narrow doorway, not just touch the exterior landmark.
            if(opened[0]&&p.grounded&&p.y<content.doors[0].panel.y-.35&&
               std::abs(p.x-content.doors[0].panel.x)<.68&&std::abs(p.z-content.doors[0].panel.z)<1.9){
                stage=StoryStage::Guard;return true;
            }
            break;
        case StoryStage::Guard:
            if(a&&!gotPal&&canPick(p,content.pal)){take(p,scene,content.pal);gotPal=true;return true;}
            if(a&&canTalk(p)){stage=StoryStage::GuardExchange;return true;}
            break;
        case StoryStage::HeadIn:
            if(Flow::near(p,content.headIn)){stage=content.guardTwo.id?StoryStage::GuardTwo:StoryStage::EndOfSlice;return true;}
            break;
        case StoryStage::GuardTwo:
            if(a&&canTalk(p)){stage=StoryStage::GuardTwoExchange;return true;}
            break;
        case StoryStage::Hardhat:
            if(a&&!gotHat&&canPick(p,content.hat)){take(p,scene,content.hat);gotHat=true;return true;}
            break;
        case StoryStage::Elevator:
            if(a&&Flow::near(p,content.elevator)){stage=content.landingId?StoryStage::Descent:StoryStage::EndOfSlice;return true;}
            break;
        case StoryStage::LowerTraining:
            if(a){stage=StoryStage::EndOfSlice;return true;}
            break;
        default:break;
        }
        return false;
    }
};
}

namespace intro {
struct LowerLayout {
    Pickup vent;
    Anchor passage,instructor;
    UseBox instructorZone;
    Door gate;
    std::array<Pickup,6> crates{};
    size_t crateCount=0;
    bool read(Lines* file){
        if(!file)return false;
        LowerLayout next;
        char line[256];
        int n=0,rows=0;
        if(!fgets(line,sizeof line,file)||sscanf(line," INTRO_LOWER_1 %n",&n)!=0||!Layout::end(line,n))return false;
        while(fgets(line,sizeof line,file)&&++rows<=18){
            char kind[16]{};
            n=0;
            if(sscanf(line,"%15s %n",kind,&n)!=1||!n)return false;
            const auto* rest=line+n;n=0;
            if(!strcmp(kind,"GUARD3")){
                auto& a=next.instructor;
                if(a.id||sscanf(rest,"%u %lf %lf %lf %lf %n",&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=5||
                   a.id!=::gatenx::intro_profile::StoryGuard||!Layout::end(rest,n)||!StoryLayout::point(a))return false;
                continue;
            }
            if(!strcmp(kind,"GUARD3_BOX")){
                auto& b=next.instructorZone;
                if(b.p.id||sscanf(rest,"%u %lf %lf %lf %lf %lf %lf %lf %n",&b.p.id,&b.p.x,&b.p.y,&b.p.z,&b.hx,&b.hy,&b.hz,&b.yaw,&n)!=8||
                   b.p.id!=::gatenx::intro_profile::EntryObject||!Layout::end(rest,n)||!Layout::finite(b.p.x,b.p.y,b.p.z)||
                   !(b.hx>.2&&b.hx<7&&b.hy>.2&&b.hy<7&&b.hz>.2&&b.hz<4&&std::abs(b.yaw)<361))return false;
                b.p.radius=4.5;
                continue;
            }
            if(!strcmp(kind,"UNLOCK_DOOR")){
                auto& d=next.gate;
                if(d.actor||sscanf(rest,"%u %u %lf %lf %lf %lf %lf %lf %lf %n",&d.actor,&d.component,
                    &d.panel.x,&d.panel.y,&d.panel.z,&d.panel.radius,&d.hingeX,&d.hingeY,&d.yawDelta,&n)!=9||
                   d.actor!=::gatenx::intro_profile::DoorStart||d.component!=::gatenx::intro_profile::EntranceMesh||!Layout::end(rest,n)||
                   !Layout::finite(d.hingeX,d.hingeY,d.yawDelta)||std::abs(d.yawDelta)<45||std::abs(d.yawDelta)>120||
                   std::hypot(d.hingeX-d.panel.x,d.hingeY-d.panel.y)>2.0)return false;
                d.panel.id=d.actor;if(!StoryLayout::point(d.panel))return false;
                continue;
            }
            if(!strcmp(kind,"PASSAGE")){
                auto& a=next.passage;
                if(a.id||sscanf(rest,"%u %lf %lf %lf %lf %n",&a.id,&a.x,&a.y,&a.z,&a.radius,&n)!=5||
                   a.id!=94||!Layout::end(rest,n)||!StoryLayout::point(a))return false;
                continue;
            }
            Pickup item;
            if(sscanf(rest,"%u %u %lf %lf %lf %lf %n",&item.p.id,&item.component,&item.p.x,&item.p.y,&item.p.z,&item.p.radius,&n)!=6||
               !Layout::end(rest,n)||!StoryLayout::point(item.p)||item.component>=::gatenx::intro_profile::FinalExport)return false;
            if(!strcmp(kind,"VENT")&&!next.vent.p.id&&item.p.id==::gatenx::intro_profile::VentEntry&&item.component==::gatenx::intro_profile::VentMesh)next.vent=item;
            else if(!strcmp(kind,"CRATE")&&item.p.id>=::gatenx::intro_profile::FirstCrate&&item.p.id<=::gatenx::intro_profile::LastCrate&&item.component==item.p.id-::gatenx::intro_profile::CrateMeshShift){
                if(next.crateCount==next.crates.size())return false;
                for(size_t i=0;i<next.crateCount;++i)if(next.crates[i].p.id==item.p.id)return false;
                next.crates[next.crateCount++]=item;
            }else if(!strcmp(kind,"CAGE")&&item.p.id==::gatenx::intro_profile::Cage&&!item.component){/* provenance only */}
            else if(!strcmp(kind,"DUMMY")&&item.p.id==::gatenx::intro_profile::TrainingDummy&&!item.component){/* provenance only */}
            else if(!strcmp(kind,"HEATER")&&item.p.id==::gatenx::intro_profile::Heater&&item.component==::gatenx::intro_profile::HeaterMesh){/* provenance only */}
            else if(!strcmp(kind,"SOCKET")&&item.p.id==::gatenx::intro_profile::EndOutlet&&item.component==::gatenx::intro_profile::OutletMesh){/* provenance only */}
            else return false;
        }
        if(ferror(file)||rows>18||!next.vent.p.id||!next.passage.id||
           bool(next.gate.actor)!=bool(next.instructor.id)||bool(next.instructor.id)!=bool(next.instructorZone.p.id))return false;
        *this=next;
        return true;
    }
    bool matches(const abfg6::Sector& map)const{
        auto present=[&](unsigned comp){for(const auto& item:map.instances)if(item.componentId==comp&&item.flags==1)return true;return false;};
        if(!vent.p.id||!present(vent.component)||(gate.actor&&!present(gate.component)))return false;
        for(size_t i=0;i<crateCount;++i)if(!present(crates[i].component))return false;
        return true;
    }
};
enum class LowerStage { MeetInstructor, Briefing, OpenGate, RemoveCover, Crawl, Crates, Finish };
struct Lower {
    const LowerLayout& d;
    LowerStage stage;
    std::array<unsigned,6> impacts{};
    size_t broken=0;
    explicit Lower(const LowerLayout& l):d(l),stage(l.instructor.id?LowerStage::MeetInstructor:LowerStage::RemoveCover){}
    const Pickup* crate(const walk::Player& p)const{
        const Pickup* item=nullptr;double closest=9;
        for(size_t i=0;i<d.crateCount;++i){
            const auto& c=d.crates[i];
            if(impacts[i]>=2)continue;
            const double distance=std::hypot(c.p.x-p.x,c.p.y-p.y);
            if(distance<closest){closest=distance;item=&c;}
        }
        return item;
    }
    const Pickup* objectiveCrate()const{
        for(size_t i=0;i<d.crateCount;++i)if(d.crates[i].p.id==::gatenx::intro_profile::TargetCrate)return &d.crates[i];
        return nullptr;
    }
    bool correctCrateDestroyed()const{
        for(size_t i=0;i<d.crateCount;++i)if(d.crates[i].p.id==::gatenx::intro_profile::TargetCrate)return impacts[i]>=2;
        return false;
    }
    const Anchor* target(const walk::Player&)const{
        if(stage==LowerStage::MeetInstructor)return &d.instructorZone.p;
        if(stage==LowerStage::OpenGate)return &d.gate.panel;
        if(stage==LowerStage::RemoveCover)return &d.vent.p;
        if(stage==LowerStage::Crawl)return &d.passage;
        if(stage==LowerStage::Crates){if(auto* q=objectiveCrate())return &q->p;}
        return nullptr;
    }
    bool tick(walk::Player& p,abfg6::Sector& map,bool use,bool strike,bool cancel=false){
        if(stage==LowerStage::MeetInstructor&&use&&d.instructorZone.contains(p)){stage=LowerStage::Briefing;return true;}
        if(stage==LowerStage::Briefing&&(use||cancel)){stage=cancel?LowerStage::MeetInstructor:LowerStage::OpenGate;return true;}
        if(stage==LowerStage::OpenGate&&use&&Flow::near(p,d.gate.panel)&&facing(p,d.gate.panel)){
            p.world.enableComponent(CollisionIdBase+d.gate.component,false);
            for(auto& i:map.instances)if(i.componentId==d.gate.component)openDoorTransform(i,d.gate);
            stage=LowerStage::RemoveCover;return true;
        }
        if(stage==LowerStage::RemoveCover&&use&&Story::canPick(p,d.vent)){
            // Unfasten the authored cover; both the visible grate and its closed collision go away.
            Story::take(p,&map,d.vent);stage=LowerStage::Crawl;return true;
        }
        if(stage==LowerStage::Crawl&&p.crouched&&Flow::near(p,d.passage)){
            stage=objectiveCrate()?LowerStage::Crates:LowerStage::Finish;return true;
        }
        if(stage==LowerStage::Crates&&strike){
            const auto* candidate=crate(p);
            if(!candidate||!Story::canPick(p,*candidate))return false;
            const size_t index=size_t(candidate-d.crates.data());
            if(++impacts[index]==2){
                Story::take(p,&map,*candidate);
                ++broken;
                if(candidate->p.id==::gatenx::intro_profile::TargetCrate)stage=LowerStage::Finish;
            }
            return true;
        }
        return false;
    }
};
}
