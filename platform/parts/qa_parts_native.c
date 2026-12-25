#include "gx_parts_nx.h"
/* Static link entry only, default inert and no FsFileSystem acquisition. */
static volatile bool link_only_enable;
static FsFileSystem *volatile caller_owned_fs;
static gx_parts_nx state;
static const gx_part_spec synthetic[]={{"one.bin",7,11},{"two.bin",7,19}};
static unsigned char data[32];
static gx_part_cancel cancel;
int main(void){
    if(!link_only_enable)return 0;
    FsFileSystem *fs=caller_owned_fs;
    if(!fs||!gx_parts_nx_init(&state,fs,1,synthetic,2))return 1;
    gx_part_handle h;uint64_t size=0;size_t got=0;gx_part_cancel_init(&cancel);
    if(gx_parts_nx_open(&state,&h)!=GX_PART_OK)return 2;
    (void)gx_parts_nx_size(&state,h,&size);
    (void)gx_parts_nx_read(&state,h,0,data,sizeof data,&got,&cancel);
    gx_part_cancel_request(&cancel);(void)gx_parts_nx_close(&state,h);(void)gx_parts_nx_shutdown(&state);return 0;
}
