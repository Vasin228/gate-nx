// Owner-supplied CP215 caption wrapper, no dialogue assets.
namespace intro {
enum class CaptionId { BeforePal,AfterPal,GuardTwo,GuardTwoEquipped,GuardThree,GuardThreeVent,BandageBrief,HeaterBrief,HeaterFinish,JacksonRetry,Count };
struct Caption {
    std::array<std::array<char,52>,32> lines{};
    size_t count=0;
    bool append(const char* body){
        std::array<char,52> line{};
        size_t used=0;
        auto flush=[&](){
            if(!used)return true;
            if(count>=lines.size())return false;
            lines[count++]=line;line={};used=0;return true;
        };
        while(*body){
            while(*body==' ')++body;
            if(!*body)break;
            const size_t span=std::strcspn(body," ");
            if(span>50)return false;
            if(used+1+span>50&&!flush())return false;
            if(used)line[used++]=' ';
            for(size_t j=0;j<span;++j){
                const unsigned char c=static_cast<unsigned char>(body[j]);
                if(c<32||c>126)return false;
                line[used++]=char(c);
            }
            body+=span;
        }
        return flush();
    }
};
struct Captions {
    std::array<Caption,size_t(CaptionId::Count)> item;
    bool read(Lines* file){
        char line[768];
        int n=0,rows=0;
        if(!file||!fgets(line,sizeof line,file)||sscanf(line," INTRO_DIALOGUE_1 %n",&n)!=0||!Layout::end(line,n))return false;
        while(fgets(line,sizeof line,file)&&++rows<=44){
            const auto nl=std::strcspn(line,"\r\n");
            if(!nl||nl==sizeof line-1)return false;
            line[nl]='\0';
            auto* delim=std::strchr(line,'\t');
            if(!delim||!delim[1])return false;
            *delim='\0';
            size_t key=size_t(CaptionId::Count);
            if(!strcmp(line,"GUARD_BEFORE_PAL"))key=size_t(CaptionId::BeforePal);
            if(!strcmp(line,"GUARD_AFTER_PAL"))key=size_t(CaptionId::AfterPal);
            if(!strcmp(line,"GUARD_TWO"))key=size_t(CaptionId::GuardTwo);
            if(!strcmp(line,"GUARD_TWO_EQUIPPED"))key=size_t(CaptionId::GuardTwoEquipped);
            if(!strcmp(line,"GUARD_THREE"))key=size_t(CaptionId::GuardThree);
            if(!strcmp(line,"GUARD_THREE_VENT"))key=size_t(CaptionId::GuardThreeVent);
            if(!strcmp(line,"BANDAGE_BRIEF"))key=size_t(CaptionId::BandageBrief);
            if(!strcmp(line,"HEATER_BRIEF"))key=size_t(CaptionId::HeaterBrief);
            if(!strcmp(line,"HEATER_FINISH"))key=size_t(CaptionId::HeaterFinish);
            if(key>=item.size()||!item[key].append(delim+1))return false;
        }
        return !ferror(file)&&rows<=44;
    }
};
}
