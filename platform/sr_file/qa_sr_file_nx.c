#include "gx_sr_file_nx.h"
/* Link-only references to typed API. Never construct a fake FsFile or call
   any service, even if this inert main is accidentally executed. */
typedef struct {
    bool (*init)(gx_sr_file_nx*,FsFile*,uint64_t);
    gx_sr_backend_result (*read)(void*,uint64_t,void*,size_t,size_t*);
    gx_srf_result (*stat)(gx_sr_file_nx*,gx_srf_stats*);
    gx_srf_result (*retire)(gx_sr_file_nx*);
} nx_link_api;
static const volatile nx_link_api api={gx_srf_nx_init,gx_srf_nx_read,gx_srf_nx_stat,gx_srf_nx_retire};
int main(void){
    return !(api.init&&api.read&&api.stat&&api.retire);
}
