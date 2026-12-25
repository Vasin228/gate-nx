#include "gx_app_nx.h"
/* Static link entry only; default inert, no NRO, game, device or real FS. */
static volatile bool link_only_enable;
static FsFileSystem *volatile caller_owned_fs;
static const uint8_t domain[16]={0x47,0x58,0x01};
static unsigned char data[16]={0};
int main(void){
    if(!link_only_enable)return 0;
    FsFileSystem *fs=caller_owned_fs;gx_input_config cfg=GX_INPUT_DEFAULT_CONFIG;
    if(gx_app_nx_start(cfg,fs,fs?domain:NULL)!=GX_APP_FRAME)return 1;
    gx_app_frame frame={0};size_t n=0;uint64_t g=0;
    if(gx_app_nx_step(0,false,&frame)==GX_APP_FRAME){
        (void)gx_app_nx_submit(0,data,1);
        gx_save_result r=gx_app_nx_load(0,data,sizeof data,&n,&g);
        if(r==GX_SAVE_OK||r==GX_SAVE_RECOVERED)(void)gx_app_nx_store(0,data,n,&g);
    }
    /* Branch retained for static link, never enabled. Real caller must pump
       while DRAINING and retain static audio on FAULT. */
    return gx_app_nx_shutdown()==GX_APP_DONE?0:2;
}
