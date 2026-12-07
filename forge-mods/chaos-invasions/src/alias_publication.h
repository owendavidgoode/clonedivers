/* Provisional registration is not publication or successful tag application. */
#ifndef CD_ALIAS_PUBLICATION_H
#define CD_ALIAS_PUBLICATION_H
#include "hellforge_mod.h"
#include "hellforge_components.h"
#include "hellforge_content.h"
#include <stddef.h>
static int CdAliasPublished(const HfApi* api,HfMod* mod,uint64_t alias,uint64_t base)
{
    if(!api || api->version<20 || api->size<offsetof(HfApi,record)+sizeof api->record ||
       !api->record || !api->read || !alias || !base || alias==base)return 0;
    /* record(shared=0) must find the alias's own actual Tag component; find() is provisional. */
    const HfTag* own=(const HfTag*)api->record(mod,alias,HfTag_INFO,sizeof(HfTag));
    uint64_t tags[64];
    if(!own || api->read((uintptr_t)own+offsetof(HfTag,tags),tags,sizeof tags))return 0;
    int required=0,terminated=0;
    for(unsigned i=0;i<64u;++i){
        if(!tags[i]){terminated=1;break;}
        if(tags[i]&HF_TAG_NO_KILL_CREDIT)required=1;
    }
    if(!terminated || !required)return 0;
    /* component_record intentionally refuses shared inherited Unit records.
     * Do not use it or unsupported U64 get_live as publication gates. The caller
     * separately proves exact alias/base director rows and inherited resident packages. */
    return 1;
}
#endif
