#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/alias_publication.h"
static unsigned checks,reads,records,shared_queries;
static HfTag tag;
static uint64_t alias=123,base=456;
static int own_record=1,read_failure;
#define CHECK(x) do{checks++;if(!(x)){printf("FAIL%d %s\n",__LINE__,#x);exit(1);}}while(0)
static void* Record(HfMod* m,HfRef e,const char* c,uint32_t layout,uint32_t size)
{
 (void)m;records++;CHECK(e==alias && !strcmp(c,"TagComponentData") && layout==25480438 && size==sizeof(HfTag));
 return own_record?&tag:NULL;
}
/* Real provider semantics: component_record is shared=0. A valid alias with
 * inherited Unit has no private Unit record; this must not block dispatch. */
static uintptr_t SharedRefuses(const char* c,uint64_t e,uint32_t* size)
{
 (void)c;(void)e;shared_queries++;*size=0;return 0;
}
static int Read(uintptr_t p,void* out,size_t size)
{
 reads++;if(read_failure)return 1;
 CHECK(p==(uintptr_t)&tag && size==64*8);memcpy(out,(void*)p,size);return 0;
}
static void Reset(void)
{
 memset(&tag,0,sizeof tag);tag.tags[0]=HF_TAG_NO_KILL_CREDIT;
 own_record=1;read_failure=0;reads=records=shared_queries=0;
}
int main(void)
{
 HfApi api;memset(&api,0,sizeof api);api.version=20;api.size=sizeof api;api.record=Record;api.component_record=SharedRefuses;api.read=Read;
 Reset();CHECK(CdAliasPublished(&api,NULL,alias,base));CHECK(records==1 && reads==1 && !shared_queries);
 /* Missing shared-record API is also legitimate; own Tag remains mandatory. */
 api.component_record=NULL;CHECK(CdAliasPublished(&api,NULL,alias,base));
 own_record=0;reads=0;CHECK(!CdAliasPublished(&api,NULL,alias,base) && !reads);
 own_record=1;CHECK(CdAliasPublished(&api,NULL,alias,base));
 Reset();tag.tags[0]=0;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 Reset();tag.tags[0]=2;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 Reset();tag.tags[0]=0;tag.tags[1]=HF_TAG_NO_KILL_CREDIT;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 Reset();for(unsigned i=0;i<64;i++)tag.tags[i]=2;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 tag.tags[32]=HF_TAG_NO_KILL_CREDIT;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 tag.tags[63]=0;CHECK(CdAliasPublished(&api,NULL,alias,base));
 /* Required bit may be at any of63 terminated positions, no fixed slot assumption. */
 for(unsigned n=0;n<63;n++){
  Reset();for(unsigned i=0;i<n;i++)tag.tags[i]=2;tag.tags[n]=HF_TAG_NO_KILL_CREDIT;
  CHECK(CdAliasPublished(&api,NULL,alias,base));
 }
 Reset();read_failure=1;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 Reset();CHECK(!CdAliasPublished(&api,NULL,0,base));CHECK(!CdAliasPublished(&api,NULL,base,base));
 CHECK(!CdAliasPublished(&api,NULL,alias,0));
 api.record=NULL;CHECK(!CdAliasPublished(&api,NULL,alias,base));api.record=Record;
 api.size=offsetof(HfApi,record);CHECK(!CdAliasPublished(&api,NULL,alias,base));api.size=sizeof api;
 api.version=19;CHECK(!CdAliasPublished(&api,NULL,alias,base));
 printf("OWN_TAG_PUBLICATION_V3_PASS %u checks; shared inherited Unit correctly allowed\n",checks);return 0;
}
