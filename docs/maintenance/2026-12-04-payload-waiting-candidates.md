# Payload and crash-effect candidates after short D12 audit

The short D12 run recorded one predictable Heavy SEAF `spawn_explosion` refusal for explosion130. This was the existing crash-impact probe, not one of the new Eagle profile payloads. `hellforge_content.h` names130, but the reviewed loader `kRefExplosions` catalogue has no130 package-closure row. Core crash effects39/153/81 are catalogued with zero external packages. Heavy `.10` now uses those directly and never probes130. Survivor, direct damage, passenger cleanup and extraction behavior are unchanged.

All seven non-strafing Eagle payload IDs194/417/359/75/229/193/331 have catalogue entries, but their packages may require loading. Chaos `.23/.24` discarded the SDK `HF_ACT_WAITING` result and advanced the impact step, so a package-loading impact could be lost. This is an actual API-semantics defect independently of whether that happened in the short run; that run did not log enough payload results to establish it.

Chaos `.25` retains the same step, fixed ground impact and existing reservations on WAITING, retries after0.1s, and keeps the existing five-second spline/run expiry. WAITING is logged once per retained step, accepted/refused results are logged with the exact numeric SDK code, and expiry records the remaining unexecuted steps. Friendly dispatch logs now include exact profile number and human stratagem name; actual action logs include run ID, step, projectile/explosion type and outcome. REQUESTED/QUEUED explicitly do not claim successful visual impact. Persistent WAITING expires rather than extending the run or flooding logs. Existing player clearance and resource/peer guards remain.

## Saved offline evidence

- `C:/Users/goode/Clonedivers-QA/dec03-chaos25-build.log`: strict native compilation; **34,630 native checks**, **1,339 LuaJIT menu checks**, **29 delivery checks** passed. Added WAITING→WAITING→REQUESTED fixture verifies identical impact and unconsumed step until accepted, with one waiting log; perpetual WAITING fixture verifies one expiry, one waiting log and at most51 calls under the existing fixed run budget.
- `C:/Users/goode/Clonedivers-QA/dec03-heavy10-build.log`: strict native compilation and **272 checks** passed, including no130 request, catalogued impact effects, survivor long exposure/direct-hit damage and passenger/extraction protections.
- Prior Chaos `.24` ZIP SHA remains `30de9efb847f719aac46e01d50da0bb4734238ff3175eb80d56a88b53287fb9a`; prior Heavy `.9` SHA remains `5a37544e8ff8eca6c9c26886c6a24af138ced3660adf2940310acdd445f49b1c`. Both retained in dist. Heavy build script now preserves earlier ZIPs.

## New candidate pins

| Candidate | ZIP bytes | SHA256 | ContentHash |
|---|---:|---|---|
| `forge-mods/chaos-invasions/dist/chaos-invasions-0.5.25.zip` |149028|`a590b6ea61c9656e82d5f85f43e093acfb65a853155e4462414f6f244038da79`|`53a2d6e6a7e2e38f9341dca0ff56a45f8806908dc5293c8097bbf8f0b54ea8d0`|
| `forge-mods/heavy-seaf-presence/dist/Clonedivers-Heavy-SEAF-1.2.0-clonedivers.10.zip` |142982|`59fb2adc841f89d4c51f6853cb5ed8cd86c6aa9c305ed368562f0bdf2b93a6d7`|`40199226d3682bc4c3bde88c799efc435f97ebb0db959c8796ae7a208441e415`|

Built using installed `D:/HellForge/app/sdk` through the existing build scripts. These are offline-qualified candidates only. All-eight actual effects still require observed SDK action results plus visual gameplay evidence; nominal rotation does not qualify them. Autonomous air runs remain D11/D12 gated, so an ordinary D1 functional test alone cannot cover their automatic rotation. No game call, staging, deployment, hook or new memory investigation was performed for this work.
