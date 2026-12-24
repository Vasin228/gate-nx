    void tickNeeds(unsigned foodStep,unsigned waterStep,uint32_t& hp){
        for(auto& t:wait)if(t)--t;
        fedTicks+=foodStep;wetTicks+=waterStep;
        if(fedTicks>=600){fedTicks-=600;if(food)--food;}
        if(wetTicks>=400){wetTicks-=400;if(water)--water;}
        if(food&&water)damageTicks=0;
        else if(++damageTicks>=300){
            damageTicks=0;
            unsigned damage=(!food?3:0)+(!water?5:0);
            hp=hp>damage?hp-damage:0;
        }
    }
    bool consume(bool drink){
        auto& stock=drink?bottles:rations;
        auto& meter=drink?water:food;
        if(!stock||meter>=100)return false;
        --stock;
        meter=std::min(100u,meter+40);
        return true;
    }
