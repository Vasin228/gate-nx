#include "gx_save_nx.h"
/* Static link entry only; default inert, not an NRO or hardware test.
   No filesystem acquisition/mount. Actual caller must supply exclusive domain. */
static volatile bool link_only_enable;
static FsFileSystem *volatile caller_owned_fs;
static gx_save_nx ctx;
static const uint8_t synthetic_id[16]={0x47,0x58,0x01};
static unsigned char buf[16]={0};
int main(void){
    if(!link_only_enable)return 0;
    FsFileSystem *fs=caller_owned_fs;if(!fs||gx_save_crc32(buf,0)!=0)return 1;
    size_t n=0;uint64_t g=0;
    if(gx_save_nx_open(&ctx,fs,synthetic_id,false)!=GX_SAVE_OK)return 1;
    gx_save_result r=gx_save_nx_load(&ctx,buf,sizeof buf,&n,&g);
    if(r==GX_SAVE_EMPTY||r==GX_SAVE_OK||r==GX_SAVE_RECOVERED)return gx_save_nx_store(&ctx,buf,n,&g)==GX_SAVE_OK?0:2;
    return 3;
}
