/* Actual public renderer C ABI bindings. No SDK calls/stubs here. */
#include "gx_app_renderer.h"
static gx_render_result op_open(void *c,const gx_render_scene*s){(void)c;return gx_render_open(s);}
static gx_render_result op_submit(void*c,uint32_t gate){(void)c;return gx_render_submit(gate);}
static gx_render_result op_poll(void*c){(void)c;return gx_render_poll();}
static gx_render_result op_present(void*c){(void)c;return gx_render_present();}
static gx_render_result op_begin(void*c){(void)c;return gx_render_retire_begin();}
static gx_render_result op_retire(void*c){(void)c;return gx_render_retire_poll();}
static gx_render_result op_close(void*c){(void)c;return gx_render_close();}
static gx_render_result op_snapshot(void*c,gx_render_snapshot*out){(void)c;return gx_render_get_snapshot(out);}
gx_ar_renderer gx_ar_public_renderer(void){
    return (gx_ar_renderer){GX_AR_PROVIDER_NATIVE,op_open,op_submit,op_poll,op_present,op_begin,op_retire,op_close,op_snapshot};
}
