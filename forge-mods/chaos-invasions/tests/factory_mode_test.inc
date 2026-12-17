static const char kActualC2ModeArrays[] = "{\"format\":1,\"disabled\":[\"chef.smarter-seaf\",\"clonedivers.empire-atst-writer\",\"feroz.pick-your-bots\",\"giblett.armored-overhaul\",\"local.clonedivers-crash-probe\",\"local.clonedivers-mine-boundary\",\"pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91\",\"pack.95ef276a-6287-465f-ac5b-8512d2227b74\",\"pack.9cc1d12e-01cb-5322-bdc4-87537edb641b\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b62101\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a2101\",\"pack.f0110e2a-9977-5cf2-a4a5-7ae564bfa5cb\",\"sigle.xs1-goliath\"],\"order\":[\"clonedivers.clean-exit\",\"clonedivers.lego-compact-leaf-writer\",\"clonedivers.empire-lego-yoda\",\"clonedivers.empire-atst-writer\",\"clonedivers.empire-tie-switch\",\"clonedivers.empire-camera-pullback\",\"clonedivers.titanfall-walker-hud\",\"clonedivers.starwars-localization\",\"vibeslacker.dedicated-melee-slot\",\"clonedivers.chaos-invasions\",\"local.hf-shared-dispatcher\",\"local.operation-reroller\",\"local.faster-corpse-cleanup\",\"cowboybingus.vanilla-plus-megapack\",\"local.heavy-seaf-presence\",\"local.mod-9fd7880666f6\",\"hellforge.editor\",\"skyeshade.hell-forge\",\"skyeshade.vanilla-plus\",\"pack.f7c3abbe-902c-41a7-8183-057a6ab15768\",\"pack.6f1d2c8e-5a47-4b93-9e0a-3c7b1f4d8a21\",\"pack.612eaf70-d682-43c7-9efd-16dcc695f977\",\"chef.smarter-seaf\",\"local.clonedivers-mine-boundary\",\"giblett.armored-overhaul\",\"sigle.xs1-goliath\",\"feroz.pick-your-bots\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\",\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\",\"pack.95ef276a-6287-465f-ac5b-8512d2227b74\",\"local.clonedivers-crash-probe\",\"pack.80a03e3b-a671-4e54-a2ce-52c35bb64c91\",\"pack.f0110e2a-9977-5cf2-a4a5-7ae564bfa5cb\",\"pack.9cc1d12e-01cb-5322-bdc4-87537edb641b\",\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\"]}";

static void ModeAirSetupCase(const char* settings,int diff) {
    CHECK(WriteTextWithMtime(g_hellforge_mods_path,settings,134409000000000000ULL));RefreshActivePackMode(0);
    memset(&g_air_runs,0,sizeof g_air_runs);
    g_air_runs.eagle_pkg_requested=g_air_runs.eagle_pkg_resident=1;
    g_air_runs.gunship_pkg_requested=g_air_runs.gunship_pkg_resident=1;
    g_air_runs.friendly_cd_s=.05f;g_air_runs.enemy_cd_s=1000;g_air_runs.gunship_cd_s=.05f;
    clock_state.age=1000;landed=1;config.enabled=1;config.air_runs_enabled=1;config.grace=7;
    /* Actual native difficulty context: unknown context must conservatively block. */
    static uint8_t mode_world[0xaf000],mode_level[0x3000];
    uintptr_t world=(uintptr_t)mode_world,level=(uintptr_t)mode_level;
    memcpy(g_arena_game+CD_LG_CONTEXT_RVA,&world,sizeof world);
    memcpy(mode_world+CD_LG_CONTEXT_OFF,&level,sizeof level);
    mode_level[CD_LG_DIFFICULTY_OFF]=(uint8_t)diff;
    uint32_t avatars[4]={0};float positions[4][3]={{0}};
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game,positions,avatars)==1);
    g_d12_ground_grace.ready=1;g_d12_ground_grace.avatar=avatars[0];g_d12_ground_grace.until=0;
}
static void ModeAirVerifyReady(int diff) {
    uint32_t avatars[4]={0};float positions[4][3]={{0}};
    CHECK(ChaosLiveMissionDifficulty((uintptr_t)g_arena_game)==diff);
    CHECK(CollectLivingPlayers((uintptr_t)g_arena_game,positions,avatars)==1 &&
          g_d12_ground_grace.ready && g_d12_ground_grace.avatar==avatars[0] &&
          g_d12_ground_grace.until<=clock_state.age);
    CHECK(!ChaosD12GroundGraceActive((uintptr_t)g_arena_game));
}
static void TestFactoryModeActualAir(HfApi* api) {
    unsigned first=checks;
    CdActiveMode mode=CD_MODE_AUTO;
    CHECK(cd_parse_hellforge_mods_mode(kActualC2ModeArrays,strlen(kActualC2ModeArrays),&mode)==1 && mode==CD_MODE_CLONES);
    CHECK(cd_is_sw_overhaul_pack_id_("pack.e9f12495-c8e7-49f8-89d3-53538a9e9939"));
    CHECK(cd_is_sw_overhaul_pack_id_("pack.e9f12495-c8e7-49f8-89d3-53538a9e9938"));
    CHECK(!cd_is_sw_overhaul_pack_id_("pack.e9f12494-c8e7-49f8-89d3-53538a9e9938"));
    CHECK(!cd_is_sw_overhaul_pack_id_("pack.e9f12495xc8e7"));
    const char* alternate="{\"disabled\":[],\"order\":[\"pack.e9f12495-repacked\"]}";
    CHECK(cd_parse_hellforge_mods_mode(alternate,strlen(alternate),&mode)==1 && mode==CD_MODE_CLONES);
    const char* modern_disabled="{\"disabled\":[\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\"],\"order\":[\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\"]}";
    const char* empire="{\"disabled\":[\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\"],\"order\":[\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"]}";
    const char* mixed="{\"disabled\":[],\"order\":[\"pack.e9f12495-c8e7-49f8-89d3-53538a9e9939\",\"pack.ef3458f5-f409-4f24-8933-05fdc10a0061\"]}";
    const char* legacy="{\"disabled\":[],\"order\":[\"pack.b7b312b3-d764-4c7e-a287-3ce7e6b65851\"]}";
    CHECK(cd_parse_hellforge_mods_mode(modern_disabled,strlen(modern_disabled),&mode)==1 && mode==CD_MODE_REGULAR);
    CHECK(cd_parse_hellforge_mods_mode(empire,strlen(empire),&mode)==1 && mode==CD_MODE_EMPIRE);
    CHECK(cd_parse_hellforge_mods_mode(mixed,strlen(mixed),&mode)==0 && mode==CD_MODE_AUTO);
    CHECK(cd_parse_hellforge_mods_mode(legacy,strlen(legacy),&mode)==1 && mode==CD_MODE_CLONES);
    InitMockGameArenas(CHAOS_NATIVE_BOTS_BIT,12);ResetMockCountersAndModState();
    api->difficulty_row=MockDifficultyRow;api->spawn_projectile=MockSpawnProjectile;
    api->add_entity=MockAddEntity;api->add_stratagem=MockAddStratagem;api->stratagem_row=MockStratagemRow;
    role=HF_SESSION_SOLO;game_state=HF_STATE_MISSION;subscriptions=ticks=0;
    CHECK(hellforge_mod_init(api,(HfMod*)&ownership_test_api)==0);CHECK(ProveChaosRuntime());g_native_faction=CHAOS_BOTS;
    snprintf(g_hellforge_mods_path,sizeof g_hellforge_mods_path,"%s/mods/hellforge-mods.json",fixture);
    const char* host="{\"format\":1,\"activeMode\":\"clonedivers\",\"chaosIntensity\":\"clone-wars\",\"theaterPreset\":\"clone-wars\"}";
    CHECK(cd_parse_host_options_json(host,strlen(host),&g_host_opts)==1 && g_host_opts.active_mode==CD_MODE_CLONES);
    g_host_opts.active_mode=CD_MODE_EMPIRE;
    RefreshActivePackMode(0);
    CHECK(g_detected_mods_mode==CD_MODE_AUTO && g_empire_mode_active);
    g_host_opts.active_mode=CD_MODE_CLONES;
    RefreshActivePackMode(0);
    CHECK(g_detected_mods_mode==CD_MODE_AUTO && !g_empire_mode_active);
    float players[4][3]={{100,200,10}};
    for(int diff=11;diff<=12;diff++) {
        ModeAirSetupCase(kActualC2ModeArrays,diff);
        CHECK(g_detected_mods_mode==CD_MODE_CLONES && !g_empire_mode_active);
        uint32_t existing=777;g_air_runs.gunship_entities[0]=existing;
        HfSpawnEvent native={0};native.info.size=sizeof native;native.entity=81999;native.resource=CHAOS_ENTITY_GUNSHIP;native.authority=1;OnSpawn(self,(const HfEventInfo*)&native,NULL);
        unsigned born=g_gunship_spawn_seen,total=g_ultrakill.enemy_gunships_spawned_total,removed=g_remove_entity_calls;
        unsigned friendly=g_ultrakill.friendly_air_runs_total,enemy=g_ultrakill.enemy_air_runs_total;
        ModeAirVerifyReady(diff);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,diff,players,1,.1f);
        CHECK(g_ultrakill.friendly_air_runs_total==friendly+1 && g_gunship_spawn_seen==born && g_ultrakill.enemy_gunships_spawned_total==total);
        g_air_runs.strafe_burst_rem=0;g_air_runs.friendly_cd_s=1000;g_air_runs.enemy_cd_s=.05f;g_air_runs.gunship_cd_s=.05f;
        ModeAirVerifyReady(diff);
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,diff,players,1,.1f);
        CHECK(g_ultrakill.enemy_air_runs_total==enemy+1 && g_gunship_spawn_seen==born && g_ultrakill.enemy_gunships_spawned_total==total);
        CHECK(g_air_runs.gunship_entities[0]==existing && g_air_runs.gunship_entities[1]!=81999 && g_remove_entity_calls==removed);
    }
    ModeAirSetupCase(empire,12);CHECK(g_detected_mods_mode==CD_MODE_EMPIRE && g_empire_mode_active);
    unsigned born=g_gunship_spawn_seen,friendly=g_ultrakill.friendly_air_runs_total;
    int profile=ChaosAirProfileForRun(friendly);int kind=(profile==0 || profile==5)?CHAOS_SORTIE_TIE_FIGHTER:CHAOS_SORTIE_TIE_BOMBER;
    ModeAirVerifyReady(12);
    ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,players,1,.1f);
    CHECK(g_gunship_spawn_seen==born && g_ultrakill.friendly_air_runs_total==friendly+1 && g_air_runs.strafe_profile==profile && g_air_runs.strafe_kind==kind);
    ModeAirSetupCase("{\"order\":[],\"disabled\":[]}",12);CHECK(g_detected_mods_mode==CD_MODE_REGULAR && !g_empire_mode_active);
    born=g_gunship_spawn_seen;ModeAirVerifyReady(12);ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,players,1,.1f);CHECK(g_gunship_spawn_seen==born+1);
    printf("PASS %u new current-pack mode and actual ServiceTacticalAirRuns checks\n",checks-first);
}
