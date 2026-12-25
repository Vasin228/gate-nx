#include "gx_input.h"
#include <limits.h>
#include <string.h>
_Static_assert(sizeof(int16_t)==2&&sizeof(int32_t)==4&&sizeof(uint64_t)==8,"fixed input widths");
static bool range(const void *p,size_t n,size_t al){
 return p&&((uintptr_t)p%al)==0&&n<=UINTPTR_MAX-(uintptr_t)p;
}
static bool apart(const void *a,size_t an,const void *b,size_t bn){
 uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;return x+an<=y||y+bn<=x;
}
static bool config_ok(gx_input_config c){
 return c.left_deadzone<GX_INPUT_AXIS_MAX&&c.right_deadzone<GX_INPUT_AXIS_MAX&&!(c.enabled_buttons&~GX_INPUT_BUTTON_MASK);
}
static int32_t clamp_axis(int32_t x){return x>GX_INPUT_AXIS_MAX?GX_INPUT_AXIS_MAX:x< -GX_INPUT_AXIS_MAX? -GX_INPUT_AXIS_MAX:x;}
/* Exact integer sqrt floor, bounded inputs <= 2*(32767^2), no float/libm. */
static uint32_t isqrt(uint64_t x){
 uint64_t bit=UINT64_C(1)<<62,r=0;
 while(bit>x)bit>>=2;
 while(bit){if(x>=r+bit){x-=r+bit;r=(r>>1)+bit;}else r>>=1;bit>>=2;}
 return (uint32_t)r;
}
static gx_input_stick radial(int32_t rx,int32_t ry,uint16_t dz){
 int64_t x=clamp_axis(rx),y=clamp_axis(ry);
 uint64_t square=(uint64_t)(x*x+y*y),d=(uint64_t)dz*dz;
 gx_input_stick r={0,0};
 if(square<=d)return r;
 uint32_t root=isqrt(square),mag=root+((uint64_t)root*root<square);
 uint32_t capped=mag>GX_INPUT_AXIS_MAX?GX_INPUT_AXIS_MAX:mag;
 uint32_t scaled=(uint32_t)(((uint64_t)(capped-dz)*GX_INPUT_AXIS_MAX)/(GX_INPUT_AXIS_MAX-dz));
 /* ceil radial length denominator ensures normalized vector norm <=1. */
 r.x=(int16_t)((x*(int64_t)scaled)/(int64_t)mag);
 r.y=(int16_t)((y*(int64_t)scaled)/(int64_t)mag);
 return r;
}
static bool neutral(gx_input_stick s){return !s.x&&!s.y;}
gx_input_status gx_input_deadzone(int32_t x,int32_t y,uint16_t dz,gx_input_stick *out){
 if(!range(out,sizeof *out,_Alignof(gx_input_stick)))return GX_INPUT_BAD_ARG;
 if(dz>=GX_INPUT_AXIS_MAX)return GX_INPUT_BAD_CONFIG;
 *out=radial(x,y,dz);return GX_INPUT_OK;
}
gx_input_status gx_input_init(gx_input_state *s,gx_input_config c){
 if(!range(s,sizeof *s,_Alignof(gx_input_state)))return GX_INPUT_BAD_ARG;
 if(!config_ok(c))return GX_INPUT_BAD_CONFIG;
 memset(s,0,sizeof *s);s->config=c;s->live=true;return GX_INPUT_OK;
}
gx_input_status gx_input_can_frame(const gx_input_state *s,uint64_t frame,const gx_input_frame *out){
 if(!range(s,sizeof *s,_Alignof(gx_input_state))||!range(out,sizeof *out,_Alignof(gx_input_frame))||
    !apart(s,sizeof *s,out,sizeof *out))return GX_INPUT_BAD_ARG;
 if(!s->live||!config_ok(s->config))return GX_INPUT_NOT_LIVE;
 if(s->have_frame&&frame<=s->last_frame)return GX_INPUT_FRAME_ORDER;
 return GX_INPUT_OK;
}
gx_input_status gx_input_update(gx_input_state *s,uint64_t id,const gx_input_raw *p,gx_input_frame *out){
 gx_input_status e=gx_input_can_frame(s,id,out);if(e!=GX_INPUT_OK)return e;
 if(!range(p,sizeof *p,_Alignof(gx_input_raw))||!apart(p,sizeof *p,s,sizeof *s)||!apart(p,sizeof *p,out,sizeof *out))return GX_INPUT_BAD_ARG;
 gx_input_raw raw=*p;gx_input_frame f;memset(&f,0,sizeof f);
 const uint32_t source_mask=GX_INPUT_SOURCE_NO1|GX_INPUT_SOURCE_HANDHELD;
 bool geometry=!(raw.sources&~source_mask)&&raw.connected==(raw.sources!=0)&&(!raw.connected||raw.style!=0);
 bool connected=raw.connected&&geometry;
 const uint32_t sources=connected?raw.sources:0,style=connected?raw.style:0;
 uint64_t physical=connected?(raw.held&s->config.enabled_buttons):0;
 f.frame=id;f.sample_consistent=geometry;f.connected=connected;f.sources=sources;f.style=style;
 f.focused=raw.focused;f.suspended=raw.suspended;
 if(!raw.running)s->stopped=true;
 f.running=!s->stopped;
 f.connection_changed=connected!=s->was_connected;
 f.source_changed=sources!=s->previous_sources||style!=s->previous_style;
 f.active=f.running&&f.focused&&!f.suspended&&connected;
 if(!f.active){
  /* One release for all formerly active buttons, even if raw contains stale bits. */
  f.released=s->previous_held;s->blocked=0;s->block_l=false;s->block_r=false;
 }else{
  gx_input_stick l=radial(raw.lx,raw.ly,s->config.left_deadzone);
  gx_input_stick r=radial(raw.rx,raw.ry,s->config.right_deadzone);
  f.rebaselined=!s->was_active||f.source_changed||raw.rearm;
  if(f.rebaselined){
   /* Source/stick/focus reacquisition is not a new game press. */
   f.released=s->previous_held;s->blocked=physical;
   s->block_l=!neutral(l);s->block_r=!neutral(r);
  }else{
   uint64_t d=physical&~s->previous_raw,u=s->previous_raw&~physical;
   f.provider_edges_valid=true;
   f.provider_edges_match=((raw.down&s->config.enabled_buttons)==d)&&((raw.up&s->config.enabled_buttons)==u);
   s->blocked&=physical;f.held=physical&~s->blocked;
   f.pressed=f.held&~s->previous_held;f.released=s->previous_held&~f.held;
   if(s->block_l){if(neutral(l))s->block_l=false;}else f.left=l;
   if(s->block_r){if(neutral(r))s->block_r=false;}else f.right=r;
  }
 }
 s->previous_raw=physical;s->previous_held=f.held;s->was_active=f.active;
 s->was_connected=connected;s->previous_sources=sources;s->previous_style=style;
 s->last_frame=id;s->have_frame=true;*out=f;return GX_INPUT_OK;
}
