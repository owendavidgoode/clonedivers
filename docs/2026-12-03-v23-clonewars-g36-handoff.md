# Clonedivers v2.3 — Clone Wars D12, G36 & G22 Handoff (`2026-12-03`)

## 1. Outcome Summary
- **All 10 Clone Wars v2.3 Playtest Upgrades:** Built, unit-tested, independently reviewed via `codex-cli` (`gpt-6-astra` / `gpt-6.2-astra`), and **loaded & played through in-game** across two continuous Difficulty 12 (`12 - CLONE WARS`) surface drops (`12m 45s` / `765s` on `PID 267360`, `0` native crashes, `0` crash dumps, `0` Lua errors, `140/140` SHA-256 lab restoration).
- **`G36` Matched LEGO `P-19` Hand Grip:** Completed Arm A (`A-selected-pair`) and Arm B (`B-native-pair`) live diagnostics (`Arm A == Arm B` empty claw on `draw`), root-caused the 45 cm vertical / 28 cm lateral human-wrist-to-LEGO-claw kinematic gap, shipped **`clonedivers.lego-compact-leaf-writer 0.2.5`**, and **proved live in-game** (`Arm C`) across `draw -> aim -> fire -> reload` (`gate-audit-g36-arm-c-cleanup.json`: `PASS_G36_GATE_CLOSED`).
- **`G22` Dedicated Melee `.7` Matrix (`12/12`):** Completed and independently audited the final 5 class × terrain cells (`run75..run79`: `Shovel` outdoor/city, `Hatchet` outdoor, `Machete` city, `Stun Lance` city uninjured `125/125` HP) -> `gate-audit-g22-melee7-12of12.json` (`PASS_12_OF_12_CELLS_QUALIFIED`).
- **Launcher Manifest & Playtest Shortcuts (`r17-7bf2`):** Updated `Clonedivers/Resources/forge-gameplay-build25480438-r17.json`, `docs/forge-preset-build25480438.json`, C# suites (`2,957/2,957` `Clonedivers.Tests`, `290/290` `Linux`, `331/331` `ForgeBridge` — all `exit 0`), and `C:\Users\goode\Clonedivers-QA\playtest-latest.ps1` (`playtest-clones.cmd` / `playtest-empire.cmd`).

## 2. Final Approved Candidate Artifacts & SHA-256s
1. **Clonedivers Content Pack (`2026.12.02-v8`):** `C:\Users\goode\Clonedivers-QA\exports\clones-full-v8\` (`48` archive triplets; `clones-full-v7` untouched as rollback baseline)
   - `patch_35`: `Acclamator` + `Lucrehulk` + `bolt_blue` + `bolt_red` + `hull_flash` Stingray `UNIT`s (`unit_safe == True`, `r = 2600 m` bounds) + `cis_fleet.lua` `v0.3.1` (`sha256: 766d52dedfa3209e5e5ed89a01d4c3a23b8a11262e6d8c1cde3a82ab3f5ab1e9`)
   - `patch_47`: CIS HMP Gunship `0x282eb766c1ffa6a1` + material/texture closure (`sha256: 7bf2abe4c3e031b4dbfcd7b8704f72aa88ed8c2d2dcc17d56b1ba014e494f0aa`)
   - `patch_22`: Rebased `FX-12` Shield Generator Relay Wwise v154 bank `0xe8a04c9d4ec99f36` (`22,530 B` native build `25480438` `HIRC` + `102/102` authored `.wem`s; `sha256: fbc1bf6dd540c70e35077b91912c6d73fcf6f9e4be821d64462287ff59f64a2`)
2. **`clonedivers.chaos-invasions 0.5.22`:** `forge-mods\chaos-invasions\dist\chaos-invasions-0.5.22.zip` (`144,232 B`, `sha256: 3dbe64e0522aaf8d2f0ceb70bd14a42f3d0004760caab275859f220b15aa9650`, `ContentHash: 457abb1593214b32a79db7ce85d746f4ea3ac1026da5829c218608e1bf840eb8`)
3. **`clonedivers.empire-tie-switch 0.4.0`:** `forge-mods\empire-tie-switch\dist\empire-tie-switch-0.4.0.zip` (`33,956 B`, `sha256: 06b5b3fc743c72c0bafc230b908999a314474761edce80508b29680624aef42d`)
4. **`local.faster-corpse-cleanup 1.0.6-clonedivers.4`:** `forge-mods\faster-corpse-cleanup\dist\faster-corpse-cleanup-1.0.6-clonedivers.4.zip` (`82,672 B`, `sha256: 085d4513fff4a8c20077df9095e079a863a7eecd269299affec48526b478ce8a`)
5. **`local.heavy-seaf-presence 1.2.0-clonedivers.8`:** `forge-mods\heavy-seaf-presence\dist\Clonedivers-Heavy-SEAF-1.2.0-clonedivers.8.zip` (`142,276 B`, `sha256: c8a80ce6014f45e89856e30f25552145b87e338728cda067ca43e938e8d20465`)
6. **`clonedivers.lego-compact-leaf-writer 0.2.5`:** `forge-mods\lego-compact-leaf-writer\dist\lego-compact-leaf-writer-0.2.5.zip` (`285,434 B`, `sha256: 170fdbb3a7f2723a836d0d32c768858c977d5bdfa54dddcf3fe50e2cd9393184`)
7. **`vibeslacker.dedicated-melee-slot 1.5.2-clonedivers.7`:** `C:\Users\goode\Clonedivers-QA\melee-slot-1.5.2-clonedivers.7-candidate\dist\dedicated-melee-slot-1.5.2-clonedivers.7.zip` (`62,607 B`, `sha256: f183384e577f21ae9835e2899df1bdd39d898b32f1cf18396c79a8cfc665e8bb`)

## 3. Primary Live Verification & Audit Receipts
- **Clone Wars D12 Run 2 (`0.5.22`, `PID 267360`):**
  - Log & safety verifier (`allHardSafetyChecksPass: true`): `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\phase2-run2-log-verification.json`
  - `140/140` SHA-256 restoration: `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\phase2-clonewars-d12-run2-restore-verification.json`
  - `FX-12` WASAPI 35s audio recording (pending human perceptual listen): `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\harness-home\runs\20261202-234419-mods-hellforge\audio\phase2-run2-fx12-shield-relay.wav`
  - Same-PID `G40` availability audit (`0/41` campaign planets had low-difficulty `<15m` Commando ops without reroller): `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\gate-audit-g40-phase2-availability.json`
- **`G36` Arm A / B / C Audits:**
  - `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\g36-matched-lego-ab-summary.json`
  - `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\gate-audit-g36-arm-c-cleanup.json` (`PASS_G36_GATE_CLOSED`)
- **`G22` `12/12` Melee Matrix Audit:**
  - `C:\Users\goode\Clonedivers-QA\qa\v230-holistic\gate-audit-g22-melee7-12of12.json` (`PASS_12_OF_12_CELLS_QUALIFIED`)

## 4. Open / Human-Review Notes
- **Human Audio Check:** Listen to `phase2-run2-fx12-shield-relay.wav` (`T+7.2s..35s`) to confirm perceptual Star Wars `FX-12` Shield Generator Relay sound quality.
- **Extraction Pelican (`0xef3a4136b21592cb`) Live Landing:** Hook/log non-interference (`0` hits across `68` SEAF LAAT shootdowns) is verified; full end-of-mission extraction landing is ready for Owen's next playtest via `playtest-clones.cmd`.
- **Co-op Air Sortie Visuals (`chaos-invasions 0.5.22`):** Low-altitude `World.spawn_unit` aircraft splines (`ARC-170`, `Y-Wing`, `Vulture`) read host-local `ChaosAirSorties.values` (ordnance projectiles/explosions replicate natively; joiner visual sync can be added later if desired).
- **`G40` Live Transition:** Current galactic campaign table had `0/41` low-difficulty `<15 min` Commando operations without `operation-reroller`; run when a Blitz/Commando operation rotates in on `D1..D4`.
