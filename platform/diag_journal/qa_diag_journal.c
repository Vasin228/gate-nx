#include "gx_diag_journal.h"
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static void pristine(const void*p,size_t n){const uint8_t*q=p;for(size_t i=0;i<n;i++)assert(q[i]==0xa5);}
static gx_diag_journal*make(uint64_t seq){gx_diag_journal*j=NULL;assert(gx_dj_create(&j,seq)==GX_DJ_OK&&j);return j;}
static void drop(gx_diag_journal**j){assert(gx_dj_seal(*j)==GX_DJ_OK&&gx_dj_destroy(j)==GX_DJ_OK&&!*j);}
static gx_dj_snapshot snap(gx_diag_journal*j){gx_dj_snapshot s;assert(gx_dj_snapshot_get(j,&s)==GX_DJ_OK);return s;}
static void eq(gx_dj_snapshot a,gx_dj_snapshot b){
 assert(a.initial_sequence==b.initial_sequence&&a.last_sequence==b.last_sequence&&a.accepted==b.accepted&&a.dropped==b.dropped&&a.exhausted_refusals==b.exhausted_refusals&&
 !memcmp(a.counts,b.counts,sizeof a.counts)&&a.retained==b.retained&&a.current_stage==b.current_stage&&a.phase==b.phase&&a.sealed==b.sealed&&a.exhausted==b.exhausted);
}
static gx_dj_event event(gx_diag_journal*j,size_t i){gx_dj_event e;assert(gx_dj_event_get(j,i,&e)==GX_DJ_OK);return e;}
static void event_is(gx_diag_journal*j,size_t i,uint64_t seq,gx_dj_stage s,gx_dj_kind k,gx_dj_reason r){
 gx_dj_event e=event(j,i);assert(e.sequence==seq&&e.stage==s&&e.kind==k&&e.reason==r);
}
static void step(gx_diag_journal*j,gx_dj_stage s,gx_dj_kind k,gx_dj_reason r){assert(gx_dj_record(j,k,s,r)==GX_DJ_OK);}
static void batch(gx_diag_journal*j,unsigned i){
 gx_dj_stage s=(gx_dj_stage)(GX_DJ_PLATFORM+i%8);gx_dj_kind k=(gx_dj_kind)(GX_DJ_PASS+i%4);gx_dj_reason r=k==GX_DJ_PASS?GX_DJ_NONE:k==GX_DJ_FAIL?GX_DJ_ASSERTION:k==GX_DJ_TIMEOUT?GX_DJ_DEADLINE:GX_DJ_REQUESTED;
 step(j,s,GX_DJ_STAGE,GX_DJ_NONE);step(j,s,GX_DJ_START,GX_DJ_NONE);step(j,s,k,r);
}
static void simple(gx_diag_journal*j){
 step(j,GX_DJ_PLATFORM,GX_DJ_STAGE,GX_DJ_NONE);step(j,GX_DJ_PLATFORM,GX_DJ_START,GX_DJ_NONE);step(j,GX_DJ_PLATFORM,GX_DJ_PASS,GX_DJ_NONE);
 step(j,GX_DJ_FORMAT,GX_DJ_STAGE,GX_DJ_NONE);step(j,GX_DJ_FORMAT,GX_DJ_CANCEL,GX_DJ_REQUESTED);
 step(j,GX_DJ_READER,GX_DJ_STAGE,GX_DJ_NONE);step(j,GX_DJ_READER,GX_DJ_START,GX_DJ_NONE);step(j,GX_DJ_READER,GX_DJ_FAIL,GX_DJ_IO);
}
static void render_exact(void){
 static const char expected[]="journal initial=7 last=14 accepted=8 retained=8 dropped=0 exhausted_refusals=0 sealed=1 exhausted=0 phase=idle current=none\ncounts stage=3 start=2 pass=1 fail=1 timeout=0 cancel=1\nsequence stage event reason\n7 platform stage none\n8 platform start none\n9 platform pass none\n10 format stage none\n11 format cancel requested\n12 reader stage none\n13 reader start none\n14 reader fail io\n";
 gx_diag_journal*a=make(7),*b=make(7);simple(a);simple(b);assert(gx_dj_seal(a)==GX_DJ_OK&&gx_dj_seal(b)==GX_DJ_OK);
 size_t need=0;assert(gx_dj_render(a,NULL,0,&need)==GX_DJ_NEED_SPACE&&need==sizeof expected);
 char buf[GX_DJ_TEXT_MAX+2],again[GX_DJ_TEXT_MAX];memset(buf,0xa5,sizeof buf);
 size_t n=0;assert(gx_dj_render(a,buf+1,need-1,&n)==GX_DJ_NEED_SPACE&&n==need);pristine(buf,sizeof buf);
 assert(gx_dj_render(a,buf+1,need,&n)==GX_DJ_OK&&n==need&&!memcmp(buf+1,expected,need));
 assert((uint8_t)buf[0]==0xa5&&(uint8_t)buf[need+1]==0xa5);
 assert(gx_dj_render(b,again,sizeof again,&n)==GX_DJ_OK&&n==need&&!memcmp(buf+1,again,need));
 for(size_t i=0;i<8;i++){gx_dj_event e=event(a,i);assert(e.sequence==7+i);}
 gx_dj_snapshot sa=snap(a),sb=snap(b);eq(sa,sb);assert(sa.counts[GX_DJ_STAGE]==3&&sa.counts[GX_DJ_START]==2&&sa.counts[GX_DJ_CANCEL]==1&&!sa.dropped);
 assert(gx_dj_destroy(&a)==GX_DJ_OK&&!a&&gx_dj_destroy(&b)==GX_DJ_OK&&!b);
}
static unsigned invalid_controls(void){
 unsigned n=0;gx_diag_journal*j=NULL;assert(gx_dj_create(&j,0)==GX_DJ_ARG&&!j);n++;j=make(1);
 gx_dj_snapshot base=snap(j);
 assert(gx_dj_record(j,GX_DJ_START,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 assert(gx_dj_record(j,GX_DJ_PASS,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_NO_STAGE,GX_DJ_NONE)==GX_DJ_ARG);n++;
 assert(gx_dj_record(j,(gx_dj_kind)99,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_ARG);n++;
 assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_PLATFORM,GX_DJ_IO)==GX_DJ_ARG);n++;
 assert(gx_dj_destroy(&j)==GX_DJ_TRANSITION&&j);n++;eq(base,snap(j));
 step(j,GX_DJ_PLATFORM,GX_DJ_STAGE,GX_DJ_NONE);base=snap(j);
 assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_FORMAT,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 assert(gx_dj_record(j,GX_DJ_START,GX_DJ_FORMAT,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 assert(gx_dj_record(j,GX_DJ_PASS,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;eq(base,snap(j));
 step(j,GX_DJ_PLATFORM,GX_DJ_START,GX_DJ_NONE);base=snap(j);
 assert(gx_dj_record(j,GX_DJ_START,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 assert(gx_dj_record(j,GX_DJ_FAIL,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_ARG);n++;
 assert(gx_dj_record(j,GX_DJ_TIMEOUT,GX_DJ_PLATFORM,GX_DJ_IO)==GX_DJ_ARG);n++;
 assert(gx_dj_record(j,GX_DJ_CANCEL,GX_DJ_PLATFORM,GX_DJ_DEADLINE)==GX_DJ_ARG);n++;eq(base,snap(j));
 step(j,GX_DJ_PLATFORM,GX_DJ_TIMEOUT,GX_DJ_DEADLINE);base=snap(j);
 assert(gx_dj_record(j,GX_DJ_PASS,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_TRANSITION);n++;
 gx_dj_event e;memset(&e,0xa5,sizeof e);assert(gx_dj_event_get(j,3,&e)==GX_DJ_RANGE);pristine(&e,sizeof e);n++;
 union {size_t need;char buf[64];} alias;memset(&alias,0xa5,sizeof alias);assert(gx_dj_render(j,alias.buf,sizeof alias.buf,&alias.need)==GX_DJ_ARG);pristine(&alias,sizeof alias);n++;
 assert(gx_dj_render(j,NULL,1,&alias.need)==GX_DJ_ARG);pristine(&alias,sizeof alias);n++;
 eq(base,snap(j));assert(gx_dj_seal(j)==GX_DJ_OK);base=snap(j);
 assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_SEALED);n++;
 eq(base,snap(j));drop(&j);return n;
}
static void ring_test(void){
 gx_diag_journal*j=make(100);for(unsigned i=0;i<4000;i++)batch(j,i);gx_dj_snapshot s=snap(j);
 assert(s.accepted==12000&&s.retained==GX_DJ_CAPACITY&&s.dropped==12000-GX_DJ_CAPACITY&&s.last_sequence==12099);
 assert(s.counts[GX_DJ_STAGE]==4000&&s.counts[GX_DJ_START]==4000);
 for(unsigned k=GX_DJ_PASS;k<GX_DJ_KIND_COUNT;k++)assert(s.counts[k]==1000);
 for(size_t i=0;i<GX_DJ_CAPACITY;i++){
  uint64_t k=(12000-GX_DJ_CAPACITY)+i;unsigned case_i=(unsigned)(k/3);gx_dj_stage stage=(gx_dj_stage)(GX_DJ_PLATFORM+case_i%8);
  gx_dj_kind kind=k%3==0?GX_DJ_STAGE:k%3==1?GX_DJ_START:(gx_dj_kind)(GX_DJ_PASS+case_i%4);
  gx_dj_reason reason=kind==GX_DJ_FAIL?GX_DJ_ASSERTION:kind==GX_DJ_TIMEOUT?GX_DJ_DEADLINE:kind==GX_DJ_CANCEL?GX_DJ_REQUESTED:GX_DJ_NONE;
  event_is(j,i,100+k,stage,kind,reason);
 }
 char buf[GX_DJ_TEXT_MAX];size_t n=0;assert(gx_dj_render(j,buf,sizeof buf,&n)==GX_DJ_OK&&n<=GX_DJ_TEXT_MAX&&buf[n-1]==0);
 assert(strstr(buf,"accepted=12000 retained=64 dropped=11936"));drop(&j);
}
static void exhaustion(void){
 gx_diag_journal*j=make(UINT64_MAX-2);batch(j,0);gx_dj_snapshot s=snap(j);
 assert(s.accepted==3&&s.last_sequence==UINT64_MAX&&s.exhausted&&!s.sealed);
 for(unsigned i=0;i<3;i++)assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_PROVIDER,GX_DJ_NONE)==GX_DJ_EXHAUSTED);
 s=snap(j);assert(s.exhausted_refusals==3&&s.accepted==3&&s.last_sequence==UINT64_MAX);
 event_is(j,2,UINT64_MAX,GX_DJ_PLATFORM,GX_DJ_PASS,GX_DJ_NONE);
 char buf[GX_DJ_TEXT_MAX];size_t n;assert(gx_dj_render(j,buf,sizeof buf,&n)==GX_DJ_OK&&strstr(buf,"18446744073709551615 platform pass none"));
 drop(&j);
 j=make(UINT64_MAX);step(j,GX_DJ_GRAPHICS,GX_DJ_STAGE,GX_DJ_NONE);
 assert(gx_dj_record(j,GX_DJ_START,GX_DJ_GRAPHICS,GX_DJ_NONE)==GX_DJ_EXHAUSTED);
 assert(gx_dj_seal(j)==GX_DJ_OK);
 s=snap(j);assert(s.phase==GX_DJ_SELECTED&&s.current_stage==GX_DJ_GRAPHICS&&!s.counts[GX_DJ_PASS]&&!s.counts[GX_DJ_START]&&s.sealed&&s.exhausted);
 assert(gx_dj_render(j,buf,sizeof buf,&n)==GX_DJ_OK&&strstr(buf,"phase=selected current=graphics"));
 assert(gx_dj_destroy(&j)==GX_DJ_OK&&!j);
}
static _Atomic bool go;
static _Atomic unsigned wrong;
static void*foreign(void*v){
 gx_diag_journal*j=v;while(!atomic_load(&go)){}
 for(unsigned i=0;i<1024;i++){
  gx_dj_snapshot s;gx_dj_event e;char buf[64];size_t n=77;gx_diag_journal*hold=j;
  memset(&s,0xa5,sizeof s);memset(&e,0xa5,sizeof e);memset(buf,0xa5,sizeof buf);
  assert(gx_dj_record(j,GX_DJ_STAGE,GX_DJ_PLATFORM,GX_DJ_NONE)==GX_DJ_WRONG_OWNER);
  assert(gx_dj_snapshot_get(j,&s)==GX_DJ_WRONG_OWNER);pristine(&s,sizeof s);
  assert(gx_dj_event_get(j,0,&e)==GX_DJ_WRONG_OWNER);pristine(&e,sizeof e);
  assert(gx_dj_render(j,buf,sizeof buf,&n)==GX_DJ_WRONG_OWNER&&n==77);pristine(buf,sizeof buf);
  assert(gx_dj_seal(j)==GX_DJ_WRONG_OWNER&&gx_dj_destroy(&hold)==GX_DJ_WRONG_OWNER&&hold==j);
  atomic_fetch_add(&wrong,6);
 }
 return NULL;
}
static void owners(void){
 gx_diag_journal*j=make(1);pthread_t t;assert(!pthread_create(&t,NULL,foreign,j));atomic_store(&go,true);
 for(unsigned i=0;i<1024;i++)batch(j,i);
 assert(!pthread_join(t,NULL)&&atomic_load(&wrong)==6144);
 gx_dj_snapshot s=snap(j);assert(s.accepted==3072&&s.dropped==3008&&!s.sealed&&s.phase==GX_DJ_IDLE);
 drop(&j);
}
int main(void){
 render_exact();unsigned n=invalid_controls();ring_test();exhaustion();owners();
 printf("OWN diagnostic journal: exact deterministic text, %u invalid transitions/args, 12000 ring events/11936 drops, uint64 sequence exhaustion, %u wrong-owner refusals during 3072 events; PASS\n",n,atomic_load(&wrong));return 0;
}