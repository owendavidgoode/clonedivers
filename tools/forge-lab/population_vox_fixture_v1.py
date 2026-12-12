"""Run offline Vox callback and sensor controls against three committed versions.

Uses only the project's test doubles and production policy. Does not attach to
a process or change the source tree. A synthetic native callback is a possible
explanation for missing provenance, not identification of a real producer.
"""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
MOD = Path("forge-mods/chaos-invasions")
VERSIONS = ("d13a823", "7576370", "2da5516")
BODY = r"""
    {
        FullAliasSetup(CHAOS_BOTS);
        alias_level[CD_LG_DIFFICULTY_OFF] = 12;
        const uint64_t stock = 0xbc242702fb46b7e7ull;
        CHECK(ChaosEnemyFamilyEx(stock)==CHAOS_BOTS);
        CHECK(OriginalVariantKnown(CHAOS_BOTS,11));
        CHECK(CdAliasFamily(&g_owned_alias,stock)<0);
        CHECK(g_native_faction==CHAOS_BOTS && Host() && ReadyPhase());
        CHECK(hf->game_state(self)==HF_STATE_MISSION);
        unsigned calls=g_roster_calls, issued=g_owned_alias.issued;
        unsigned original=g_owned_alias.original_uncertain[CHAOS_BOTS];
        unsigned births=trace_birth_logs;
        HfSpawnEvent ev={0};
        ev.info.size=sizeof ev;
        ev.authority=1;
        ev.resource=stock;
        const uint32_t actors[]={4195971u,2154u};
        volatile LONG seen[UK_SENSOR_SEEN_SLOTS]={0};
        volatile LONG distinct=0;
        const uint32_t units[]={16834249u,8399540u};
        sensor_expected_node=0;
        sensor_position_calls=0;
        for(int i=0;i<2;i++){
            ev.entity=actors[i];
            CHECK(!ChaosTrackerHasEntity(&g_tracker,ev.entity));
            OnSpawn(self,&ev.info,NULL);
            CHECK(!ChaosTrackerHasEntity(&g_tracker,ev.entity));
            CHECK(g_owned_alias.original_uncertain[CHAOS_BOTS]==original);
            CHECK(g_owned_alias.issued==issued && g_roster_calls==calls);
            CHECK(trace_birth_logs==births);
            CHECK(UkSensorShouldLogUnit(seen,&distinct,units[i])==1);
            CHECK(UkSensorShouldLogUnit(seen,&distinct,units[i])==0);
            CHECK(UkSensorPositionChecked(SensorPositionProbe,4214146u,-1,1,1)==sensor_position_result);
            CHECK(UkSensorPositionChecked(SensorPositionProbe,4214146u,-1,0,1)==kUkUnavailableSensorPosition);
            CHECK(UkSensorPositionChecked(SensorPositionProbe,4214146u,-1,1,0)==kUkUnavailableSensorPosition);
        }
        CHECK(distinct==2 && sensor_position_calls==2);
        /* A foreign callback must traverse the tracking path, proving that
           suppressed native observations did not result from an inert mock. */
        g_native_faction=CHAOS_SQUIDS;
        ev.entity=949;
        OnSpawn(self,&ev.info,NULL);
        CHECK(ChaosTrackerHasEntity(&g_tracker,ev.entity));
        CHECK(trace_birth_logs==births+1);
        CHECK(g_roster_calls==calls && g_owned_alias.issued==issued);
        /* No native or synthetic actor requested. Toggle only the public host
           option. Verify the independent Heavy service stays in D12 mode. */
        CdHostOptions opts=cd_host_options_defaults();
        opts.theater_preset=CD_THEATER_CLONE_WARS;
        opts.heavy_seaf=CD_HEAVY_SEAF_CONSTANT;
        for(int off=0;off<=1;off++){
            opts.chaos_intensity=off?CD_CHAOS_OFF:CD_CHAOS_TOTAL_WAR;
            ChaosConfig c;
            ChaosApplyHostIntensity(&c,NULL,cd_effective_chaos_for_difficulty(&opts,12));
            CHECK(c.enabled==!off);
            CHECK(cd_effective_heavy_seaf_for_difficulty(&opts,12)==CD_HEAVY_SEAF_CLONE_WARS);
        }
        puts("PASS native_untracked=2 no_constructor=2 foreign_tracked=1 root=2 unavailable=4 D12_chaos_toggle=1 independent_heavy=1");
        return 0;
    }
"""


def replay(ref, sdk, zig):
    with TemporaryDirectory(prefix='vox-offline-') as name:
        tmp = Path(name)
        archive = tmp/'src.zip'
        subprocess.run(['git','archive',ref,'-o',str(archive), (MOD/'src').as_posix(),
                        (MOD/'tests').as_posix(),'forge-mods/shared'],cwd=ROOT,check=True)
        shutil.unpack_archive(archive,tmp)
        mod=tmp/MOD
        src=(mod/'src/chaos_invasions.c').read_text(encoding='utf-8')
        begin=src.index('static const float* CheckedSensorPosition(')
        end=src.index('static uint32_t CheckedRaycast',begin)
        sensor=hashlib.sha256(src[begin:end].encode()+(mod/'src/sensor_node_guard.h').read_bytes()).hexdigest()
        code=(mod/'tests/chaos_test.c').read_text(encoding='utf-8')
        marker='    TestSensorNodeBounds();'
        if code.count(marker)!=1:
            raise ValueError('unexpected test layout')
        probe=mod/'tests/vox_probe.c'
        probe.write_text(code.replace(marker,marker+'\n'+BODY),encoding='utf-8')
        exe=tmp/'vox.exe'
        subprocess.run([str(zig),'cc','-std=c11','-target','x86_64-windows-gnu','-O2',
                        '-Wall','-Werror','-Wno-unused-function','-DCHAOS_UNIT_TEST','-I',str(sdk),
                        '-I',str(mod/'src'),'-I',str(tmp/'forge-mods/shared'),str(probe),'-o',str(exe)],
                       cwd=tmp,check=True,env={**os.environ,'ZIG_LOCAL_CACHE_DIR':str(tmp/'.local')})
        run=subprocess.run([str(exe),str(tmp)],cwd=tmp,capture_output=True,text=True,timeout=90)
        if run.returncode or 'PASS native_untracked=2' not in run.stdout:
            raise RuntimeError(ref+' '+run.stdout[-300:]+' '+run.stderr[-300:])
        print(ref,sensor,run.stdout.splitlines()[-1],flush=True)


if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--sdk',type=Path,required=True)
    cli.add_argument('--zig',type=Path,required=True)
    args=cli.parse_args()
    for revision in VERSIONS:
        replay(revision,args.sdk.resolve(),args.zig.resolve())
