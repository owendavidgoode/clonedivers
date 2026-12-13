    /* Exercise actual source selection, visual publication and the scheduled
     * service. Authority loss simulates a stale source during a warning. */
    {
        ChaosAirRunState saved_air=g_air_runs;
        CaSourceCache original[2];memcpy(original,g_auto_sources,sizeof original);
        int prior_auth=g_mock_auth_deny_entity, prior_result=g_mock_proj_result;
        unsigned prior_atte=g_atte.entity, seq=g_air_sortie_seq;
        unsigned shots=g_mock_proj_calls, blasts=g_mock_explosion_calls;
        unsigned prior_requested=g_ultrakill.friendly_air_runs_total;
        g_atte.entity=0;
        g_air_runs.enemy_cd_s=g_air_runs.gunship_cd_s=9999.0f;
        g_mock_auth_deny_entity=60000;
        #define AIR63_TICK() ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,1,0.1f)
        CHECK(!ChaosAirSourceReady(1));
        CHECK(ChaosAirSourceReady(0));
        CHECK(memcmp(g_auto_sources,original,sizeof original)==0);
        AIR63_TICK();
        CHECK(g_air_sortie_seq==seq && !g_air_runs.strafe_burst_rem);
        CHECK(g_ultrakill.friendly_air_runs_total==prior_requested);
        CHECK(g_mock_proj_calls==shots && g_mock_explosion_calls==blasts);
        CHECK(!g_mock_beacon_calls);
        for(int scenario=0;scenario<3;++scenario){
            g_mock_auth_deny_entity=0;
            g_mock_proj_result=HF_ACT_DONE;
            g_air_runs.friendly_cd_s=0.05f;
            g_ultrakill.friendly_air_runs_total=0;
            AIR63_TICK();
            CHECK(g_air_runs.strafe_seq && g_air_runs.strafe_burst_rem==8 && !g_air_runs.pass_requested);
            CHECK(g_air_sources[1].entity==60000u);
            CHECK(!memcmp(g_auto_sources,original,sizeof original));
            unsigned marker=g_air_runs.marker_serial;
            if(scenario==0)g_mock_auth_deny_entity=60000;
            OwnershipColdPackages();
            if(scenario==1)g_mock_proj_result=0;
            if(scenario==2)g_mock_proj_result=HF_ACT_WAITING;
            g_air_runs.strafe_step_cd_s=0.095f;
            AIR63_TICK();
            if(scenario==2){
                CHECK(g_air_runs.pass_waiting==1 && !g_air_runs.pass_requested);
                CHECK(g_air_runs.strafe_burst_rem==8 && g_air_runs.strafe_step_idx==0);
                g_mock_proj_result=HF_ACT_DONE;
                AIR63_TICK();
                CHECK(g_air_runs.pass_requested==1 && g_air_runs.strafe_step_idx==1);
                g_mock_auth_deny_entity=60000;
                AIR63_TICK();
                ++shots;
            }
            CHECK(!g_air_runs.strafe_burst_rem && !g_air_runs.strafe_seq);
            CHECK(!ChaosCheckAirMarker(marker,0));
            CHECK(g_air_runs.pass_refused==1 && g_air_runs.pass_exhausted==(scenario!=1));
            CHECK(g_mock_proj_calls==shots && g_mock_explosion_calls==blasts);
            AIR63_TICK();
            CHECK(g_mock_proj_calls==shots && g_mock_explosion_calls==blasts);
        }
        /* Abort an actual warning lease from the first requested callback. */
        g_mock_auth_deny_entity=0;
        g_mock_proj_result=HF_ACT_DONE;
        g_air_runs.friendly_cd_s=.05f;
        g_ultrakill.friendly_air_runs_total=0;
        AIR63_TICK();
        CHECK(g_air_runs.strafe_seq && g_air_runs.strafe_burst_rem==8);
        unsigned closed_marker=g_air_runs.marker_serial;
        g_nested_payload=MockRetireAir;
        g_air_runs.strafe_step_cd_s=.095f;
        AIR63_TICK();
        ++shots;
        CHECK(!g_nested_payload && !g_air_runs.strafe_seq && !ChaosCheckAirMarker(closed_marker,0));
        fprintf(stderr,"AIR92 lease remaining=%d stale_requests=%u\n",g_air_runs.strafe_burst_rem,g_air_runs.pass_requested);
        stale_air+=g_air_runs.strafe_burst_rem!=0 || g_air_runs.pass_requested!=0;
        for (int mask=0;mask<16;mask++) {
            const char* stop=ChaosAirStopReason(mask&1,mask&2,mask&4,mask&8);
            CHECK((stop==NULL)==(mask==15));
            if(stop)CHECK(!strcmp(stop,!(mask&1)?"lost_authority":!(mask&2)?"not_landed":
                                   !(mask&8)?"air_runs_disabled":"no_living_players"));
        }
        CHECK(!strcmp(ChaosAirStopReason(1,1,-1,1),"no_living_players"));
        g_mock_auth_deny_entity=0;
        g_mock_proj_result=HF_ACT_DONE;
        g_air_runs.friendly_cd_s=0.05f;
        g_ultrakill.friendly_air_runs_total=0;
        AIR63_TICK();
        CHECK(g_air_runs.strafe_seq && g_air_runs.strafe_burst_rem==8);
        unsigned stop_marker=g_air_runs.marker_serial;
        ServiceTacticalAirRuns((uintptr_t)g_arena_game,(uintptr_t)g_arena_exe,kArenaExeSize,12,live_players,0,0.1f);
        CHECK(!g_air_runs.strafe_burst_rem && !g_air_runs.strafe_seq);
        CHECK(!ChaosCheckAirMarker(stop_marker,0));
        CHECK(g_mock_proj_calls==shots && g_mock_explosion_calls==blasts);
        printf("PASS 36 air stop predicates, simultaneous losses and actual no-living-player cancellation\n");
        #undef AIR63_TICK
        g_atte.entity=prior_atte;
        g_mock_auth_deny_entity=prior_auth;g_mock_proj_result=prior_result;
        g_air_runs=saved_air;g_ultrakill.friendly_air_runs_total=prior_requested;
        memset(g_air_sources,0,sizeof g_air_sources);
        printf("AIR63 absent source denied, late authority loss, refused first step, WAITING retry, partial stop PASS\n");
    }
