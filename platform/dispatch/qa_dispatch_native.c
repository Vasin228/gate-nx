#include "gx_dispatch.h"
/* Static link entry only, default inert and no backend/device/thread launched. */
static volatile bool link_only_enable;
static gx_dispatch state;
static gx_dp_provider_result own_read(void *ctx,gx_dp_request r,void *stage,size_t *actual,const atomic_bool *cancel){
    (void)ctx;if(atomic_load_explicit(cancel,memory_order_acquire)){*actual=0;return GX_DP_PROVIDER_CANCELLED;}
    for(size_t i=0;i<r.bytes;i++)((unsigned char*)stage)[i]=(unsigned char)(r.offset+i);
    *actual=r.bytes;return GX_DP_PROVIDER_OK;
}
int main(void){
    if(!link_only_enable)return 0;
    /* Same-thread init intentionally refused; calls retained only for link audit. */
    if(!gx_dispatch_init(&state,pthread_self(),own_read,NULL,1,1,32))return 1;
    gx_dp_ticket t={0};gx_dp_completion c={0};unsigned n=0;unsigned char data[4]={0};
    (void)gx_dispatch_submit(&state,(gx_dp_request){1,0,4},&t);
    (void)gx_dispatch_poll(&state,t,&c);(void)gx_dispatch_cancel(&state,t);
    (void)gx_dispatch_pump(&state,1,&n);(void)gx_dispatch_collect(&state,t,data,sizeof data,&c);
    (void)gx_dispatch_stop(&state);(void)gx_dispatch_worker_detach(&state);(void)gx_dispatch_shutdown(&state);return 0;
}
