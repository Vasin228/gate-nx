/* Link-only ordinary application entry point. NEVER launched by this work. */
#include "gx_input_nx.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 gx_input_nx input=GX_INPUT_NX_INIT;
 gx_input_config cfg=GX_INPUT_DEFAULT_CONFIG;
 if(gx_input_nx_init(&input,cfg)!=GX_INPUT_OK)return 1;
 gx_input_frame f;
 for(uint64_t i=0;i<4;i++){
  assert(gx_input_nx_poll(&input,i,false,&f)==GX_INPUT_OK);
  assert(!(f.pressed&f.released)&&!(f.pressed&~f.held)&&!(f.released&f.held));
  if(!f.running)break;
 }
 gx_input_nx_close(&input);puts("own input native link-only entry");return 0;
}
