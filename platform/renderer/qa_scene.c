#include "gx_render_contract.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static gx_render_vertex v[GX_RENDER_MAX_VERTICES];
static uint16_t idx[GX_RENDER_MAX_INDICES];
static uint8_t tex[GX_RENDER_TEXTURE_BYTES];
static gx_render_scene valid(void){
    for(unsigned i=0;i<GX_RENDER_MAX_VERTICES;i++)v[i]=(gx_render_vertex){{0.25f,0.2f,0.5f},{0,1},{1,1,1}};
    for(unsigned i=0;i<GX_RENDER_MAX_INDICES;i++)idx[i]=(uint16_t)(i%GX_RENDER_MAX_VERTICES);
    return (gx_render_scene){
        .abi=GX_RENDER_ABI,.vertex_count=GX_RENDER_MAX_VERTICES,.index_count=GX_RENDER_MAX_INDICES,
        .draw_count=8,.texture_width=128,.texture_height=128,.max_present_calls=36000,
        .vertices=v,.vertices_bytes=sizeof(v),.indices=idx,.indices_bytes=sizeof(idx),.rgba8=tex,.rgba8_bytes=sizeof(tex),
        .clip_from_model={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1},
        .draws={{0,192},{192,192},{384,192},{576,192},{768,192},{960,192},{1152,192},{1344,192}}
    };
}
static void refused(const gx_render_scene *s){
    gx_render_plan out;memset(&out,0xa5,sizeof out);gx_render_plan before;memcpy(&before,&out,sizeof out);
    assert(gx_render_check_scene(s)==GX_RENDER_REFUSED);
    assert(!gx_render_scene_plan(s,&out)&&!memcmp(&out,&before,sizeof out));
}
int main(void){
    gx_render_scene s=valid(),x;gx_render_plan p;
    assert(gx_render_check_scene(&s)==GX_RENDER_OK&&gx_render_scene_plan(&s,&p));
    assert(p.vertex_bytes==16384&&p.index_bytes==3072&&p.texture_bytes==65536&&p.pitch==512&&p.draw_count==8);
    x=s;x.vertex_count++;refused(&x);x=s;x.indices_bytes--;refused(&x);
    x=s;x.texture_width=127;refused(&x);x=s;x.texture_width=0;refused(&x);
    x=s;x.max_present_calls=36001;refused(&x);x=s;x.draw_count=9;refused(&x);
    x=s;x.draws[1].first_index--;refused(&x);x=s;x.draws[0].index_count=193;refused(&x);
    x=s;x.draws[7].index_count=189;refused(&x);x=s;x.rgba8=0;refused(&x);
    x=s;x.rgba8=(uint8_t*)x.vertices;x.rgba8_bytes=65536;refused(&x); /* overlap refused prior to dereference */
    x=s;x.clip_from_model[15]=0;refused(&x);x=s;x.clip_from_model[0]=NAN;refused(&x);
    idx[0]=GX_RENDER_MAX_VERTICES;refused(&s);idx[0]=0;
    v[0].uv[0]=NAN;refused(&s);v[0].uv[0]=0;
    v[0].position[0]=1.01f;refused(&s);v[0].position[0]=0.25f;
    v[0].tint[1]=INFINITY;refused(&s);v[0].tint[1]=1;
    x=s;x.vertex_count=3;x.vertices_bytes=3*sizeof(v[0]);x.index_count=3;x.indices_bytes=3*sizeof(idx[0]);
    x.draw_count=1;x.draws[0]=(gx_render_draw){0,3};x.texture_width=8;x.texture_height=8;x.rgba8_bytes=256;x.max_present_calls=1;
    assert(gx_render_scene_plan(&x,&p)&&p.vertex_bytes==96&&p.index_bytes==6&&p.texture_bytes==256&&p.pitch==32);
    puts("own scene contract: maximal/minimal exact spans, clip bounds, partition and invalid inputs verified");
    return 0;
}
