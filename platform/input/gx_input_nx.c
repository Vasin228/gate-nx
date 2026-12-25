#include "gx_input_nx.h"
#include <stdint.h>
_Static_assert(JOYSTICK_MAX==GX_INPUT_AXIS_MAX&&JOYSTICK_MIN==-GX_INPUT_AXIS_MAX,"native Q15 geometry");
_Static_assert(ATOMIC_BOOL_LOCK_FREE==2,"callback flags lock-free");
static uint64_t buttons(u64 b){
 uint64_t r=0;
#define MAP(H,G) do{if(b&(u64)(H))r|=(uint64_t)(G);}while(0)
 MAP(HidNpadButton_A,GX_BTN_A);MAP(HidNpadButton_B,GX_BTN_B);
 MAP(HidNpadButton_X,GX_BTN_X);MAP(HidNpadButton_Y,GX_BTN_Y);
 MAP(HidNpadButton_StickL,GX_BTN_LSTICK);MAP(HidNpadButton_StickR,GX_BTN_RSTICK);
 MAP(HidNpadButton_L,GX_BTN_L);MAP(HidNpadButton_R,GX_BTN_R);
 MAP(HidNpadButton_ZL,GX_BTN_ZL);MAP(HidNpadButton_ZR,GX_BTN_ZR);
 MAP(HidNpadButton_Plus,GX_BTN_PLUS);MAP(HidNpadButton_Minus,GX_BTN_MINUS);
 MAP(HidNpadButton_Left,GX_BTN_LEFT);MAP(HidNpadButton_Up,GX_BTN_UP);
 MAP(HidNpadButton_Right,GX_BTN_RIGHT);MAP(HidNpadButton_Down,GX_BTN_DOWN);
 MAP(HidNpadButton_LeftSL,GX_BTN_LSL);MAP(HidNpadButton_LeftSR,GX_BTN_LSR);
 MAP(HidNpadButton_RightSL,GX_BTN_RSL);MAP(HidNpadButton_RightSR,GX_BTN_RSR);
#undef MAP
 return r;
}
static void on_applet(AppletHookType type,void *arg){
 gx_input_nx *ctx=arg;
 if(type==AppletHookType_OnFocusState||type==AppletHookType_OnResume)
  atomic_store_explicit(&ctx->rearm,true,memory_order_release);
 if(type==AppletHookType_OnExitRequest){
  atomic_store_explicit(&ctx->exit_requested,true,memory_order_release);
  atomic_store_explicit(&ctx->rearm,true,memory_order_release);
 }
}
gx_input_status gx_input_nx_init(gx_input_nx *ctx,gx_input_config config){
 if(!ctx||ctx->live)return GX_INPUT_BAD_ARG;
 if(appletGetAppletType()!=AppletType_Application)return GX_INPUT_NOT_LIVE;
 gx_input_status r=gx_input_init(&ctx->core,config);if(r!=GX_INPUT_OK)return r;
 atomic_init(&ctx->rearm,true);atomic_init(&ctx->exit_requested,false);
 padConfigureInput(1,HidNpadStyleSet_NpadStandard);
 padInitializeDefault(&ctx->pad);
 ctx->live=true;appletHook(&ctx->hook,on_applet,ctx);return GX_INPUT_OK;
}
gx_input_status gx_input_nx_poll(gx_input_nx *ctx,uint64_t frame,bool suspended,gx_input_frame *out){
 if(!ctx||!ctx->live)return GX_INPUT_NOT_LIVE;
 /* Reject out aliases to entire adapter (pad/hook too) before OS polling. */
 uintptr_t a=(uintptr_t)ctx,b=(uintptr_t)out;
 if(!out||sizeof *ctx>UINTPTR_MAX-a||sizeof *out>UINTPTR_MAX-b||
    !(a+sizeof *ctx<=b||b+sizeof *out<=a))return GX_INPUT_BAD_ARG;
 gx_input_status r=gx_input_can_frame(&ctx->core,frame,out);if(r!=GX_INPUT_OK)return r;
 gx_input_raw raw={0};
 raw.running=!ctx->core.stopped&&appletMainLoop()&&!atomic_load_explicit(&ctx->exit_requested,memory_order_acquire);
 AppletFocusState focus=appletGetFocusState();
 raw.focused=focus==AppletFocusState_InFocus;
 raw.suspended=suspended||focus==AppletFocusState_Background;
 raw.rearm=atomic_exchange_explicit(&ctx->rearm,false,memory_order_acq_rel);
 if(raw.running){
  padUpdate(&ctx->pad);
  raw.connected=padIsConnected(&ctx->pad);
  if(padIsNpadActive(&ctx->pad,HidNpadIdType_No1))raw.sources|=GX_INPUT_SOURCE_NO1;
  if(padIsNpadActive(&ctx->pad,HidNpadIdType_Handheld))raw.sources|=GX_INPUT_SOURCE_HANDHELD;
  raw.style=padGetStyleSet(&ctx->pad);
  raw.held=buttons(padGetButtons(&ctx->pad));raw.down=buttons(padGetButtonsDown(&ctx->pad));raw.up=buttons(padGetButtonsUp(&ctx->pad));
  HidAnalogStickState l=padGetStickPos(&ctx->pad,0),rr=padGetStickPos(&ctx->pad,1);
  raw.lx=l.x;raw.ly=l.y;raw.rx=rr.x;raw.ry=rr.y;
 }
 /* If a resume/exit hook arrived during polling, invalidate immediately.
  * Ordinary applet event processing is single-owner by contract. */
 if(atomic_exchange_explicit(&ctx->rearm,false,memory_order_acq_rel))raw.rearm=true;
 if(atomic_load_explicit(&ctx->exit_requested,memory_order_acquire))raw.running=false;
 return gx_input_update(&ctx->core,frame,&raw,out);
}
void gx_input_nx_close(gx_input_nx *ctx){
 if(!ctx||!ctx->live)return;
 appletUnhook(&ctx->hook);ctx->live=false;ctx->core.live=false;
}
