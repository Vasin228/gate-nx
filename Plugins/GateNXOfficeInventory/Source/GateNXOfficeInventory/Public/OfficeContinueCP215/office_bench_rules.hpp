#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace office::bench {
struct V {
    double x=0,y=0,z=0;
    constexpr V operator+(V v)const{return {x+v.x,y+v.y,z+v.z};}
    constexpr V operator-(V v)const{return {x-v.x,y-v.y,z-v.z};}
    constexpr V operator*(double k)const{return {x*k,y*k,z*k};}
};
constexpr double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
constexpr V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline bool finite(V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
inline constexpr double Pi=3.141592653589793;
inline constexpr double HalfX=.50, HalfY=.80, HalfZ=1.00; // exact authored DeployProxy box
inline constexpr double MaxRange=2.65, MinRange=1.18, FloorTolerance=.055, PlayerClearance=.30, AccessClearance=.58;
inline constexpr unsigned ObstacleId=61004; // port-only collision identity, never an asset id
struct Pose {
    V floor{};
    double yaw=0;
    V local(V at)const{
        const auto v=at-floor;
        const double c=std::cos(yaw),s=std::sin(yaw);
        return {v.x*c+v.y*s,-v.x*s+v.y*c,v.z};
    }
    V point(double x,double y,double z=0)const{
        const double c=std::cos(yaw),s=std::sin(yaw);
        return floor+V{x*c-y*s,x*s+y*c,z};
    }
    double radius()const{return std::hypot(HalfX,HalfY);}
};
struct Anchor {Pose pose{};uint32_t support=0;};
inline constexpr double AnchorTolerance=.003;
// Triangle vs the oriented placement box: all 13 separating axes,
// not just rays along the box boundary. The support slab below FloorTolerance seals out floor contact.
inline bool touches(Pose p,const std::array<V,3>& tri,double minZ,double maxZ,double clearance=0.){
    const double center=(minZ+maxZ)*.5;
    const V half{HalfX+clearance,HalfY+clearance,(maxZ-minZ)*.5};
    std::array<V,3> q=tri;
    for(auto& v:q){v=p.local(v);v.z-=center;}
    const V e0=q[1]-q[0], e1=q[2]-q[1], e2=q[0]-q[2];
    const auto separated=[&](V axis){
        if(dot(axis,axis)<1e-18)return false;
        const double r=half.x*std::abs(axis.x)+half.y*std::abs(axis.y)+half.z*std::abs(axis.z);
        const double a=dot(axis,q[0]),b=dot(axis,q[1]),c=dot(axis,q[2]);
        return std::min({a,b,c})>r+1e-8||std::max({a,b,c}) < -r-1e-8;
    };
    constexpr std::array<V,3> unit{{{1,0,0},{0,1,0},{0,0,1}}};
    if(separated(cross(e0,e1)))return false;
    for(auto a:unit){
        if(separated(a))return false;
        for(auto e:{e0,e1,e2})if(separated(cross(a,e)))return false;
    }
    return true;
}
inline bool blocksActor(Pose p,double& x,double& y,double foot,double head,double radius){
    if(head<=p.floor.z+.04||foot>=p.floor.z+HalfZ*2)return false;
    V v=p.local({x,y,foot});
    const double a=HalfX+radius,b=HalfY+radius;
    const double dx=a-std::abs(v.x),dy=b-std::abs(v.y);
    if(dx<=0||dy<=0)return false;
    if(dx<=dy)v.x=std::copysign(a,v.x);else v.y=std::copysign(b,v.y);
    const auto out=p.point(v.x,v.y);x=out.x;y=out.y;return true;
}
struct Look {V eye{},direction{},feet{};double heading=0;bool grounded=false;};
struct Hit {V point{},normal{};bool found=false;uint32_t component=0;};
enum class Status {Idle,MissingItem,AlreadyPlaced,Airborne,NeedFloor,TooClose,Restricted,Unsupported,Obstructed,Ready,Placed,Unpowered};
struct Preview {Status status=Status::Idle;Pose pose{};bool hasPose=false;uint32_t support=0;};
inline const char* text(Status s){
    switch(s){
      case Status::MissingItem:return "Missing Item";
      case Status::AlreadyPlaced:return "Already Placed";
      case Status::Airborne:return "Airborne";
      case Status::NeedFloor:return "Need Floor";
      case Status::TooClose:return "Too Close";
      case Status::Restricted:return "Restricted";
      case Status::Unsupported:return "Unsupported";
      case Status::Obstructed:return "Obstructed";
      case Status::Ready:return "Ready";
      case Status::Placed:return "Placed";
      case Status::Unpowered:return "Unpowered";
      default:return nullptr;
    }
}
inline bool flat(V n){const auto s=dot(n,n);return finite(n)&&s>1.e-10&&n.z*n.z>.98*s;}
class Slot {
    bool selected_=false,placed_=false;
    double orientation_=0;
    Anchor anchor_{};
public:
    bool selected()const{return selected_;}
    bool placed()const{return placed_;}
    const Pose& pose()const{return anchor_.pose;}
    Anchor anchor()const{return anchor_;}
    unsigned packed(bool owned)const{return unsigned(owned&&!placed_);}
    Status select(bool owned,double heading){
        if(placed_)return Status::AlreadyPlaced;
        if(!owned||!std::isfinite(heading))return Status::MissingItem;
        orientation_=std::remainder(heading,2*Pi);selected_=true;return Status::Ready;
    }
    void rotate(int side){if(selected_&&side)orientation_=std::remainder(orientation_+std::copysign(Pi/12.,side),2*Pi);}
    void cancel(){selected_=false;}
    void reset(){*this={};}
    // Queries are supplied by the actual scene or a synthetic test. No coordinates,
    // inventory, clip flags or power are stored in the placement preview.
    template<class Scene> Preview inspect(bool owned,Look view,Scene& scene)const{
        if(!selected_)return {Status::Idle};
        if(!owned)return {Status::MissingItem};
        if(placed_)return {Status::AlreadyPlaced};
        if(!view.grounded||!finite(view.eye)||!finite(view.direction)||!finite(view.feet))return {Status::Airborne};
        const auto norm=dot(view.direction,view.direction);
        if(!std::isfinite(norm)||norm<.05||view.direction.z>=-.05)return {Status::NeedFloor};
        const auto cast=scene.trace(view.eye,view.eye+view.direction*(MaxRange/std::sqrt(norm)));
        if(!cast.found||!finite(cast.point)||!flat(cast.normal)||std::abs(cast.point.z-view.feet.z)>.30)return {Status::NeedFloor};
        const Pose p{cast.point,orientation_};
        if(std::hypot(cast.point.x-view.feet.x,cast.point.y-view.feet.y)<MinRange)return {Status::TooClose,p,true};
        const auto observer=p.local(view.feet);
        if(std::abs(observer.x)<=HalfX+PlayerClearance&&std::abs(observer.y)<=HalfY+PlayerClearance)return {Status::TooClose,p,true};
        return stableFloor(p,scene);
    }
    // Same physical footprint checks for a live preview and a saved deployment.
    // The center trace is vertical in both cases, even if the player placed at a floor seam.
    template<class Scene> static Preview stableFloor(Pose p,Scene& scene){
        if(!finite(p.floor)||!std::isfinite(p.yaw)||std::abs(p.yaw)>Pi||!scene.allowed(p))
            return {Status::Restricted,p,true};
        if(scene.blocked(p))return {Status::Obstructed,p,true};
        const auto probe=[&](V at){
            return scene.trace(at+V{0,0,FloorTolerance},at-V{0,0,FloorTolerance+.004});
        };
        const auto supported=[&](Hit h,double tolerance){
            return h.found&&flat(h.normal)&&finite(h.point)&&std::abs(h.point.z-p.floor.z)<=tolerance;
        };
        const auto support=probe(p.floor);
        if(!supported(support,AnchorTolerance))return {Status::Unsupported,p,true};
        // Check a conservative grid across the whole footprint: no hanging over
        // a stair/edge, and a shallow step cannot masquerade as mountable floor.
        for(int i=-2;i<=2;++i)for(int j=-3;j<=3;++j)if(i||j)
            if(!supported(probe(p.point(i*HalfX*.5,j*HalfY/3)),FloorTolerance))return {Status::Unsupported,p,true};
        return {Status::Ready,p,true,support.component};
    }
    template<class Scene> bool restore(bool owned,Anchor saved,Scene& scene){
        if(!owned||placed_||!saved.support)return false;
        const auto checked=stableFloor(saved.pose,scene);
        if(checked.status!=Status::Ready||checked.support!=saved.support)return false;
        anchor_=saved;selected_=false;placed_=true;return true;
    }
    template<class Scene> Preview deploy(bool owned,Look view,Scene& scene){
        // Re-run checks on the button press. A stale green preview can't beat
        // a closed door, a changed view or a lost inventory item.
        auto now=inspect(owned,view,scene);
        if(now.status==Status::Ready){anchor_={now.pose,now.support};selected_=false;placed_=true;now.status=Status::Placed;}
        return now;
    }
};
}
