/* Project-authored bounded own-resource contract; no native API, no file access. */
#include "gx_render_contract.h"
#include <float.h>
#include <math.h>
#include <string.h>
_Static_assert(sizeof(float)==4&&FLT_RADIX==2&&FLT_MANT_DIG==24&&sizeof(gx_render_vertex)==32,"fixed vertex data format");
_Static_assert(GX_RENDER_VERT_OFF+GX_RENDER_MAX_VERTICES*32u<=GX_RENDER_INDEX_OFF&&
    GX_RENDER_INDEX_OFF+GX_RENDER_MAX_INDICES*2u<=GX_RENDER_IMAGE_DESC_OFF&&
    GX_RENDER_SAMPLER_DESC_OFF+32u<=GX_RENDER_SMALL,"data partition");
_Static_assert(GX_RENDER_TEXTURE_BYTES<=GX_RENDER_SMALL,"texture staging cap");
static int valid_span(const void *p,size_t n,size_t align){
    uintptr_t a=(uintptr_t)p;
    return a&&n&&align&&!(a&(align-1))&&n<=UINTPTR_MAX-a;
}
int gx_render_regions_disjoint(const void *p,size_t n,const void *q,size_t m){
    if(!valid_span(p,n,1)||!valid_span(q,m,1))return 0;
    uintptr_t a=(uintptr_t)p,b=(uintptr_t)q;
    return a+n<=b||b+m<=a;
}
static int valid_num(float f,float lo,float hi){return isfinite(f)&&f>=lo&&f<=hi;}
int gx_render_scene_plan(const gx_render_scene *s,gx_render_plan *out){
    if(!valid_span(s,sizeof(*s),_Alignof(gx_render_scene))||
       !valid_span(out,sizeof(*out),_Alignof(gx_render_plan))||
       !gx_render_regions_disjoint(s,sizeof(*s),out,sizeof(*out)))return 0;
    if(s->abi!=GX_RENDER_ABI||!s->vertex_count||s->vertex_count>GX_RENDER_MAX_VERTICES||
       !s->index_count||s->index_count>GX_RENDER_MAX_INDICES||s->index_count%3u||
       !s->draw_count||s->draw_count>GX_RENDER_MAX_DRAWS||
       !s->max_present_calls||s->max_present_calls>GX_RENDER_MAX_PRESENTS||
       s->texture_width<8||s->texture_height<8||s->texture_width>GX_RENDER_MAX_TEXTURE||
       s->texture_height>GX_RENDER_MAX_TEXTURE||(s->texture_width&7u)||(s->texture_height&7u))return 0;
    gx_render_plan p={0};
    p.vertex_count=s->vertex_count;p.index_count=s->index_count;p.draw_count=s->draw_count;
    p.texture_width=s->texture_width;p.texture_height=s->texture_height;p.pitch=s->texture_width*4u;
    p.texture_bytes=p.pitch*p.texture_height;p.vertex_bytes=p.vertex_count*sizeof(gx_render_vertex);
    p.index_bytes=p.index_count*sizeof(uint16_t);p.max_present_calls=s->max_present_calls;
    if(s->vertices_bytes!=p.vertex_bytes||s->indices_bytes!=p.index_bytes||s->rgba8_bytes!=p.texture_bytes||
       !valid_span(s->vertices,s->vertices_bytes,_Alignof(gx_render_vertex))||
       !valid_span(s->indices,s->indices_bytes,_Alignof(uint16_t))||
       !valid_span(s->rgba8,s->rgba8_bytes,1))return 0;
    const void *buf[5]={s,out,s->vertices,s->indices,s->rgba8};
    const size_t size[5]={sizeof(*s),sizeof(*out),s->vertices_bytes,s->indices_bytes,s->rgba8_bytes};
    for(uint32_t i=0;i<5;i++)for(uint32_t j=0;j<i;j++)
        if(!gx_render_regions_disjoint(buf[i],size[i],buf[j],size[j]))return 0;
    uint32_t at=0;
    for(uint32_t i=0;i<p.draw_count;i++){
        gx_render_draw d=s->draws[i];
        if(d.first_index!=at||!d.index_count||d.index_count%3u||d.index_count>p.index_count-at)return 0;
        p.draws[i]=d;at+=d.index_count;
    }
    if(at!=p.index_count)return 0;
    for(uint32_t i=0;i<p.index_count;i++)if(s->indices[i]>=p.vertex_count)return 0;
    for(uint32_t i=0;i<16;i++)if(!valid_num(s->clip_from_model[i],-64.0f,64.0f))return 0;
    for(uint32_t i=0;i<p.vertex_count;i++){
        const gx_render_vertex*v=s->vertices+i;
        for(uint32_t j=0;j<3;j++)
            if(!valid_num(v->position[j],-16.0f,16.0f)||!valid_num(v->tint[j],0.0f,1.0f))return 0;
        for(uint32_t j=0;j<2;j++)if(!valid_num(v->uv[j],0.0f,1.0f))return 0;
        /* For this bounded diagnostic ABI, only vertices inside a finite
         * project clip volume with positive W are permitted. Shader may
         * round differently; no pixel-perfect CPU/GPU equivalence claimed. */
        double clip[4]={0};
        for(uint32_t row=0;row<4;row++){
            for(uint32_t col=0;col<3;col++)clip[row]+=(double)s->clip_from_model[col*4+row]*v->position[col];
            clip[row]+=s->clip_from_model[12+row];
        }
        /* Require margin versus clip planes and hard upper W bound. */
        if(clip[3]<0.25||clip[3]>8.0||fabs(clip[0])>0.95*clip[3]||
           fabs(clip[1])>0.95*clip[3]||clip[2]<0.05*clip[3]||clip[2]>0.95*clip[3])return 0;
    }
    *out=p;return 1;
}
gx_render_result gx_render_check_scene(const gx_render_scene *scene){
    gx_render_plan plan;
    return gx_render_scene_plan(scene,&plan)?GX_RENDER_OK:GX_RENDER_REFUSED;
}
