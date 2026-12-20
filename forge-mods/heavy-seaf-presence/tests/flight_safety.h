// Simulated SDK 20 worlds. Exercise the real collection, terrain, mover,
// ownership, projectile and damage paths with the same native ABI as the mod.
static void put_actor(uint32_t index, uint32_t id, uint64_t type, float x, float y, float z,
                      uint32_t network = 0x7FFF, uint32_t flags = 1)
{
    const HeavyActor a{type, id, index + 1000, network, flags};
    memcpy(g_factory_obj + 0xF32F18 + index*24, &a, sizeof a);
    mock_map_put(g_transform_buckets, 256, id, index);
    const float p[3] = {x, y, z};
    memcpy(g_transform_rows + index*0xA4, p, sizeof p);
    mock_map_put(g_health_buckets, 256, id, index);
    int32_t health = 500;
    memcpy(g_health_rows + index*0x1B8 + 0x14, &health, 4);
}

static void verify_flight_safety(HfApi& api, HfMod* mod)
{
    const auto previous_mode = g_pack_mode;
    const auto previous_opts = g_last_host_opts;
    const uint32_t previous_state = g_mock_state;
    const auto previous_search = g_test_search_override;
    const auto previous_clock = g_test_site_clock_us;
    g_mock_role = HF_SESSION_SOLO;
    g_mock_player_life = 3;
    g_mock_state = HF_STATE_MISSION;
    init_mock_world();
    HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
    g_test_search_override = mock_search_site;
    const float ground[3] = {300, 200, 15};
    HeavyProtection scene{};
    CHECK(HeavyCollectProtection(g_fake_game, scene) && scene.Clear(ground), "clear flank");
    const float remote[3] = {327.99f, 200, -75};
    put_actor(6, 0x556, steer::avatar_type, remote[0], remote[1], remote[2], 0, 2);
    mock_map_put(g_net_map_buckets, 16, 0, 6);
    uint32_t life = 3, net = 0;
    memcpy(g_players_obj + 0x2E0 + 3*0x38, &life, 4);
    memcpy(g_players_obj + 0x3A8 + 3*0x20, &net, 4);
    CHECK(HeavyCollectProtection(g_fake_game, scene) && !scene.Clear(ground),
          "slot three, network zero, remote and 90 metres below still blocks");
    float queued[3];
    memcpy(queued, ground, 12);
    CHECK(heavy_seaf_safe_site(g_fake_game, queued, 0) == 0 && !memcmp(queued, ground, 12),
          "a terrain probe still inside the remote exclusion cannot move a queued deployment");
    CHECK(heavy_seaf_safe_site(g_fake_game, queued, 1) == 1 && scene.Clear(queued) && memcmp(queued, ground, 12),
          "custom queue retries a cleared terrain point before the constructor");
    g_mock_role = HF_SESSION_JOINER;
    CHECK(heavy_seaf_safe_site(g_fake_game, queued, 0) < 0, "joiner cannot authorize queued constructor");
    g_mock_role = HF_SESSION_HOST;
    net = 0x7777;
    memcpy(g_players_obj + 0x3A8 + 3*0x20, &net, 4);
    CHECK(!HeavyCollectProtection(g_fake_game, scene), "unresolved living peer stops placement");
    life = 2;
    memcpy(g_players_obj + 0x2E0 + 3*0x38, &life, 4);
    CHECK(HeavyCollectProtection(g_fake_game, scene) && scene.Clear(ground), "non-living peer no longer blocks");
    float host[3] = {100,200,15}, beacon[3] = {190,200,15};
    CHECK(!FarFromWave(host, beacon, host), "manual follow-up also refuses the host position");
    for (const auto& sentry : steer::sentry_types) {
        if (sentry.skip) continue;
        put_actor(7, 0x557, sentry.type, 300, 227.99f, 90);
        CHECK(HeavyCollectProtection(g_fake_game, scene) && !scene.Clear(ground),
              "deployed player post excluded at any elevation");
        put_actor(7, 0x557, sentry.type, 300, 228, 90);
        CHECK(HeavyCollectProtection(g_fake_game, scene) && scene.Clear(ground), "exact 28 m boundary");
    }
    for (uint64_t type : {HF_ENTITY_EXO45_PATRIOT_EXOSUIT, HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT,
            HF_ENTITY_M103_SUPPLY_FRV, HF_ENTITY_TD220_BASTION_MK_XVI, HF_ENTITY_RAISE_FLAG_OF_SUPER_EARTH,
            HF_ENTITY_STRATAGEM_JAMMER_TERMINAL, HF_ENTITY_SEAF_ARTILLERY_TERMINAL}) {
        put_actor(7, 0x557, type, 300, 221, 20);
        CHECK(HeavyCollectProtection(g_fake_game, scene) && !scene.Clear(ground), "vehicle or objective excluded");
    }
    for (unsigned i = 0; i < 3; ++i) {
        put_actor(7+i, 0x557+i, g_seaf_soldier_hashes[0], 318, 200.f+i, 20);
        CHECK(HeavyCollectProtection(g_fake_game, scene) && scene.Clear(ground) == (i < 2),
              "three nearby troopers constitute a cluster");
    }
    mock_map_put(g_ride_buckets, 256, 0x558, 0);
    uint32_t seated = 1;
    memcpy(g_ride_rows, &seated, 4);
    CHECK(HeavyCollectProtection(g_fake_game, scene) && scene.Clear(ground), "passengers do not displace their own LZ");
    put_actor(9, 0x559, g_seaf_soldier_hashes[0], 311, 200, 20);
    CHECK(HeavyCollectProtection(g_fake_game, scene) && !scene.Clear(ground), "individual soldier under the hull");

    // D12 can enroll twelve flights in a minute. Exercise the full director
    // capacity, including arrivals while preceding flights are still active.
    init_mock_world();
    memset(g_tracked_laats, 0, sizeof g_tracked_laats);
    for (unsigned i = 0; i < HEAVY_MAX_INFLIGHT_SHUTTLES; ++i) {
        const uint32_t id = 0xEA00u + i, behavior = 667, stage = 3;
        const auto resource = i & 1 ? HEAVY_LAAT_RES_STRAT116 : HEAVY_LAAT_RES_MOD1401;
        const float pad[] = {300.f + i*35.f, 250, 15};
        put_actor(15+i, id, resource, pad[0], 250, 80, 70+i);
        mock_map_put(g_anchor_buckets, 256, id, i);
        mock_map_put(g_bhv_buckets, 256, id, i);
        memcpy(g_bhv_rows + i*0x1F8, &behavior, 4);
        memcpy(g_bhv_rows + i*0x1F8 + 8, &stage, 4);
        memcpy(g_anchor_rows + i*32, pad, 12);
        CHECK(HeavyLaatEnrollEntity(g_fake_game, id, resource, 15, 1, 1, 0, 0) == 1 &&
            !HeavyClearOfFlights(pad, 0) && HeavyClearOfFlights(pad, id), "overlapping flights each reserve a pad");
    }

    // Approach a clear ground point, walk onto it during the flare and
    // force a search miss. Keep the ship up until a legal alternative exists.
    static unsigned moved, marked, faced;
    static bool change_on_move, change_on_face;
    static float move_to[3], face_dir[3];
    moved = marked = faced = 0;
    const auto prior_face = g_test_behaviour_face_override;
    g_test_behaviour_face_override = [](HeavyBehaviourCtx* ctx, const float* dir) {
        CHECK(ctx->p == g_bhv_rows + 8 && ctx->entity == g_factory_obj + 0xF32F18 + 15*24,
              "facing uses the live behaviour context");
        CHECK(!dir[2] && fabsf(dir[0]*dir[0]+dir[1]*dir[1]-1)<.0001f, "level unit flight heading");
        ++faced;
        memcpy(face_dir, dir, 12);
        if (change_on_face) g_factory_obj[0xF32F18 + 15*24 + 20] = 0;
    };
    api.function = [](HfMod* m, const char* name) -> uintptr_t {
        if (!strcmp(name, "BehaviourMoveTo")) return (uintptr_t)+[](void* raw, const float* p) {
            auto& ctx = *(HeavyBehaviourCtx*)raw;
            CHECK(ctx.p == g_bhv_rows + 8 && ctx.entity == g_factory_obj + 0xF32F18 + 15*24, "live behaviour context");
            ++moved;
            memcpy(move_to, p, 12);
            if (change_on_move) {
                const int extraction = 202;
                memcpy(g_bhv_rows, &extraction, 4);
            }
        };
        if (!strcmp(name, "MarkReplicated")) return (uintptr_t)+[](void*, uint32_t id, uint32_t mask) {
            CHECK(id == 0xE116 && mask == 0xE00, "only flight target replicated");
            ++marked;
        };
        return OwnershipFunction(m, name);
    };
    for (uint64_t resource : {HEAVY_LAAT_RES_STRAT116, HEAVY_LAAT_RES_MOD1401}) {
        init_mock_world();
        memset(g_tracked_laats, 0, sizeof g_tracked_laats);
        const uint32_t ship = 0xE116;
        put_actor(15, ship, resource, 297, 199, 130, 70);
        mock_map_put(g_anchor_buckets, 256, ship, 0);
        mock_map_put(g_bhv_buckets, 256, ship, 0);
        uint32_t behavior = 667, stage = 1;
        memcpy(g_bhv_rows, &behavior, 4);
        memcpy(g_bhv_rows + 8, &stage, 4);
        memcpy(g_bhv_rows + 0x1C4, ground, 12);
        memcpy(g_anchor_rows, ground, 12);
        CHECK(HeavyLaatEnrollEntity(g_fake_game, ship, resource, 15, 1, 1, 0, 0) == 1, "eligible live aircraft");
        auto& flight = g_tracked_laats[0];
        const unsigned start = moved;
        const unsigned initial_faces = faced;
        auto fly = [&](float x, float y, float z, float vx, float vy, float vz) {
            const float p[3]={x,y,z}, v[3]={vx,vy,vz};
            memcpy(g_transform_rows + 15*0xA4, p, 12);
            memcpy(g_transform_records + 15*0x84, v, 12);
            HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
            CHECK(!memcmp(g_transform_rows+15*0xA4,p,12) && !memcmp(g_transform_records+15*0x84,v,12),
                  "steering never teleports a live shuttle or rewrites native velocity");
        };
        fly(297,199,130,0,0,-20);
        CHECK(moved == start && faced==initial_faces && !flight.holding &&
              !memcmp(g_anchor_rows,ground,12) && !memcmp(g_bhv_rows+8,&stage,4),
              "high overhead enrollment never relocates a native entry or changes its stage");
        stage=3;
        memcpy(g_bhv_rows+8,&stage,4);
        fly(240,190,60,6,8,-4);
        CHECK(faced==initial_faces+1 && fabsf(face_dir[0]-.6f)<.001f && fabsf(face_dir[1]-.8f)<.001f,
              "airborne nose follows horizontal velocity");
        fly(240,190,60,-6,-8,3);
        CHECK(faced==initial_faces+2 && fabsf(face_dir[0]+.6f)<.001f && fabsf(face_dir[1]+.8f)<.001f,
              "reversal cannot leave the nose facing backwards");
        fly(235,190,60,3.49f,0,-7);
        fly(235,190,23,10,0,-7);
        fly(297,199,26,10,0,-7);
        CHECK(faced==initial_faces+2 && moved==start, "hover, low flare and over-pad motion keep the last heading");
        memcpy(g_transform_rows + 0xA4, ground, 12);
        test_site_reset(-1);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(moved == start+1 && faced==initial_faces+2 && flight.holding && move_to[2] >= 39 && !memcmp(g_anchor_rows,ground,12),
              "late walk-in with failed probe orders a climb, never an unverified landing");
        g_test_search_override = mock_search_site;
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(moved == start+2 && marked == moved && !flight.holding &&
              HeavyCollectProtection(g_fake_game,scene) && scene.Clear(flight.anchor_pos) &&
              !memcmp(flight.anchor_pos,g_anchor_rows,12) && !memcmp(g_bhv_rows+0x1C4,move_to,12) &&
              !memcmp(move_to, flight.anchor_pos, 12), "alternate landing committed to anchor and mover together");
        const float dx=move_to[0]-297, dy=move_to[1]-199;
        CHECK(faced==initial_faces+3 && face_dir[0]*dx+face_dir[1]*dy > .999f*sqrtf(dx*dx+dy*dy),
              "diversion immediately faces the replacement pad, ignoring old velocity");
        flight.age_s = 5;
        memcpy(g_transform_rows + 15*0xA4, ground, 12);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(flight.state == HEAVY_LAAT_SLOT_AIRBORNE && !flight.ever_released_cargo,
              "low pass over old landing point keeps approach protection");
        const float elsewhere[3] = {400, 212, 15};
        HeavyRedirectFlight(g_fake_game, g_wave_epoch-1, flight, ground, elsewhere, false);
        CHECK(moved == start+2 && marked == moved, "retired epoch cannot redirect");
        float low[] = {flight.anchor_pos[0]-4, flight.anchor_pos[1], flight.anchor_pos[2]+4};
        float edge[] = {low[0]-25, low[1], low[2]};
        memcpy(g_transform_rows + 15*0xA4, low, 12);
        memcpy(g_transform_rows + 0xA4, edge, 12);
        HeavyLaatCombatTick(mod, .05f, HF_STATE_MISSION);
        CHECK(moved == start+3 && marked == moved && flight.holding &&
              move_to[0] == low[0] && move_to[1] == low[1] && move_to[2] >= low[2]+20,
              "player clear of anchor but too close to hull forces vertical climb before diversion");
        stage = 7;
        memcpy(g_bhv_rows + 8, &stage, 4);
        HeavyRedirectFlight(g_fake_game, g_wave_epoch, flight, ground, elsewhere, false);
        CHECK(moved == start+3 && marked == moved, "no redirection during cargo release");
        HeavyLaatCombatTick(mod,.05f,HF_STATE_MISSION);
        CHECK(flight.state==HEAVY_LAAT_SLOT_DEPARTING, "native release starts climb-out");
        const unsigned before_climb=faced;
        fly(180,150,56,0,-18,10);
        CHECK(faced==before_climb+1 && fabsf(face_dir[0])<.001f && face_dir[1]<-.999f,
              "departing shuttle follows its climb-out course even after a hold");
        behavior=202;
        memcpy(g_bhv_rows,&behavior,4);
        fly(180,150,56,0,18,10);
        CHECK(faced==before_climb+1 && flight.state == HEAVY_LAAT_SLOT_FREE,
              "extraction behaviour retires the flight without steering");
    }
    const uint32_t before_move[3] = {667,0,3};
    memcpy(g_bhv_rows,before_move,sizeof before_move);
    CHECK(HeavyLaatEnrollEntity(g_fake_game, 0xE116, HEAVY_LAAT_RES_MOD1401, 15, 1, 1, 0, 0) == 1,
          "re-enroll the combat flight for the diversion callbacks");
    auto& diverted = g_tracked_laats[0];
    const unsigned prior_faces = faced, prior_marks = marked;
    const float alternate[3] = {450,180,15};
    change_on_move = true;
    HeavyRedirectFlight(g_fake_game,g_wave_epoch,diverted,ground,alternate,false);
    change_on_move = false;
    CHECK(moved==prior_marks+1 && faced==prior_faces && marked==prior_marks,
          "a switch to extraction during MoveTo vetoes both further native calls");
    memcpy(g_bhv_rows,before_move,sizeof before_move);
    change_on_face = true;
    HeavyRedirectFlight(g_fake_game,g_wave_epoch,diverted,alternate,ground,false);
    change_on_face = false;
    CHECK(moved==prior_marks+2 && faced==prior_faces+1 && marked==prior_marks,
          "lost ownership in BehaviourFace cancels replication");
    g_test_behaviour_face_override = prior_face;
    api.function = OwnershipFunction;
    init_mock_world();
    memset(g_tracked_laats, 0, sizeof g_tracked_laats);
    constexpr uint32_t ship = 0xE116;
    put_actor(15, ship, HEAVY_LAAT_RES_STRAT116, 250, 200, 70, 30);
    put_actor(20, 0xD210, 0x0002ba767df856f3ULL, 340, 200, 15, 40);
    mock_map_put(g_anchor_buckets, 256, ship, 0);
    mock_map_put(g_bhv_buckets, 256, ship, 0);
    uint32_t behavior = 667, stage = 2;
    memcpy(g_bhv_rows, &behavior, 4);
    memcpy(g_bhv_rows + 8, &stage, 4);
    memcpy(g_anchor_rows, ground, 12);
    CHECK(HeavyLaatEnrollEntity(g_fake_game, ship, HEAVY_LAAT_RES_STRAT116, 15, 1, 1, 0, 0)==1,
          "air support test ship enrolled");
    auto& flight = g_tracked_laats[0];
    const float pos[] = {250,200,70}, velocity[] = {10,0,-6};
    auto shoot = [&] {
        CHECK(HeavyCollectProtection(g_fake_game,scene), "air support protection snapshot readable");
        g_mock_projectile_count = 0;
        HeavySupportFire(g_fake_game, g_wave_epoch, flight, (uintptr_t)g_factory_obj, pos, velocity, scene);
        return g_mock_projectile_count;
    };
    HeavyProtectionTick(true, true, .2f);
    CHECK(!shoot(), "a refused native damage hook must keep the shuttle guns silent");
    g_produce_damage = [](uint64_t, float*, void*, uint32_t) {};
    g_damage_pre_ready = false;
    CHECK(!shoot(), "a refused pre-damage event must keep the shuttle guns silent");
    g_damage_pre_ready = true;
    CHECK(ca_imperial_bolt.type == 351 && ca_republic_bolt.type == 352, "both ship projectiles allocated");
    char order[CD_HOST_OPTIONS_MAX_PATH];
    CHECK(cd_resolve_hellforge_mods_path(g_mock_folder, order, sizeof order) &&
          cd_detect_hellforge_mods_mode_file(order, nullptr, &g_pack_mode) == 0 && g_pack_mode == CD_MODE_AUTO,
          "missing load order provides no pack evidence");
    for (const char* alias : {"auto", "regular", "clonedivers", "commandos", "empire"}) {
        char json[80];
        const int n = snprintf(json, sizeof json, "{\"format\":1,\"activeMode\":\"%s\"}", alias);
        CHECK(cd_parse_host_options_json(json, n, &g_last_host_opts) == 1 &&
            !!OptionsEmpire() == !strcmp(alias, "empire") &&
            OptionsClones() == (!strcmp(alias, "clonedivers") || !strcmp(alias, "commandos")),
            "only explicit launcher aliases select a Star Wars mode");
        CHECK(!OptionsVerifiedEmpirePack() && !OptionsVerifiedClonesPack() &&
              shoot()==1 && g_mock_projectiles[0].type==HF_PROJECTILE_LAS12_SAI,
              "stale launcher options cannot select a pack bolt without a verified load order");
    }
    const char clone_order[] = R"({"order":["pack.b7b312b3-d764-4c7e-a287-000000000000"]})";
    CHECK(cd_parse_hellforge_mods_mode(clone_order, sizeof clone_order-1, &g_pack_mode) == 1 &&
        OptionsVerifiedClonesPack() && !OptionsVerifiedEmpirePack() && OptionsClones() && !OptionsEmpire(),
        "Clones pack overrides a stale empire preference");
    g_last_host_opts.active_mode = CD_MODE_CLONES;
    const char empire_order[] = R"({"order":["pack.ef3458f5-f409-4f24-8933-000000000000"]})";
    CHECK(cd_parse_hellforge_mods_mode(empire_order, sizeof empire_order-1, &g_pack_mode) == 1 &&
        OptionsVerifiedEmpirePack() && !OptionsVerifiedClonesPack() && OptionsEmpire() && !OptionsClones(),
        "Empire pack overrides a stale Clones preference");
    CHECK(shoot()==1 && g_mock_projectiles[0].type==351 && g_mock_projectiles[0].dir[2]<0 &&
          g_mock_projectiles[0].from[0] > pos[0], "Empire uses the green ship bolt with the pack taking precedence");
    own_green.spawn_effect = 0;
    CHECK(!shoot(), "green visual must match the private registered row");
    own_green.spawn_effect = HeavyGreenBolt;
    ca_imperial_bolt.type = 0;
    const unsigned empire_logs = g_mock_log_count;
    CHECK(!shoot() && !shoot() && g_mock_log_count == empire_logs + 1 && mock_logs_contain("Imperial green bolt unavailable"),
          "a refused Imperial registration logs once and never fires a substitute");
    ca_imperial_bolt.type = 351;
    CHECK(cd_parse_hellforge_mods_mode(clone_order, sizeof clone_order-1, &g_pack_mode) == 1 &&
          OptionsVerifiedClonesPack() && shoot()==1 && g_mock_projectiles[0].type==352,
          "Republic chin guns use the private green particle with a verified Clones pack");
    own_republic.spawn_effect = HeavyGreenBolt;
    CHECK(!shoot(), "shared blue Clones particle is invalid on the registered Republic row");
    own_republic.spawn_effect = HeavyRepublicGreenBolt;
    own_republic.type = 353;
    CHECK(!shoot() && !HeavyBoltSafe(353), "unknown and stale rows cannot bypass visual verification");
    own_republic.type = 352;
    ca_republic_bolt.type = 0;
    const unsigned clone_logs = g_mock_log_count;
    CHECK(!shoot() && !shoot() && g_mock_log_count == clone_logs + 1 && mock_logs_contain("Republic green bolt unavailable"),
          "a refused Republic registration logs once and never fires a substitute");
    ca_republic_bolt.type = 352;
    g_pack_mode = CD_MODE_REGULAR;
    CHECK(!OptionsEmpire() && !OptionsClones() && shoot()==1 && g_mock_projectiles[0].type==HF_PROJECTILE_LAS12_SAI,
          "a regular load order overrides stale Clones options");
    g_pack_mode = CD_MODE_AUTO;
    own_enemy_mask = 3;
    CHECK(!shoot(), "even a catalogued enemy with mixed faction cannot be fired on");
    own_enemy_mask = 2;
    int32_t hp = 0;
    memcpy(g_health_rows + 20*0x1B8 + 0x14, &hp, 4);
    CHECK(!shoot(), "no fire at a corpse");
    hp = 50;
    memcpy(g_health_rows + 20*0x1B8 + 0x14, &hp, 4);
    own_bad_credit = ship;
    CHECK(!shoot(), "no avatar credit fallback");
    put_actor(10, 0x554, g_seaf_soldier_hashes[0], 200, 200, 10, 31);
    // The native descriptor cursor searches at most 64 of the 128 slots per attempt.
    const auto retry = shoot();
    CHECK((retry || shoot()==1) && g_heavy_auto_sources[1].entity==0x554,
          "a proven zero-credit SEAF emitter can support the ship after one bounded retry");
    own_bad_credit = 0;
    put_actor(11, 0x55b, HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, 335, 214, 15, 41);
    CHECK(!shoot(), "a relay edge prevents the shot even with a safe landing point");
    put_actor(11, 0x55b, 0x0e977c49db7604f9ULL, 340, 200, 15, 41);
    CHECK(!shoot(), "no firing through an HMG");
    put_actor(11, 0x55b, HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, 352, 200, 8, 41);
    CHECK(!shoot(), "a relay beyond the aim still catches overshoot");
    put_actor(11, 0x55b, HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY, 450, 400, 15, 41);
    const auto before_load = api.load_package;
    g_laat_packages.resident=0;
    api.load_package=[](HfMod*,uint64_t) {
        const float walk_in[] = {340, 200, 15};
        memcpy(g_transform_rows + 0xA4, walk_in, 12);
        return int(HF_PACKAGE_RESIDENT);
    };
    CHECK(!shoot() && !memcmp(g_transform_rows + 0xA4, g_transform_rows + 20*0xA4, 12),
          "the muzzle is gated again after a synchronous package callback moves a player");
    api.load_package = before_load;
    memcpy(g_transform_rows + 0xA4, host, 12);
    stage = 7;
    memcpy(g_bhv_rows + 8, &stage, 4);
    CHECK(!shoot(), "never fire after release even if stage changed during selection");
    stage = 2;
    memcpy(g_bhv_rows + 8, &stage, 4);
    g_mock_role = HF_SESSION_JOINER;
    CHECK(!shoot(), "no joiner fire");
    g_mock_role = HF_SESSION_SOLO;
    HeavyLaatCombatTick(mod, .05f, HF_STATE_SHIP);
    g_produce_damage = nullptr;
    g_last_host_opts = previous_opts;
    g_pack_mode = previous_mode;
    g_mock_state = previous_state;
    g_test_search_override = previous_search;
    g_test_site_clock_us = previous_clock;
    init_mock_world();
}

static void verify_damage_safety(HfApi& api, HfMod* mod)
{
    const auto saved_opts = g_last_host_opts;
    const auto saved_state = g_mock_state;
    const auto saved_role = g_mock_role;
    static unsigned produced, realized, writes, restores;
    static float modifiers[6];
    static bool deny_restore;
    produced = realized = writes = restores = 0;
    g_mock_role = HF_SESSION_HOST;
    g_mock_state = HF_STATE_MISSION;
    init_mock_world();
    api.hook_function = [](HfMod*, const char* name, void* detour, void** original, int32_t priority) {
        if (!strcmp(name, "ProduceDamage")) {
            CHECK(detour==(void*)HeavyProduceDamage && priority==10,"typed damage hook");
            *original=(void*)+[](uint64_t a, float* v, void* h, uint32_t k) {
                CHECK(a==11 && v[0]==123 && h==mock_hit && k==42, "pass native hit arguments intact");
                ++produced;
            };
            return 0;
        }
        if (!strcmp(name, "RealizePellet")) {
            CHECK(detour==(void*)HeavyRealizePellet && priority==10,"typed muzzle hook");
            *original=(void*)+[](void* m,uint32_t i,uint32_t t,const uint8_t* x,uint32_t owner,
                                 float a,uint32_t b,uint8_t c,float d,float e,float f,uint8_t g) {
                CHECK(!m && i==45 && t==17 && x==mock_shot && owner && a==1 && b==2 && c==3 &&
                      d==4 && e==5 && f==6 && g==7, "preserve all twelve pellet arguments");
                ++realized;
            };
            return 0;
        }
        return 1;
    };
    HeavyInstallProtection("25480437");
    CHECK(!g_produce_damage && !g_realize_pellet, "never hook an unknown build");
    HeavyInstallProtection("25480438");
    CHECK(g_produce_damage && g_realize_pellet && pre_listener==HeavyDamagePre, "both native hooks and SDK pre-event");
    api.get_live = [](HfMod* m,HfRef target,const HfField* field,HfLiveValue* v) {
        if (strcmp(field->component,"ShieldComponentData")) return OwnershipLive(m,target,field,v);
        for (int i=0; i<6; ++i) {
            const auto& spec = g_shield_edits[i];
            if (spec.resource != target || spec.field.offset != field->offset) continue;
            v->base = HfValue HF_F32(spec.stock);
            v->now = HfValue HF_F32(modifiers[i] ? modifiers[i] : spec.stock);
            return int(HF_APPLIES_NOW);
        }
        return 0;
    };
    api.set_live = [](HfMod*,HfRef target,const HfField* field,const HfValue* v,uint32_t flags) {
        for (int i=0; i<6; ++i) {
            const auto& spec = g_shield_edits[i];
            if (spec.resource != target || spec.field.offset != field->offset) continue;
            CHECK(!flags && field->type==HF_TYPE_F32 && field->layout==25480438, "no shared edits or wrong layout");
            if (!v && deny_restore) return 0;
            if (v) ++writes; else ++restores;
            modifiers[i] = v ? float(v->number) : 0;
            return 1;
        }
        CHECK(false,"unexpected shield field or target");
        return 0;
    };

    g_last_host_opts = cd_host_options_defaults();
    CHECK(!OptionsForgiveness(11) && OptionsForgiveness(12), "D12 default only");
    g_last_host_opts.chaos_intensity = CD_CHAOS_OFF;
    CHECK(!OptionsForgiveness(12), "explicit chaos off wins");
    g_last_host_opts.chaos_intensity = CD_CHAOS_TOTAL_WAR;
    CHECK(OptionsForgiveness(7) && OptionsForgiveness(12), "Total War on either difficulty");
    g_last_host_opts.theater_preset = CD_THEATER_LEVEL12_ULTRAKILL;
    g_last_host_opts.chaos_intensity = CD_CHAOS_ULTRAKILL;
    CHECK(!OptionsForgiveness(12), "separate Ultrakill preset");
    g_last_host_opts = cd_host_options_defaults();
    g_settings_obj[CD_LG_DIFFICULTY_OFF] = 12;
    mock_map_clear(mock_id_map, 128);
    mock_map_clear(mock_wield_map, 32);
    uintptr_t table = (uintptr_t)mock_id_map;
    uint32_t map[3] = {128,UINT32_MAX,1};
    memcpy(g_factory_obj+0xF1AEB0, &table, 8);
    memcpy(g_factory_obj+0xF1AEB8, map, 12);
    table = (uintptr_t)mock_wield_map;
    map[0] = 32;
    memcpy((uint8_t*)&mock_weapons+0x18,&table,8);
    memcpy((uint8_t*)&mock_weapons+0x20,map,12);
    mock_weapons.wielders=mock_wielders;
    auto actor = [](unsigned slot,uint32_t id,uint64_t type,unsigned net,float x,float y) {
        put_actor(slot,id,type,x,y,15,net);
        mock_map_put(mock_id_map,128,id,slot);
        mock_map_put(g_net_map_buckets,16,net,slot);
    };
    actor(5,0x555,steer::avatar_type,0x33,100,200);
    actor(6,0x556,g_seaf_soldier_hashes[0],0,110,200);
    actor(7,0x557,HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY,1,150,200);
    actor(8,0x558,HF_ENTITY_SH32_SHIELD_GENERATOR_PACK,2,100,200);
    actor(9,0x559,0x0e977c49db7604f9ULL,4,160,200);
    actor(10,0x55a,0x0002ba767df856f3ULL,5,170,200);
    actor(11,0x55b,HEAVY_LAAT_RES_STRAT116,6,90,200);
    actor(12,0x55c,HEAVY_LAAT_RES_MOD1401,7,90,200);
    actor(13,0x55d,HF_ENTITY_EXO49_EMANCIPATOR_EXOSUIT,8,350,150);
    actor(14,0x55e,0x3357eebb0184fdeeULL,9,110,200);
    actor(15,0x55f,steer::avatar_type,10,130,150);
    actor(16,0x560,HF_ENTITY_PELICAN_TURRET,11,230,200);
    actor(17,0x561,HF_ENTITY_AAC8_AUTOCANNON_SENTRY,12,230,200);
    mock_map_put(mock_wield_map,32,0x55e,1);
    mock_wielders[1]=0x556;
    HeavyProtectionEnd();
    HeavyProtectionTick(true,true,.1f);
    CHECK(HeavyCurrentWorld().forgive && g_gun_scene_valid, "mission protection snapshot and D12 active");
    for (auto resource : g_seaf_soldier_hashes)
        CHECK(HeavySideOf(resource) == HeavySide::trooper, "all troop loadouts match autonomous attribution");
    CHECK(writes==6 && modifiers[0]==12000 && modifiers[1]==800 && modifiers[2]==12 &&
          modifiers[3]==300 && modifiers[4]==300 && modifiers[5]==8, "stock relay and pack resilience");
    HeavyProtectionTick(true,true,1.0f);
    CHECK(writes==6, "no repeated shield writes");

    const uint64_t local = 0xABCD12345678ULL;
    auto verify_hit = [mod](uint32_t target,uint32_t dealer,uint32_t owner,uint64_t credit,uint32_t kind,bool prevent) {
        HfDamagePreEvent pre{};
        auto& d=pre.damage;
        d.info.kind=HF_ON_DAMAGE_PRE; d.info.size=sizeof pre; d.target=target; d.dealer=dealer;
        d.owner=owner; d.creditor=credit; d.kind=kind; d.amount=-1;
        memcpy(mock_hit,&kind,4);
        memcpy(mock_hit+0x20,&target,4);
        memcpy(mock_hit+0x84,&dealer,4);
        memcpy(mock_hit+0x104,&owner,4);
        memcpy(mock_hit+0x110,&credit,8);
        float v[2]={123,1};
        const auto before=produced;
        HeavyProduceDamage(11,v,mock_hit,42);
        CHECK(produced==before+!prevent && v[0]==123 && v[1]==1,"producer filters only proven friendly hits");
        pre_listener(mod,&pre,nullptr);
        CHECK(pre.cancel==unsigned(prevent) && d.amount==(prevent?0:-1) && d.creditor==credit,
              "pre-event suppresses queued friendly damage without changing creditor");
    };
    for (auto mode : {CD_MODE_CLONES,CD_MODE_EMPIRE}) {
        g_pack_mode = mode;
        for (unsigned victim : {0x555u,0x55fu,0x557u,0x558u,0x559u,0x55du,0x561u}) {
            for (unsigned source : {0u,6u,7u,8u,9u,11u}) {
                for (unsigned kind : {0u,1u,2u,3u,4u,5u,6u}) {
                    verify_hit(victim,source,0x7fff,0,kind,true);
                    verify_hit(victim,0x7fff,source,0,kind,true);
                }
            }
            verify_hit(victim,5,0x7fff,0,0,false);
            verify_hit(victim,0x7fff,0x7fff,0,0,false);
            verify_hit(victim,0x7fff,0x7fff,0,8,false);
            verify_hit(victim,0x33,0x33,local,4,false);
            verify_hit(victim,8,0x33,local,0,false);
            verify_hit(victim,0,0x33,local,0,true);
            verify_hit(victim,6,0x33,local,4,true);
            verify_hit(victim,9,0x33,local,0,true);
            verify_hit(victim,0x33,0,local,0,false);
            verify_hit(victim,8,0x7fff,local,4,false);
        }
        for (unsigned target : {0x556u,0x55bu,0x55cu}) {
            verify_hit(target,0x33,0x7fff,local,0,true);
            verify_hit(target,4,0x7fff,local,0,true);
            verify_hit(target,0x7fff,0x7fff,local,4,true);
            verify_hit(target,0x7fff,0x7fff,77,4,false);
            verify_hit(target,5,0x7fff,local,4,false);
            verify_hit(target,0x33,0x33,local,9,false);
        }
        verify_hit(0x55a,0,0x7fff,0,0,false);
        verify_hit(0x55a,0x33,0x33,local,0,false);
        verify_hit(0x555,0,0x7fff,local,0,true);
        verify_hit(0x555,0,5,0,4,false);
        mock_wielders[1]=0x555;
        verify_hit(0x555,9,0x7fff,local,0,false);
        mock_wielders[1]=0x556;
        mock_map_put(mock_id_map,128,0x556,7);
        verify_hit(0x555,0,0x7fff,0,0,false);
        mock_map_put(mock_id_map,128,0x556,6);
    }
    const float from[] = {110,200,16}, along[] = {1,0,0}, away[] = {0,1,0};
    auto pellet = [](uint32_t shooter) {
        HeavyRealizePellet(nullptr,45,17,mock_shot,shooter,1,2,3,4,5,6,7);
    };
    memcpy(mock_shot+0x30,from,12);
    memcpy(mock_shot+0x10,along,12);
    pellet(0x556);
    pellet(0x55b); pellet(0x55c); pellet(0x55e);
    CHECK(!realized, "SEAF, child guns and troop shuttles cannot shoot into the relay");
    const float inside[]={155,200,16};
    memcpy(mock_shot+0x30,inside,12);
    pellet(0x556);
    CHECK(!realized, "a shot from inside the relay is withheld");
    pellet(0x555); pellet(0x55a);
    CHECK(realized==2,"player HMG and enemy trigger unchanged");
    memcpy(mock_shot+0x30,from,12);
    memcpy(mock_shot+0x10,away,12);
    pellet(0x556);
    CHECK(realized==3,"safe SEAF muzzle can fire");
    HfSpawnEvent placed{};
    placed.info.kind=HF_ON_SPAWN;
    placed.info.size=sizeof placed;
    placed.entity=0x557;
    placed.resource=HF_ENTITY_FX12_SHIELD_GENERATOR_RELAY;
    OnSeafSpawnWatch(mod,&placed.info,nullptr);
    pellet(0x556);
    CHECK(realized==3,"a new remote relay invalidates the old clear lane before the next tick");
    actor(7,0x557,placed.resource,1,110,225);
    HeavyProtectionTick(true,true,.001f);
    CHECK(HeavyCurrentWorld().revision == g_protection_revision && g_gun_scene_valid,
          "deployments force a fresh scene even inside the normal 100ms interval");
    pellet(0x556);
    CHECK(realized==3,"the updated relay position now prevents shooting along that lane");
    verify_pelican_turret(realized);

    g_last_host_opts.chaos_intensity=CD_CHAOS_OFF;
    deny_restore=true;
    HeavyProtectionTick(true,true,.2f);
    verify_hit(0x556,0x33,0x7fff,local,4,false);
    verify_hit(0x555,0,0x7fff,0,4,true);
    verify_hit(0x556,6,0x7fff,0,4,false);
    CHECK(restores==0 && g_shield_edits[0].owned, "retry restoration after transient refusal");
    deny_restore=false;
    HeavyProtectionTick(true,true,1.f);
    CHECK(restores==6 && !modifiers[0] && !modifiers[3], "preset change releases both shield overrides");
    modifiers[0]=5000;
    g_last_host_opts.chaos_intensity=CD_CHAOS_TOTAL_WAR;
    HeavyProtectionTick(true,true,.2f);
    CHECK(writes==11 && modifiers[0]==5000, "leave another mod's shield value untouched");
    modifiers[4]=700;
    HeavyProtectionTick(true,false,.1f);
    CHECK(!HeavyCurrentWorld().forgive, "joiners cannot impose their local chaos preset");
    g_gun_scene_valid = false;
    verify_pelican_turret(realized);
    verify_hit(0x556,0x33,0x7fff,local,4,false);
    CHECK(restores==10 && modifiers[4]==700 && !modifiers[3], "demotion never rolls back another owner's value");
    verify_hit(0x555,0,0x7fff,0,4,true);
    modifiers[0]=modifiers[4]=0;
    HeavyProtectionTick(true,true,.1f);
    HeavyProtectionTick(false,false,.1f);
    CHECK(restores==16 && !HeavyCurrentWorld().game && !g_gun_scene_valid, "mission exit restores the shield records");
    verify_hit(0x555,0,0x7fff,0,4,false);
    api.set_live=nullptr; api.get_live=OwnershipLive;
    // Like an SDK session, keep the installed hooks through flight integration tests.
    api.hook_function=nullptr;
    g_last_host_opts=saved_opts; g_pack_mode=CD_MODE_AUTO;
    g_mock_state=saved_state; g_mock_role=saved_role;
    init_mock_world();
}
