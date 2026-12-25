#include "gx_diag_journal.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
struct gx_diag_journal {
 pthread_t owner;
 uint64_t initial,next,last,accepted,dropped,exhausted_refusals,counts[GX_DJ_KIND_COUNT];
 size_t head,count;
 gx_dj_phase phase;gx_dj_stage stage;
 bool sealed,exhausted;
 gx_dj_event ring[GX_DJ_CAPACITY];
};
_Static_assert(GX_DJ_CAPACITY<=64,"bounded event storage");
static bool extent(const void*p,size_t n,size_t al){return p&&n<=UINTPTR_MAX-(uintptr_t)p&&!((uintptr_t)p%al);}
static bool apart(const void*p,size_t n,const void*q,size_t m){uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;return n<=UINTPTR_MAX-a&&m<=UINTPTR_MAX-b&&(a+n<=b||b+m<=a);}
static gx_dj_status owner(const gx_diag_journal*j){if(!j)return GX_DJ_ARG;return pthread_equal(j->owner,pthread_self())?GX_DJ_OK:GX_DJ_WRONG_OWNER;}
static bool output(const gx_diag_journal*j,const void*p,size_t n,size_t al){return extent(p,n,al)&&apart(j,sizeof *j,p,n);}
static void sat(uint64_t*v){if(*v!=UINT64_MAX)(*v)++;}
static bool kind_ok(gx_dj_kind k){return (unsigned)k<GX_DJ_KIND_COUNT;}
static bool stage_ok(gx_dj_stage s){return s>=GX_DJ_PLATFORM&&s<=GX_DJ_INTEGRATION;}
static bool reason_ok(gx_dj_kind k,gx_dj_reason r){
 switch(k){
 case GX_DJ_STAGE:case GX_DJ_START:case GX_DJ_PASS:return r==GX_DJ_NONE;
 case GX_DJ_FAIL:return r>=GX_DJ_ASSERTION&&r<=GX_DJ_UNSUPPORTED;
 case GX_DJ_TIMEOUT:return r==GX_DJ_DEADLINE;
 case GX_DJ_CANCEL:return r==GX_DJ_REQUESTED;
 default:return false;
 }
}
gx_dj_status gx_dj_create(gx_diag_journal**out,uint64_t seq){
 if(!extent(out,sizeof *out,_Alignof(gx_diag_journal*))||*out||!seq)return GX_DJ_ARG;
 gx_diag_journal*j=calloc(1,sizeof *j);if(!j)return GX_DJ_NOMEM;
 j->owner=pthread_self();j->initial=j->next=seq;*out=j;return GX_DJ_OK;
}
static bool transition(const gx_diag_journal*j,gx_dj_kind k,gx_dj_stage s){
 if(k==GX_DJ_STAGE)return j->phase==GX_DJ_IDLE;
 if(s!=j->stage)return false;
 if(k==GX_DJ_START)return j->phase==GX_DJ_SELECTED;
 if(k==GX_DJ_CANCEL)return j->phase==GX_DJ_SELECTED||j->phase==GX_DJ_RUNNING;
 return j->phase==GX_DJ_RUNNING;
}
gx_dj_status gx_dj_record(gx_diag_journal*j,gx_dj_kind k,gx_dj_stage s,gx_dj_reason r){
 gx_dj_status a=owner(j);if(a)return a;
 if(!kind_ok(k)||!stage_ok(s)||!reason_ok(k,r))return GX_DJ_ARG;
 if(j->sealed)return GX_DJ_SEALED;
 if(!transition(j,k,s))return GX_DJ_TRANSITION;
 if(j->exhausted){sat(&j->exhausted_refusals);return GX_DJ_EXHAUSTED;}
 /* With nonzero initial sequence and no wrap, accepted <= UINT64_MAX;
  * before each successful append it is strictly below that bound. */
 size_t pos=(j->head+j->count)%GX_DJ_CAPACITY;
 if(j->count==GX_DJ_CAPACITY){j->head=(j->head+1)%GX_DJ_CAPACITY;j->dropped++;}
 else j->count++;
 j->ring[pos]=(gx_dj_event){j->next,s,k,r};j->last=j->next;
 j->accepted++;j->counts[k]++;
 if(j->next==UINT64_MAX)j->exhausted=true;else j->next++;
 if(k==GX_DJ_STAGE){j->stage=s;j->phase=GX_DJ_SELECTED;}
 else if(k==GX_DJ_START)j->phase=GX_DJ_RUNNING;
 else {j->stage=GX_DJ_NO_STAGE;j->phase=GX_DJ_IDLE;}
 return GX_DJ_OK;
}
gx_dj_status gx_dj_snapshot_get(gx_diag_journal*j,gx_dj_snapshot*out){
 gx_dj_status a=owner(j);if(a)return a;
 if(!output(j,out,sizeof *out,_Alignof(gx_dj_snapshot)))return GX_DJ_ARG;
 gx_dj_snapshot x={0};x.initial_sequence=j->initial;x.last_sequence=j->last;x.accepted=j->accepted;x.dropped=j->dropped;x.exhausted_refusals=j->exhausted_refusals;
 memcpy(x.counts,j->counts,sizeof x.counts);x.retained=j->count;x.current_stage=j->stage;x.phase=j->phase;x.sealed=j->sealed;x.exhausted=j->exhausted;*out=x;return GX_DJ_OK;
}
gx_dj_status gx_dj_event_get(gx_diag_journal*j,size_t i,gx_dj_event*out){
 gx_dj_status a=owner(j);if(a)return a;
 if(!output(j,out,sizeof *out,_Alignof(gx_dj_event)))return GX_DJ_ARG;
 if(i>=j->count)return GX_DJ_RANGE;
 *out=j->ring[(j->head+i)%GX_DJ_CAPACITY];return GX_DJ_OK;
}
gx_dj_status gx_dj_seal(gx_diag_journal*j){gx_dj_status a=owner(j);if(a)return a;j->sealed=true;return GX_DJ_OK;}
gx_dj_status gx_dj_destroy(gx_diag_journal**out){
 if(!extent(out,sizeof *out,_Alignof(gx_diag_journal*))||!*out)return GX_DJ_ARG;
 gx_diag_journal*j=*out;gx_dj_status a=owner(j);if(a)return a;
 if(!output(j,out,sizeof *out,_Alignof(gx_diag_journal*)))return GX_DJ_ARG;
 if(!j->sealed)return GX_DJ_TRANSITION;
 *out=NULL;free(j);return GX_DJ_OK;
}
static const char*stage_name(gx_dj_stage s){
 static const char*const names[]={"none","platform","allocator","threads","reader","format","provider","graphics","integration"};
 return names[s];
}
static const char*kind_name(gx_dj_kind k){
 static const char*const names[]={"stage","start","pass","fail","timeout","cancel"};
 return names[k];
}
static const char*reason_name(gx_dj_reason r){
 static const char*const names[]={"none","assertion","io","contract","resource","unsupported","deadline","requested"};
 return names[r];
}
static const char*phase_name(gx_dj_phase p){
 static const char*const names[]={"idle","selected","running"};
 return names[p];
}
typedef struct writer {char*p;size_t n,cap;bool ok;} writer;
static void emit(writer*w,const char*p,size_t n){
 if(!w->ok)return;
 if(n>w->cap-w->n){w->ok=false;return;}
 if(w->p&&n)memcpy(w->p+w->n,p,n);
 w->n+=n;
}
static void word(writer*w,const char*s){emit(w,s,strlen(s));}
static void number(writer*w,uint64_t v){
 char text[20];size_t i=sizeof text;do{text[--i]=(char)('0'+v%10);v/=10;}while(v);
 emit(w,text+i,sizeof text-i);
}
static void key(writer*w,const char*k,uint64_t n){word(w,k);number(w,n);}
static void render(const gx_diag_journal*j,writer*w){
 word(w,"journal ");key(w,"initial=",j->initial);key(w," last=",j->last);key(w," accepted=",j->accepted);
 key(w," retained=",j->count);key(w," dropped=",j->dropped);key(w," exhausted_refusals=",j->exhausted_refusals);
 key(w," sealed=",j->sealed);key(w," exhausted=",j->exhausted);
 word(w," phase=");word(w,phase_name(j->phase));word(w," current=");word(w,stage_name(j->stage));word(w,"\ncounts");
 for(unsigned i=0;i<GX_DJ_KIND_COUNT;i++){word(w," ");word(w,kind_name((gx_dj_kind)i));key(w,"=",j->counts[i]);}
 word(w,"\nsequence stage event reason\n");
 for(size_t i=0;i<j->count;i++){
  const gx_dj_event*e=&j->ring[(j->head+i)%GX_DJ_CAPACITY];
  number(w,e->sequence);word(w," ");word(w,stage_name(e->stage));word(w," ");word(w,kind_name(e->kind));word(w," ");word(w,reason_name(e->reason));word(w,"\n");
 }
 emit(w,"",1);
}
gx_dj_status gx_dj_render(gx_diag_journal*j,char*buf,size_t cap,size_t*required){
 gx_dj_status a=owner(j);if(a)return a;
 if(!output(j,required,sizeof *required,_Alignof(size_t)))return GX_DJ_ARG;
 if((!buf&&cap)||(buf&&(!output(j,buf,cap,1)||!apart(buf,cap,required,sizeof *required))))return GX_DJ_ARG;
 writer count={NULL,0,GX_DJ_TEXT_MAX,true};render(j,&count);
 if(!count.ok)return GX_DJ_RANGE; /* proof max length below public cap */
 if(cap<count.n){*required=count.n;return GX_DJ_NEED_SPACE;}
 if(!buf)return GX_DJ_ARG;
 writer w={buf,0,cap,true};render(j,&w);if(!w.ok||w.n!=count.n)abort();
 *required=w.n;return GX_DJ_OK;
}