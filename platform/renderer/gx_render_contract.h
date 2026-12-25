#ifndef GX_RENDER_CONTRACT_H
#define GX_RENDER_CONTRACT_H
#include "gx_renderer.h"
#define GX_RENDER_TEXTURE_BYTES (GX_RENDER_MAX_TEXTURE*GX_RENDER_MAX_TEXTURE*4u)
#define GX_RENDER_SMALL 65536u
#define GX_RENDER_IMAGE_CAP (8u*1024u*1024u)
#define GX_RENDER_UBO_OFF 0u
#define GX_RENDER_VERT_OFF 256u
#define GX_RENDER_INDEX_OFF (GX_RENDER_VERT_OFF+GX_RENDER_MAX_VERTICES*32u)
#define GX_RENDER_IMAGE_DESC_OFF (GX_RENDER_INDEX_OFF+GX_RENDER_MAX_INDICES*2u)
#define GX_RENDER_SAMPLER_DESC_OFF (GX_RENDER_IMAGE_DESC_OFF+32u)
typedef struct {
    uint32_t vertex_count,index_count,draw_count,texture_width,texture_height,
        vertex_bytes,index_bytes,texture_bytes,pitch,max_present_calls;
    gx_render_draw draws[GX_RENDER_MAX_DRAWS];
} gx_render_plan;
int gx_render_scene_plan(const gx_render_scene *scene,gx_render_plan *out);
int gx_render_regions_disjoint(const void *p,size_t n,const void *q,size_t m);
#endif
