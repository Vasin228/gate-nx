/* Synthetic input/focus state tests only. */
#include "gx_input.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
static gx_input_raw sample(uint64_t held,uint32_t source,int32_t x,int32_t y){
 gx_input_raw a={0};a.held=held;a.sources=source;a.style=source?1:0;a.connected=source!=0;
 a.focused=true;a.running=true;a.lx=x;a.ly=y;return a;
}
static gx_input_frame go(gx_input_state*s,uint64_t id,gx_input_raw a){
 gx_input_frame f;memset(&f,0xcd,sizeof f);assert(gx_input_update(s,id,&a,&f)==GX_INPUT_OK&&f.frame==id);return f;
}
static void fixed_cases(void){
 gx_input_state s=GX_INPUT_STATE_INIT;gx_input_config c=GX_INPUT_DEFAULT_CONFIG;
 assert(gx_input_init(&s,c)==GX_INPUT_OK);
 gx_input_frame f=go(&s,0,sample(0,0,32000,32000));assert(!f.active&&!f.held&&!f.left.x&&!f.left.y);
 gx_input_raw a=sample(GX_BTN_A,GX_INPUT_SOURCE_NO1,20000,0);a.down=GX_BTN_A;
 f=go(&s,1,a);assert(f.active&&f.rebaselined&&f.connection_changed&&f.source_changed&&!f.held&&!f.pressed&&!f.left.x&&!f.provider_edges_valid);
 a.held|=GX_BTN_B;a.down=GX_BTN_B;
 f=go(&s,2,a);assert(f.held==GX_BTN_B&&f.pressed==GX_BTN_B&&!f.left.x&&f.provider_edges_valid&&f.provider_edges_match);
 a.held=GX_BTN_B;a.up=GX_BTN_A;a.down=0;a.lx=0;
 f=go(&s,3,a);assert(f.held==GX_BTN_B&&!f.pressed&&!f.released&&!f.left.x);
 a.held|=GX_BTN_A;a.down=GX_BTN_A;a.up=0;a.lx=32767;
 f=go(&s,4,a);assert(f.held==(GX_BTN_A|GX_BTN_B)&&f.pressed==GX_BTN_A&&f.left.x==32767);
 a.focused=false;f=go(&s,5,a);assert(!f.active&&f.connected&&f.released==(GX_BTN_A|GX_BTN_B)&&!f.held&&!f.left.x);
 f=go(&s,6,a);assert(!f.released);
 a.focused=true;f=go(&s,7,a);assert(f.active&&f.rebaselined&&!f.pressed&&!f.held&&!f.left.x);
 a.held=0;a.lx=0;f=go(&s,8,a);assert(!f.held&&!f.pressed&&!f.released);
 a.held=GX_BTN_X;a.down=GX_BTN_X;f=go(&s,9,a);assert(f.pressed==GX_BTN_X);
 a.connected=false;a.sources=0;a.style=0;f=go(&s,10,a);assert(!f.connected&&!f.active&&f.released==GX_BTN_X);
 f=go(&s,11,a);assert(!f.released);
 a=sample(GX_BTN_X,GX_INPUT_SOURCE_HANDHELD,0,0);f=go(&s,12,a);assert(f.rebaselined&&f.active&&!f.held&&!f.pressed);
 a.held=0;f=go(&s,13,a);assert(!f.held);
 a.held=GX_BTN_Y;a.down=GX_BTN_Y;f=go(&s,14,a);assert(f.pressed==GX_BTN_Y);
 a.sources=GX_INPUT_SOURCE_NO1;f=go(&s,15,a);assert(f.source_changed&&f.rebaselined&&f.released==GX_BTN_Y&&!f.pressed);
 a.held=0;go(&s,16,a);a.held=GX_BTN_L;a.down=0;f=go(&s,17,a);assert(f.pressed==GX_BTN_L&&f.provider_edges_valid&&!f.provider_edges_match);
 a.style=2;f=go(&s,18,a);assert(f.rebaselined&&f.released==GX_BTN_L);
 a.held=0;go(&s,19,a);a.held=GX_BTN_R;a.down=GX_BTN_R;go(&s,20,a);
 a.suspended=true;f=go(&s,21,a);assert(f.released==GX_BTN_R&&!f.active);
 a.suspended=false;f=go(&s,22,a);assert(f.rebaselined&&!f.pressed);
 a.held=0;go(&s,23,a);a.held=GX_BTN_ZL;a.down=GX_BTN_ZL;go(&s,24,a);
 a.rearm=true;f=go(&s,25,a);assert(f.rebaselined&&f.released==GX_BTN_ZL&&!f.pressed);
 a.rearm=false;a.sources=0;f=go(&s,26,a);assert(!f.sample_consistent&&!f.connected&&!f.active);
 a=sample(0,GX_INPUT_SOURCE_NO1,0,0);f=go(&s,27,a);assert(f.rebaselined);
 a.held=GX_BTN_PLUS;a.down=GX_BTN_PLUS;go(&s,28,a);
 a.running=false;f=go(&s,29,a);assert(!f.running&&!f.active&&f.released==GX_BTN_PLUS);
 a.running=true;f=go(&s,30,a);assert(!f.running&&!f.active&&!f.held&&!f.released);
 gx_input_state before=s;gx_input_frame out;memset(&out,0x55,sizeof out);gx_input_frame old=out;
 assert(gx_input_update(&s,30,&a,&out)==GX_INPUT_FRAME_ORDER&&!memcmp(&s,&before,sizeof s)&&!memcmp(&out,&old,sizeof out));
 assert(gx_input_update(&s,29,&a,&out)==GX_INPUT_FRAME_ORDER&&!memcmp(&s,&before,sizeof s)&&!memcmp(&out,&old,sizeof out));
 assert(gx_input_update(&s,31,NULL,&out)==GX_INPUT_BAD_ARG&&!memcmp(&s,&before,sizeof s)&&!memcmp(&out,&old,sizeof out));
 assert(gx_input_update(&s,31,&a,(gx_input_frame*)(void*)&s)==GX_INPUT_BAD_ARG&&!memcmp(&s,&before,sizeof s));
 assert(gx_input_update(&s,31,(const gx_input_raw*)(const void*)&out,&out)==GX_INPUT_BAD_ARG&&!memcmp(&out,&old,sizeof out));
 gx_input_config bad=c;bad.left_deadzone=32767;assert(gx_input_init(&s,bad)==GX_INPUT_BAD_CONFIG&&!memcmp(&s,&before,sizeof s));
 bad=c;bad.enabled_buttons=UINT64_MAX;assert(gx_input_init(&s,bad)==GX_INPUT_BAD_CONFIG&&!memcmp(&s,&before,sizeof s));
 assert(gx_input_init(&s,c)==GX_INPUT_OK);a=sample(0,GX_INPUT_SOURCE_NO1,0,0);go(&s,UINT64_MAX,a);
 assert(gx_input_update(&s,0,&a,&out)==GX_INPUT_FRAME_ORDER);
}
static uint64_t rng=UINT64_C(0xb72d19ec4f81a31d);
static uint32_t rnd(void){rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return (uint32_t)rng;}
static int64_t lim(int32_t x){return x>32767?32767:x< -32767? -32767:x;}
/* Separate reference uses binary-search ceiling sqrt, not core isqrt. */
static gx_input_stick refstick(int32_t xx,int32_t yy,unsigned dz){
 int64_t x=lim(xx),y=lim(yy);uint64_t q=(uint64_t)(x*x+y*y);gx_input_stick z={0,0};
 if(q<=(uint64_t)dz*dz)return z;
 uint64_t lo=1,hi=65536;while(lo<hi){uint64_t m=(lo+hi)/2;if(m*m>=q)hi=m;else lo=m+1;}
 uint64_t mag=lo,cap=mag<32767?mag:32767,scale=((cap-dz)*32767)/(32767-dz);
 z.x=(int16_t)(x*(int64_t)scale/(int64_t)mag);z.y=(int16_t)(y*(int64_t)scale/(int64_t)mag);return z;
}
static unsigned analog_cases(void){
 const uint16_t dzs[]={0,1,4096,16384,32766};unsigned n=0;
 for(unsigned d=0;d<sizeof dzs/sizeof dzs[0];d++){
  int old=-1;
  for(int x=0;x<=32767;x++){
   gx_input_stick o,e=refstick(x,0,dzs[d]);assert(gx_input_deadzone(x,0,dzs[d],&o)==GX_INPUT_OK&&o.x==e.x&&o.y==0&&o.x>=old);old=o.x;n++;
   assert(gx_input_deadzone(-x,0,dzs[d],&o)==GX_INPUT_OK&&o.x==-e.x&&o.y==0);n++;
  }
 }
 for(unsigned i=0;i<100000;i++){
  int32_t x=(int32_t)rnd(),y=(int32_t)rnd();if(i&1){x=(int32_t)(rnd()%65535)-32767;y=(int32_t)(rnd()%65535)-32767;}
  uint16_t d=(uint16_t)(rnd()%32767);gx_input_stick a,b=refstick(x,y,d);
  assert(gx_input_deadzone(x,y,d,&a)==GX_INPUT_OK&&a.x==b.x&&a.y==b.y);
  assert((int64_t)a.x*a.x+(int64_t)a.y*a.y<=INT64_C(32767)*32767);n++;
 }
 gx_input_stick a={7,9};assert(gx_input_deadzone(INT32_MIN,INT32_MAX,32767,&a)==GX_INPUT_BAD_CONFIG&&a.x==7&&a.y==9);
 return n;
}
typedef struct {bool held[20],blocked[20],was_active,stopped,lblock,rblock,was_connected;uint32_t sources,style;uint64_t raw;} ref;
static unsigned random_sequences(void){
 unsigned n=0,resets=0,loss=0,edge_bad=0;
 for(unsigned series=0;series<1000;series++){
  gx_input_config c={(uint16_t)(rnd()%32767),(uint16_t)(rnd()%32767),rnd()&GX_INPUT_BUTTON_MASK};
  gx_input_state s=GX_INPUT_STATE_INIT;assert(gx_input_init(&s,c)==GX_INPUT_OK);ref m={0};
  uint64_t last=0;
  for(unsigned k=0;k<128;k++){
   gx_input_raw a=sample((uint64_t)rnd()&GX_INPUT_BUTTON_MASK,(rnd()%16==0)?0:((rnd()%8==0)?2:1),(int32_t)(rnd()%65535)-32767,(int32_t)(rnd()%65535)-32767);
   a.style=a.connected?(1u<<(rnd()%8==0)):0;a.focused=rnd()%7!=0;a.suspended=rnd()%15==0;a.running=k<127;a.rearm=rnd()%23==0;
   a.rx=(int32_t)(rnd()%65535)-32767;a.ry=(int32_t)(rnd()%65535)-32767;
   if(rnd()%19==0)a.sources|=8;
   if(rnd()%37==0)a.style=0;
   a.down=a.held&~last;a.up=last&~a.held;if(rnd()%11==0)a.down^=GX_BTN_A;last=a.held;
   bool good=!(a.sources&~3u)&&(a.connected==(a.sources!=0))&&(!a.connected||a.style!=0);
   bool conn=good&&a.connected;uint32_t sources=conn?a.sources:0,style=conn?a.style:0;uint64_t now=conn?(a.held&c.enabled_buttons):0;
   if(!a.running)m.stopped=true;
   bool active=!m.stopped&&a.focused&&!a.suspended&&conn,changed=sources!=m.sources||style!=m.style;
   bool reset=active&&(!m.was_active||changed||a.rearm);uint64_t held=0,down=0,up=0;
   gx_input_stick l={0,0},r={0,0};bool ep=active&&!reset,em=((a.down&c.enabled_buttons)==(now&~m.raw))&&((a.up&c.enabled_buttons)==(m.raw&~now));
   for(unsigned j=0;j<20;j++){
    uint64_t bit=UINT64_C(1)<<j;bool h=false;
    if(!active)m.blocked[j]=false;
    else if(reset)m.blocked[j]=(now&bit)!=0;
    else if(!(now&bit))m.blocked[j]=false;
    else if(!m.blocked[j])h=true;
    if(h)held|=bit;
    if(h&&!m.held[j])down|=bit;
    if(!h&&m.held[j])up|=bit;
    m.held[j]=h;
   }
   if(!active){m.lblock=false;m.rblock=false;}
   else{
    gx_input_stick x=refstick(a.lx,a.ly,c.left_deadzone),y=refstick(a.rx,a.ry,c.right_deadzone);
    bool xn=!x.x&&!x.y,yn=!y.x&&!y.y;
    if(reset){m.lblock=!xn;m.rblock=!yn;}
    else{
     if(m.lblock){if(xn)m.lblock=false;}else l=x;
     if(m.rblock){if(yn)m.rblock=false;}else r=y;
    }
   }
   gx_input_frame f=go(&s,k,a);
   assert(f.active==active&&f.connected==conn&&f.sample_consistent==good&&f.focused==a.focused&&f.running==!m.stopped&&f.suspended==a.suspended);
   assert(f.sources==sources&&f.style==style&&f.rebaselined==reset&&f.source_changed==changed&&f.connection_changed==(conn!=m.was_connected));
   assert(f.held==held&&f.pressed==down&&f.released==up&&!(f.pressed&f.released)&&!(f.pressed&~f.held)&&!(f.released&f.held));
   assert(f.left.x==l.x&&f.left.y==l.y&&f.right.x==r.x&&f.right.y==r.y);
   assert(f.provider_edges_valid==ep&&f.provider_edges_match==(ep&&em));
   resets+=reset;loss+=!active&&up!=0;edge_bad+=ep&&!em;n++;
   m.was_active=active;m.was_connected=conn;m.sources=sources;m.style=style;m.raw=now;
  }
 }
 printf("RANDOM %u frames resets=%u release_on_gate=%u provider_edge_mismatches=%u\n",n,resets,loss,edge_bad);return n;
}
int main(void){
 fixed_cases();unsigned a=analog_cases(),r=random_sequences();
 printf("INPUT PASS fixed lifecycle and refusals, analog=%u random=%u\n",a,r);return 0;
}
