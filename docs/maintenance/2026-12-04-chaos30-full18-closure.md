# Chaos .30 D11 full18 closure

The ordinary native Bugs D11 attempt failed after six avatars died. It did not complete the primary objective or extraction and does not qualify sustained gameplay. Root observed the failed outcome around 17:08:50Z; landing receipt is 17:04:36.030954Z. The fixed 5400-second budget was preserved, not exhausted. Fixture: planet76 / operation102 / record89 / mission24 / type81 / seed3775428367 / tags1,4 / race2.

Run `20261204-105157-mods-hellforge`, PID22524, HF `9dc2574f5e114696ae1ae7ec1e6ddd01`. Owned stop exited0 and all135 targets restored; restored.json 53131 bytes SHA256 `098100f09276d0287685a9b3dddae6b454370354902ae77b0789cfd5ec046080`, UTC17:11:06.779297. No follow-up game calls were made by this auditor.

## Damage attribution

Amounts below are passive pre-armour event amounts, not UI HP loss. Exact source lines are preserved in CQA/dec04-chaos30-d11-full-18/passive-damage-exact.json.

|Avatar|Fatal UTC|Recorded fatal dealer/resource|Relevant preceding pressure|
|---|---|---|---|
|846|17:05:57.656|Warrior tier2 935 / 32541fc4ec7c9cdc|17:05:23.316 tank-heavycannon owner949 / 53d8919d7b8abd67 dealt48; Bug-family936 / a05bd1ec67b3ac4c dealt350 at17:05:53.284|
|1067|17:06:31.171|Warrior tier2 1098 / 32541fc4ec7c9cdc|Multiple Scavenger/Warrior hits; HMP owner974 / 282eb766c1ffa6a1 dealt16 at17:06:24.572|
|1178|17:06:56.811|Bug-family1214 / 672f7da17f3ba34a|Same actor35/75 and Warrior guard55 hits; precise species name not established|
|1235|17:07:13.449|Warrior tier2 1098 / 32541fc4ec7c9cdc|Big Warrior tier2 f79cd8bb654397df and Warrior55 hits|
|1259|17:07:40.270|Hunter tier2 1201 / 5ca832447445c0ba|Bug-family6b202392f4ab605e90, self-owned kind5 amount10, Hunter35 hits; self-event mechanism unknown|
|1293|17:08:37.340|Hunter tier2 1189 / 5ca832447445c0ba|Hunter55 at17:08:33.631 and Bug-family672f...35 at17:08:35.799|

All six fatal sources are Bug-family attackers. Resource identity does not independently prove whether a particular actor was native-director-created or mod-created. There is no recorded SEAF/friendly-Eagle fatal dealer or positive friendly-owned player hit in these captured timelines. HMP974 is positively linked to CHAOS_GUNSHIP_SPAWN at17:05:38.808; its16 hit is real hostile Chaos pressure, not the fatal source. Tank949's exact creator is not established by an entity birth record.

Initial CHAOS_LANDING17:04:34.715 had45-second grace; first normal wave17:05:19.769 is after that grace, HMP first appears17:05:38.808. There is no evidence here of the earlier loading-consumed initial-grace defect recurring. Respawn melee pressure and controller review gaps are not proof of a new source defect or permission to bypass health guards.

The separate friendly-payload-temporal-proximity.json compares only explicit-position friendly API payload rows within ±2 seconds of positive damage. The minimum horizontal separation in that bounded comparison is52.360m (tank-owned hit17:05:23 versus friendly run14 payload17:05:24.178). This is not complete projectile trajectory, visual impact, blast-radius or damage attribution proof; passive dealer/owner evidence remains stronger. No friendly-fire tuning defect is established by this run.

## Version-matched acceptance

runtime-audit-closed.json uses exact expected0.5.30, normal CloneWars D11, unchanged600-second floor. Nineteen census samples span271.738 continuous seconds: insufficient. Recognized EntityManager ground descriptors reach100 Bugs once; Bots/Squids remain0. These are not independently health-confirmed living enemy counts. Mature composition, requested heavy coverage, partial1–3 admission, >old-cap and lifetime>36 casualty-replacement runtime coverage remain insufficient/unobserved.

One Bots4 queue commit17:05:19.769 follows planned0,0,27 with committed0; spawn summary reports5 Bots at17:05:31.803, while census foreign counts remain0. This discrepancy needs constructor/census-recognition follow-up and cannot be reported as four visible delivered Bots. Squids4 proposal17:07:51.312 is refused no_live_mission_players. Logged admission bounds show no violation; no target/cap enlargement is justified by sparse samples.

All8 air payload profiles have accepted API statuses; impact/render/notice proof is separate. Three LAAT cargo releases and one shotdown are logged,33/33 packages released, no native fault/unsupported action/clock-freeze recorded. Near-player disappearance remains unknown. ReleaseQualified remains false. This failed D11 attempt does not qualify the upcoming corrected-bank D1 run in advance.
