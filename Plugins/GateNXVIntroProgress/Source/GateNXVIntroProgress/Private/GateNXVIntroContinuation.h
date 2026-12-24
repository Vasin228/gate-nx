#pragma once
#include "GateNXVIntroKernel.h"
namespace gatevintro {
#include "CP215NetEnd.inl"
struct FrameInput {Input base{};bool throwPressed=false,useHeld=false;};
struct Session {
    Runner early;
    intro::NetLayout next{};intro::EndLayout end{};
    intro::NetTraining net;intro::FirstAid aid;intro::FinishTraining finish;
    Session():net(next),aid(end),finish(end){}
    Session(const Session&)=delete;Session& operator=(const Session&)=delete;
    bool complete()const{return finish.stage==intro::LastStage::MainMenu&&finish.ended;}
    int stage()const{
        if(finish.stage!=intro::LastStage::Inactive)return 300+int(finish.stage);
        if(aid.bleeding)return aid.brief?250:(aid.menu?(aid.bandages?253:252):251);
        if(net.stage!=intro::NetStage::Inactive)return 200+int(net.stage);
        return early.stage();
    }
    bool configure(const char* spawn,const char* s,const char* low,const char* n,const char* e,
                   const abfg6::Instance* rows,std::size_t count,walk::SceneQueries query){
        if(!::gatenx::intro_profile::Available||!n||!e||!rows||count==0||count>256||early.loaded||!query.ray||!query.floor)return false;
        Lines nl{n},el{e};intro::NetLayout netParsed;intro::EndLayout endParsed;
        if(!netParsed.read(&nl)||!endParsed.read(&el)||netParsed.roomBox.p.id!=::gatenx::intro_profile::LastRoom||
          netParsed.dummy.p.id!=endParsed.bleedActor||!endParsed.tool.component||!endParsed.powerPlug)return false;
        abfg6::Sector sector;std::vector<unsigned> live,all;
        for(std::size_t i=0;i<count;++i){
            const auto& r=rows[i];
            if(!r.componentId||(r.flags!=1&&r.flags!=2)||std::find(all.begin(),all.end(),r.componentId)!=all.end())return false;
            for(float f:r.m)if(!std::isfinite(f))return false;
            all.push_back(r.componentId);if(r.flags==1)live.push_back(r.componentId);sector.instances.push_back(r);
        }
        if(!netParsed.matches(sector)||!endParsed.matches(sector)||!early.configure(spawn,s,low,live.data(),live.size()))return false;
        early.effectsOnly=std::move(sector);early.output.queries=query;next=netParsed;end=endParsed;net.reserve=end.bandageCost;
        return true;
    }
    // Returns true for accepted frames, including a no-op; a rejected/duplicate frame has no effects.
    bool frame(std::uint64_t seq,Pose q,double pitch,FrameInput in,double dt){
        if(!early.loaded||complete()||!seq||seq<=early.last||!std::isfinite(q.x+q.y+q.z+q.yaw+pitch+dt)||
            pitch < -90.0001||pitch>90.0001||dt<0||dt>1.)return false;
        if(!early.done()){
            early.sample(seq,q,in.base,dt);
            if(early.done()&&net.stage==intro::NetStage::Inactive)net.begin(early.effectsOnly,true);
            return true;
        }
        early.last=seq;early.output.disabled.clear();
        walk::Player p{early.output,q.x,q.y,q.z,q.yaw,q.grounded,q.crouched,pitch};
        auto& m=early.effectsOnly;auto a=in.base.use;const bool y=in.base.inventory,b=in.base.cancel;
        if((aid.brief||finish.stage==intro::LastStage::Brief||finish.stage==intro::LastStage::Farewell)&&!in.base.dialogAtLastPage)a=false;
        aid.advance(dt);
        if(aid.bleeding&&net.stomped){aid.use(net,a,y,b);return true;}
        if(net.stage!=intro::NetStage::Done){
            const bool was=net.stomped;
            net.projectile(p,m,dt);net.use(p,m,a,y,in.throwPressed,b);
            if(!was&&net.stomped)aid.afterStomp(net);
            if(net.stage==intro::NetStage::Done&&!aid.bleeding&&aid.treated)finish.begin(true);
            return true;
        }
        if(finish.stage!=intro::LastStage::Inactive)finish.tick(p,m,dt,a,in.useHeld);
        return true;
    }
};
}
