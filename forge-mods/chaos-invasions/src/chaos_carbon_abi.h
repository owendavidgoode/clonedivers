/* Carbon's byte-verified Build 25480438 contracts. No inferred entry points. */
#ifndef CHAOS_CARBON_ABI_H
#define CHAOS_CARBON_ABI_H
#define CHAOS_BALL_MANAGER_RVA 0x3326D98u
#define CHAOS_BALL_NET_STRIDE 0x28u
#define CHAOS_ENTITY_STRATAGEM_BALL 0x16F397CA5F51F271ULL
static const uint8_t kCarbonStickPin[16]={0x4C,0x8B,0xDC,0x55,0x53,0x56,0x41,0x55,0x49,0x8D,0xAB,0x98,0xF6,0xFF,0xFF,0x48};
static const uint8_t kCarbonShipPin[16]={0x48,0x85,0xC9,0x74,0x6C,0x48,0x8B,0x05,0x0C,0x09,0xF7,0x02,0x44,0x8B,0xC1,0x4C};
static const uint8_t kCarbonMountPin[16]={0x48,0x85,0xC9,0x74,0x71,0x48,0x8B,0x05,0x1C,0xDE,0xF6,0x02,0x44,0x8B,0xC1,0x4C};
static const uint8_t kCarbonInitPin[24]={0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48,0x89,0x7C,0x24,0x20,0x41,0x55,0x41,0x56};
static const uint8_t kCarbonAttachPin[20]={0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x41,0x54,0x41,0x55};
static int ChaosCarbonPin(uintptr_t gb,uint32_t rva,const uint8_t* pin,size_t n)
{
    uint8_t bytes[24];
    if (!gb || !pin || !n || n > sizeof bytes || !hf || !hf->read_code) return 0;
    size_t gsize = 0;
    uintptr_t live_gb = GameBase(&gsize);
    if (live_gb == gb && (gsize == 0 || (size_t)rva > gsize || n > gsize - (size_t)rva)) return 0;
    return hf->read_code(gb + rva, bytes, n) == 0 && memcmp(bytes, pin, n) == 0;
}
typedef const uint8_t* (__fastcall *LookupShipTransportMetaFn)(uint64_t);
typedef const uint8_t* (__fastcall *LookupUnitDropMountTableFn)(uint64_t);
typedef void (__fastcall *StratagemBallStickFn)(void*,uint32_t,const float*);
#ifdef CHAOS_UNIT_TEST
static LookupShipTransportMetaFn g_test_ship_meta;
static LookupUnitDropMountTableFn g_test_mount_table;
static StratagemBallStickFn g_test_ball_stick;
#endif
static int ChaosUnitCanMountTransport(uintptr_t gb,uint64_t ship,uint64_t unit)
{
    if (!gb || !ship || !unit) return 0;
    const uint8_t *meta,*mount;
#ifdef CHAOS_UNIT_TEST
    if (!g_test_ship_meta || !g_test_mount_table) return 0;
    meta=g_test_ship_meta(ship); mount=g_test_mount_table(unit);
#else
    if (!ChaosCarbonPin(gb,0x4FB680u,kCarbonShipPin,16) || !ChaosCarbonPin(gb,0x4FE170u,kCarbonMountPin,16)) return 0;
    meta=((LookupShipTransportMetaFn)(gb+0x4FB680u))(ship);
    mount=((LookupUnitDropMountTableFn)(gb+0x4FE170u))(unit);
#endif
    uint32_t kind,m0,m1;
    return meta && mount && ReadMem((uintptr_t)meta+8,&kind,4) &&
        ReadMem((uintptr_t)mount,&m0,4) && ReadMem((uintptr_t)mount+0x18,&m1,4) && (kind==m0 || kind==m1);
}
typedef struct ChaosNetPropInitDesc { uint32_t prop_hash,elem_or_flags; void* payload_ptr; } ChaosNetPropInitDesc;
_Static_assert(sizeof(ChaosNetPropInitDesc)==16,"native wire descriptor");
typedef void (__fastcall *PassengerInitSlotFn)(void*,void*,void*,ChaosNetPropInitDesc*,uint32_t*,void*);
typedef void (__fastcall *PassengerSeatAttachFn)(void*,uint32_t);
static PassengerInitSlotFn g_orig_passenger_init;
static PassengerSeatAttachFn g_orig_passenger_attach;
static int g_passenger_hooks_ready;
typedef struct ChaosTransportInit { int active,patched; uint32_t cargo_faction,curated_ridx[6]; int curated_count; uint32_t spawned_ship_eid; } ChaosTransportInit;
static _Thread_local ChaosTransportInit g_tls_transport_init;
static void ChaosWriteCargoPayload(uintptr_t dest)
{
    if (!dest) return;
    unsigned count=(unsigned)g_tls_transport_init.curated_count;
    if (count>6u) count=0;
    for (unsigned i=0;i<16u;++i) WriteU32(dest+4u+i*4u,i<count?g_tls_transport_init.curated_ridx[i]:0u);
    WriteU32(dest,count);
}
static void __fastcall ChaosHookPassengerInitSlot(void* unused,void* desc,void* creation,
    ChaosNetPropInitDesc* props,uint32_t* nprops,void* scratch)
{
    uintptr_t ctx=0;
    int ours=g_tls_transport_init.active && ChaosWorkOpen() && creation && ReadPtr((uintptr_t)creation+0x48u,&ctx);
    if (ours && !WriteU32(ctx+0x628u,g_tls_transport_init.cargo_faction)) g_tls_transport_init.curated_count=0;
    uint32_t first=nprops?ReadU32((uintptr_t)nprops,0):0;
    if (g_orig_passenger_init) g_orig_passenger_init(unused,desc,creation,props,nprops,scratch);
    if (!ours || !ChaosWorkOpen()) return;
    uintptr_t gb=GameBase(NULL),pc=0,descs=0,cargo=0;
    uint32_t eid=ReadU32((uintptr_t)desc+8,0);
    if (eid && eid != UINT32_MAX) g_tls_transport_init.spawned_ship_eid = eid;
    if (ReadPtr(gb+CHAOS_PASSENGER_RVA,&pc) && ReadPtr(pc+0x38,&descs) && ReadPtr(pc+0x50,&cargo)) {
        uint32_t active=ReadU32(pc+0x10,0);
        if (active<=4096) for (uint32_t s=0;s<active;++s) {
            uintptr_t d=0;
            if (ReadPtr(descs+s*8u,&d) && eid && ReadU32(d+8,0)==eid) {
                WriteU32(cargo+s*0x54u,g_tls_transport_init.cargo_faction);
                ChaosWriteCargoPayload(cargo+s*0x54u+4u); g_tls_transport_init.patched=1; break;
            }
        }
    }
    uint32_t end=nprops?ReadU32((uintptr_t)nprops,0):0;
    if (end>1024u || first>end || !props) return;
    for (uint32_t i=first;i<end;++i) {
        ChaosNetPropInitDesc p;
        if (!ReadMem((uintptr_t)(props+i),&p,sizeof p)) continue;
        if (p.prop_hash==0x916A6887u) ChaosWriteCargoPayload((uintptr_t)p.payload_ptr);
        if (p.prop_hash==0x4AB07FFCu) WriteU32((uintptr_t)p.payload_ptr,g_tls_transport_init.cargo_faction);
    }
}
static void __fastcall ChaosHookPassengerSeatAttach(void* comp,uint32_t slot)
{
    if (!ChaosWorkOpen()) {
        if (g_orig_passenger_attach) g_orig_passenger_attach(comp,slot);
        return;
    }
    uintptr_t pc=(uintptr_t)comp,descs=0,d=0,cargo=0,seats=0,gb=GameBase(NULL);
    uint32_t active=ReadU32(pc+0x10u,0);
    if (slot<active && active<=4096u && ReadPtr(pc+0x38,&descs) && ReadPtr(descs+slot*8u,&d) &&
        ReadPtr(pc+0x50,&cargo) && ReadPtr(pc+0x48,&seats)) {
        uint64_t ship=0; ReadMem(d,&ship,8);
        if (!ChaosIsTransportResource(ship)) {
            if (g_orig_passenger_attach) g_orig_passenger_attach(comp,slot);
            return;
        }
        cargo+=slot*0x54u; seats+=slot*0x3D8u;
        uint32_t cf=ReadU32(cargo,0),cnt=ReadU32(seats+0x3CC,0);
        if (!cf) {
            if (ship==CHAOS_ENTITY_DROPSHIP || ship==0xD84FFC32A6E640A8ULL) cf=3;
            if (ship==CHAOS_ENTITY_WARPSHIP || ship==0x2AD2E055DAD21F6EULL) cf=4;
            if (cf) WriteU32(cargo,cf);
        }
        if (cnt) {
            static const uint32_t rosters[4]={0x21CB890u,CHAOS_ROSTER_BUGS_RVA,CHAOS_ROSTER_BOTS_RVA,CHAOS_ROSTER_SQUIDS_RVA};
            uintptr_t rows=0; uint32_t total=0,fallback=UINT32_MAX;
            if (cf>=1 && cf<=4) {
                uintptr_t hdr=gb+rosters[cf-1]; ReadPtr(hdr,&rows); total=ReadU32(hdr+8u,0);
            }
            /* A repaired seat must be a mountable, unconditional role
             * with positive weight at the live combat tier. Leave valid
             * seats (including native event-only passengers) alone. */
            uintptr_t director=0;
            unsigned offset=ReadPtr(gb+CHAOS_DIRECTOR_RVA,&director)
                ? ChaosWeightOffset(gb,(int)ReadU32(director+0x518C4u,0)) : 0;
            if (!rows || total>4096) total=0;
            if (cnt>16) cnt=16;
            for (uint32_t i=0;i<cnt;++i) {
                uintptr_t at=seats+0x80u+i*4u;
                uint32_t r=ReadU32(at,UINT32_MAX); uint64_t unit=0;
                if (r<total && ReadMem(rows+r*0x80u+8,&unit,8) &&
                    ChaosUnitCanMountTransport(gb,ship,unit)) continue;
                if (fallback==UINT32_MAX && (cf==3 || cf==4)) {
                    int f=cf==3 ? CHAOS_BOTS : CHAOS_SQUIDS;
                    for (unsigned j=0;j<6;++j) {
                        uint32_t candidate=kCuratedRows[f][j];
                        uintptr_t row=rows+candidate*0x80u;
                        if (candidate<total && ReadMem(row+8,&unit,8) &&
                            ChaosLiveRole(row,offset,unit,0) &&
                            ChaosUnitCanMountTransport(gb,ship,unit)) { fallback=candidate; break; }
                    }
                }
                if (fallback==UINT32_MAX || !WriteU32(at,fallback)) { cnt=i; break; }
            }
            WriteU32(seats+0x3CC,cnt);
        }
    }
    if (g_orig_passenger_attach) g_orig_passenger_attach(comp,slot);
}
static unsigned g_passenger_hooks_fail_mask;
static void ChaosInstallPassengerHooks(uintptr_t gb)
{
    if (g_passenger_hooks_ready) return;
    if (!hf || !hf->hook || !hf->unhook || !self) {
        if (!(g_passenger_hooks_fail_mask & 1u) && hf && hf->log && self) {
            g_passenger_hooks_fail_mask |= 1u;
            hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=0 reason=no_hook_api");
        }
        return;
    }
    if (!gb) {
        if (!(g_passenger_hooks_fail_mask & 2u) && hf->log) {
            g_passenger_hooks_fail_mask |= 2u;
            hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=0 reason=no_game_base");
        }
        return;
    }
    if (!ChaosCarbonPin(gb,0x687E40,kCarbonInitPin,sizeof kCarbonInitPin) ||
        !ChaosCarbonPin(gb,0x6846C0,kCarbonAttachPin,sizeof kCarbonAttachPin) ||
        !ChaosCarbonPin(gb,0x4FB680,kCarbonShipPin,16) || !ChaosCarbonPin(gb,0x4FE170,kCarbonMountPin,16)) {
        if (!(g_passenger_hooks_fail_mask & 4u) && hf->log) {
            g_passenger_hooks_fail_mask |= 4u;
            hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=0 reason=pin_mismatch");
        }
        return;
    }
    int rc_init = hf->hook(self,gb+0x687E40,(void*)ChaosHookPassengerInitSlot,(void**)&g_orig_passenger_init);
    if (rc_init != 0) {
        if (!(g_passenger_hooks_fail_mask & 8u) && hf->log) {
            g_passenger_hooks_fail_mask |= 8u;
            hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=0 reason=hook_init_failed rc=%d", rc_init);
        }
        return;
    }
    int rc_attach = hf->hook(self,gb+0x6846C0,(void*)ChaosHookPassengerSeatAttach,(void**)&g_orig_passenger_attach);
    if (rc_attach != 0) {
        hf->unhook(self,gb+0x687E40);
        if (!(g_passenger_hooks_fail_mask & 16u) && hf->log) {
            g_passenger_hooks_fail_mask |= 16u;
            hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=0 reason=hook_attach_failed rc=%d", rc_attach);
        }
        return;
    }
    g_passenger_hooks_ready=g_orig_passenger_init && g_orig_passenger_attach;
    if (hf->log) {
        hf->log(self, "CHAOS_PASSENGER_HOOKS: installed=%d init=0x687E40 attach=0x6846C0", g_passenger_hooks_ready);
    }
}
#endif
