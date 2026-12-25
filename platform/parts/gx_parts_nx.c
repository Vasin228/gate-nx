#include "gx_parts_nx.h"
#include <string.h>
#define ROOT "/gate-nx-owned-parts/"
_Static_assert(sizeof(ROOT)+GX_PART_NAME_MAX<=FS_MAX_PATH,"path capacity");
_Static_assert(ATOMIC_BOOL_LOCK_FREE==2,"cancel token lock-free");
static bool cv(const gx_parts_nx *s){return s&&s->fs;}
static bool key(unsigned h,unsigned i){return h<GX_PART_HANDLES&&i<GX_PARTS_MAX;}
static bool open_ro(void *p,unsigned h,unsigned i,const char *name){
    gx_parts_nx *s=p;if(!cv(s)||!key(h,i)||s->live[h][i]||!name)return false;
    size_t n=0;while(n<=GX_PART_NAME_MAX&&name[n])n++;
    if(n>GX_PART_NAME_MAX||!gx_parts_name_ok(name,n))return false;
    char path[sizeof ROOT+GX_PART_NAME_MAX];memcpy(path,ROOT,sizeof ROOT-1);memcpy(path+sizeof ROOT-1,name,n+1);
    FsDirEntryType type;
    if(R_FAILED(fsFsGetEntryType(s->fs,path,&type))||type!=FsDirEntryType_File)return false;
    if(R_FAILED(fsFsOpenFile(s->fs,path,FsOpenMode_Read,&s->files[h][i])))return false;
    s->live[h][i]=true;return true;
}
static bool size_ro(void *p,unsigned h,unsigned i,uint64_t *out){
    gx_parts_nx *s=p;if(!cv(s)||!key(h,i)||!s->live[h][i]||!out)return false;
    s64 len=-1;if(R_FAILED(fsFileGetSize(&s->files[h][i],&len))||len<0)return false;*out=(uint64_t)len;return true;
}
static bool read_ro(void *p,unsigned h,unsigned i,uint64_t off,void *dst,size_t bytes,size_t *actual){
    gx_parts_nx *s=p;if(!cv(s)||!key(h,i)||!s->live[h][i]||off>INT64_MAX||!dst||!bytes||bytes>GX_PART_READ_MAX||bytes>(uint64_t)INT64_MAX-off||!actual)return false;
    u64 got=0;Result r=fsFileRead(&s->files[h][i],(s64)off,dst,bytes,FsReadOption_None,&got);
    if(R_FAILED(r)||got>bytes)return false;
    *actual=(size_t)got;return true;
}
static void close_ro(void *p,unsigned h,unsigned i){
    gx_parts_nx *s=p;if(cv(s)&&key(h,i)&&s->live[h][i]){fsFileClose(&s->files[h][i]);s->live[h][i]=false;}
}
static bool disjoint(const void *a,size_t na,const void *b,size_t nb){
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    if(!na||!nb)return true;
    return a&&b&&x<=UINTPTR_MAX-na&&y<=UINTPTR_MAX-nb&&(x+na<=y||y+nb<=x);
}
static bool outside(const gx_parts_nx *s,const void *p,size_t n){
    return disjoint(s,sizeof *s,p,n)&&(!s->fs||disjoint(s->fs,sizeof *s->fs,p,n));
}
bool gx_parts_nx_init(gx_parts_nx *s,FsFileSystem *fs,uint64_t domain,const gx_part_spec *p,unsigned n){
    if(!s||s->core.self||s->fs||!fs||!p||!domain||!n||n>GX_PARTS_MAX||(uintptr_t)p%_Alignof(gx_part_spec)||
       !disjoint(s,sizeof *s,fs,sizeof *fs)||!disjoint(s,sizeof *s,p,n*sizeof *p)||!disjoint(fs,sizeof *fs,p,n*sizeof *p))return false;
    for(unsigned i=0;i<n;i++)if(!disjoint(s,sizeof *s,p[i].name,p[i].name_bytes)||!disjoint(fs,sizeof *fs,p[i].name,p[i].name_bytes))return false;
    gx_part_provider ops={open_ro,size_ro,read_ro,close_ro};
    if(!gx_parts_init(&s->core,ops,s,domain,p,n))return false;
    s->fs=fs;return true;
}
gx_part_result gx_parts_nx_open(gx_parts_nx *s,gx_part_handle *out){return cv(s)&&outside(s,out,sizeof *out)?gx_parts_open(&s->core,out):GX_PART_REJECT;}
gx_part_result gx_parts_nx_size(gx_parts_nx *s,gx_part_handle h,uint64_t *out){return cv(s)&&outside(s,out,sizeof *out)?gx_parts_size(&s->core,h,out):GX_PART_REJECT;}
gx_part_result gx_parts_nx_read(gx_parts_nx *s,gx_part_handle h,uint64_t off,void *dst,size_t bytes,size_t *got,const gx_part_cancel *cancel){
    if(!cv(s)||bytes>GX_PART_READ_MAX||!outside(s,dst,bytes)||!outside(s,got,sizeof *got)||(cancel&&!outside(s,cancel,sizeof *cancel)))return GX_PART_REJECT;
    return gx_parts_read(&s->core,h,off,dst,bytes,got,cancel);
}
gx_part_result gx_parts_nx_close(gx_parts_nx *s,gx_part_handle h){return cv(s)?gx_parts_close(&s->core,h):GX_PART_REJECT;}
gx_part_result gx_parts_nx_shutdown(gx_parts_nx *s){return cv(s)?gx_parts_shutdown(&s->core):GX_PART_REJECT;}
