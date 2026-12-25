#include "gx_save_nx.h"
#include <string.h>
#define ROOT_DIR "/gate-nx-owned-v1"
static const char *const paths[2]={ROOT_DIR "/a.bin",ROOT_DIR "/b.bin"};
static bool cv(const gx_save_nx *s){return s&&s->self==s&&s->fs;}
static bool eqname(const FsDirectoryEntry *e,const char *name){
    size_t n=strlen(name);return n<sizeof e->name&&!memcmp(e->name,name,n)&&e->name[n]==0;
}
static bool list_exact(FsFileSystem *fs,const char *path,unsigned expected){
    FsDir d;FsDirectoryEntry e[2];s64 count=-1,got=-1,tail=-1;unsigned mask=0;bool ok=false;
    if(R_FAILED(fsFsOpenDirectory(fs,path,FsDirOpenMode_ReadDirs|FsDirOpenMode_ReadFiles,&d)))return false;
    if(R_FAILED(fsDirGetEntryCount(&d,&count))||count!=(s64)expected)goto done;
    if(!expected){
        memset(e,0,sizeof e);
        if(R_SUCCEEDED(fsDirRead(&d,&tail,1,e))&&tail==0)ok=true;
        goto done;
    }
    memset(e,0,sizeof e);
    if(R_FAILED(fsDirRead(&d,&got,expected,e))||got!=(s64)expected)goto done;
    if(expected==1){ok=e[0].type==FsDirEntryType_Dir&&eqname(&e[0],"gate-nx-owned-v1");}
    else if(expected==2){
        for(unsigned i=0;i<2;i++){
            if(e[i].type!=FsDirEntryType_File||e[i].file_size!=GX_SAVE_EXTENT)goto done;
            if(eqname(&e[i],"a.bin"))mask|=1U;
            else if(eqname(&e[i],"b.bin"))mask|=2U;
            else goto done;
        }
        ok=mask==3U;
    }
    if(ok&&(R_FAILED(fsDirRead(&d,&tail,1,e))||tail!=0))ok=false;
done:
    fsDirClose(&d);return ok;
}
static bool open_exact(gx_save_nx *s,unsigned slot,u32 mode,FsFile *file){
    if(!cv(s)||slot>=GX_SAVE_SLOTS)return false;
    FsDirEntryType t; s64 size=-1;
    if(R_FAILED(fsFsGetEntryType(s->fs,paths[slot],&t))||t!=FsDirEntryType_File||
       R_FAILED(fsFsOpenFile(s->fs,paths[slot],mode,file)))return false;
    if(R_FAILED(fsFileGetSize(file,&size))||size!=GX_SAVE_EXTENT){fsFileClose(file);return false;}
    return true;
}
static bool bounds(size_t off,size_t bytes){return bytes&&off<=GX_SAVE_EXTENT&&bytes<=GX_SAVE_EXTENT-off;}
static bool read_exact(void *ctx,unsigned slot,size_t off,void *dst,size_t bytes){
    gx_save_nx *s=ctx;FsFile f;if(!dst||!bounds(off,bytes)||!open_exact(s,slot,FsOpenMode_Read,&f))return false;
    u64 got=0;Result r=fsFileRead(&f,(s64)off,dst,bytes,FsReadOption_None,&got);fsFileClose(&f);
    return R_SUCCEEDED(r)&&got==bytes;
}
static bool write_sync(void *ctx,unsigned slot,size_t off,const void *src,size_t bytes){
    gx_save_nx *s=ctx;FsFile f;
    if(!src||!bounds(off,bytes)||!open_exact(s,slot,FsOpenMode_Write,&f))return false;
    Result r=fsFileWrite(&f,(s64)off,src,bytes,FsWriteOption_None);
    if(R_SUCCEEDED(r))r=fsFileFlush(&f);
    fsFileClose(&f);return R_SUCCEEDED(r);
}
static bool commit(void *ctx){gx_save_nx *s=ctx;return cv(s)&&R_SUCCEEDED(fsFsCommit(s->fs));}
static bool safe_id(const gx_save_nx *s,const uint8_t *id){
    if(!id)return false;
    uintptr_t a=(uintptr_t)s,b=(uintptr_t)id;
    return a<=UINTPTR_MAX-sizeof *s&&b<=UINTPTR_MAX-16&&(a+sizeof *s<=b||b+16<=a);
}
gx_save_result gx_save_nx_open(gx_save_nx *s,FsFileSystem *fs,const uint8_t id[16],bool create){
    if(!s||s->self||!fs||!safe_id(s,id))return GX_SAVE_REJECT;
    uint8_t nonzero=0;for(unsigned i=0;i<16;i++)nonzero|=id[i];if(!nonzero)return GX_SAVE_REJECT;
    if(!list_exact(fs,"/",create?0U:1U))return GX_SAVE_REJECT;
    if(!create&&!list_exact(fs,ROOT_DIR,2))return GX_SAVE_REJECT;
    s->self=s;s->fs=fs;
    gx_save_provider p={read_exact,write_sync,commit};
    if(!gx_save_init(&s->core,p,s,id,create))return GX_SAVE_REJECT;
    if(create){
        /* Any create failure may have modified service state. Never cleanup or
           replace the directory/files. No retry on this context. */
        if(R_FAILED(fsFsCreateDirectory(fs,ROOT_DIR))||
           R_FAILED(fsFsCreateFile(fs,paths[0],GX_SAVE_EXTENT,0))||
           R_FAILED(fsFsCreateFile(fs,paths[1],GX_SAVE_EXTENT,0))||
           !list_exact(fs,"/",1)||!list_exact(fs,ROOT_DIR,2)){
            s->core.quarantined=true;s->core.fresh=false;return GX_SAVE_UNCERTAIN;
        }
        return gx_save_format_fresh(&s->core);
    }
    /* Read-only verification of both immutable owners and generation state.
       Do not publish a writable handle if any incompatible/corrupt/no-I/O. */
    size_t len=0;uint64_t gen=0;
    gx_save_result r=gx_save_load(&s->core,NULL,0,&len,&gen);
    /* CAPACITY means valid nonempty newest generation, not an actual load. */
    if(r==GX_SAVE_CAPACITY||r==GX_SAVE_OK||r==GX_SAVE_RECOVERED||r==GX_SAVE_EMPTY)return GX_SAVE_OK;
    s->core.formatted=false;return r;
}
static bool outside(const gx_save_nx *s,const void *p,size_t n){
    uintptr_t a=(uintptr_t)s,b=(uintptr_t)p;
    return !n||(p&&a<=UINTPTR_MAX-sizeof *s&&b<=UINTPTR_MAX-n&&(a+sizeof *s<=b||b+n<=a));
}
gx_save_result gx_save_nx_load(gx_save_nx *s,void *dst,size_t cap,size_t *length,uint64_t *gen){
    if(!cv(s)||!outside(s,dst,cap)||!outside(s,length,sizeof *length)||!outside(s,gen,sizeof *gen))return GX_SAVE_REJECT;
    return gx_save_load(&s->core,dst,cap,length,gen);
}
gx_save_result gx_save_nx_store(gx_save_nx *s,const void *src,size_t length,uint64_t *gen){
    if(!cv(s)||!outside(s,src,length)||!outside(s,gen,sizeof *gen))return GX_SAVE_REJECT;
    return gx_save_store(&s->core,src,length,gen);
}
