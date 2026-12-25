#include "gx_sr_file_nx.h"
#include <switch/result.h>
#include <string.h>
static bool range(const void *p,size_t n){return !n||(p&&(uintptr_t)p<=UINTPTR_MAX-n);}
static bool separate(const void *a,size_t na,const void *b,size_t nb){
    return range(a,na)&&range(b,nb)&&(!na||!nb||(uintptr_t)a+na<=(uintptr_t)b||(uintptr_t)b+nb<=(uintptr_t)a);
}
static bool aligned(const void *p,size_t n,size_t al){return p&&range(p,n)&&!( (uintptr_t)p%al );}
static bool valid(const gx_sr_file_nx *s){
    return aligned(s,sizeof *s,_Alignof(gx_sr_file_nx))&&s->self==s&&
           aligned(s->borrowed.file,sizeof(FsFile),_Alignof(FsFile))&&separate(s,sizeof *s,s->borrowed.file,sizeof(FsFile));
}
static bool output(const gx_sr_file_nx *s,const void *p,size_t n,size_t al){
    return aligned(p,n,al)&&separate(s,sizeof *s,p,n)&&separate(s->borrowed.file,sizeof(FsFile),p,n);
}
static gx_srf_io_result nx_size(void *v,uint64_t *size){
    gx_srf_nx_borrow *b=v;b->size_reply=-1;
    Result r=fsFileGetSize(b->file,&b->size_reply);
    if(R_FAILED(r))return GX_SRF_IO_AMBIGUOUS; /* no undocumented status/lifetime inference */
    if(b->size_reply<0)return GX_SRF_IO_AMBIGUOUS;
    *size=(uint64_t)b->size_reply;return GX_SRF_IO_OK;
}
static gx_srf_io_result nx_read(void *v,uint64_t off,void *stage,size_t n,size_t *actual){
    gx_srf_nx_borrow *b=v;b->read_reply=0;
    /* Core already validates exact bounded signed range; repeat narrow guard. */
    if(off>INT64_MAX||!n||n>GX_SR_MAX_READ||n>(uint64_t)INT64_MAX-off)return GX_SRF_IO_ERROR;
    Result r=fsFileRead(b->file,(s64)off,stage,(u64)n,FsReadOption_None,&b->read_reply);
    if(R_FAILED(r))return GX_SRF_IO_AMBIGUOUS;
    if(b->read_reply>n)return GX_SRF_IO_AMBIGUOUS;
    *actual=(size_t)b->read_reply;return GX_SRF_IO_OK;
}
bool gx_srf_nx_init(gx_sr_file_nx *s,FsFile *file,uint64_t expected){
    if(!aligned(s,sizeof *s,_Alignof(gx_sr_file_nx))||s->self||
       !aligned(file,sizeof *file,_Alignof(FsFile))||!separate(s,sizeof *s,file,sizeof *file))return false;
    gx_srf_ops ops={nx_size,nx_read};
    if(!gx_srf_init(&s->core,expected,ops,&s->borrowed))return false;
    memset(&s->borrowed,0,sizeof s->borrowed);s->borrowed.file=file;s->self=s;return true;
}
gx_sr_backend_result gx_srf_nx_read(void *v,uint64_t off,void *stage,size_t n,size_t *actual){
    gx_sr_file_nx *s=v;if(!valid(s))return GX_SR_BACKEND_IO;
    gx_srf_stats m;
    if(gx_srf_stat(&s->core,&m)!=GX_SRF_SNAPSHOT)return GX_SR_BACKEND_IO;
    if(m.phase==GX_SRF_POISON)return GX_SR_BACKEND_AMBIGUOUS;
    if(!output(s,stage,n,1)||!output(s,actual,sizeof *actual,_Alignof(size_t))||
       !separate(stage,n,actual,sizeof *actual))return GX_SR_BACKEND_IO;
    return gx_srf_read(&s->core,off,stage,n,actual);
}
gx_srf_result gx_srf_nx_stat(gx_sr_file_nx *s,gx_srf_stats *snapshot){
    if(!valid(s)||!output(s,snapshot,sizeof *snapshot,_Alignof(gx_srf_stats)))return GX_SRF_REJECT;
    return gx_srf_stat(&s->core,snapshot);
}
gx_srf_result gx_srf_nx_retire(gx_sr_file_nx *s){
    if(!valid(s))return GX_SRF_REJECT;
    return gx_srf_retire(&s->core);
}
