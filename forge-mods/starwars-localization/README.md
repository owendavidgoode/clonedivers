# Star Wars Localization Bridge (`clonedivers.starwars-localization` `0.2.3`)

Per-player (`gameplay: false`, `coop: per-player`, SDK 16–20, build `25480438`) runtime localization bridge (`0.2.3`) for **Clonedivers** and **EmpireDivers**:

1. **Forge Credits Multi-Table Restoration:** Restores all `14` US English `TEXT` tables (`20,306` strings) in memory whenever HellForge's auto-generated `forge-credits` patch stages last in `9ba626afa44a3aa3`, while protecting every `Forge Credits` string (`"forge credit"`, case-insensitive) and `WARBOND LOCKED` (`0xF8AD8A16`) globally across all baseline US tables.
2. **Curated Helldivers 2 Counterpart Descriptions:** Adds `(Replaces <Vanilla Name>)` / `[Vanilla: <Vanilla Name>]` citations for renamed weapons, boosters, vehicles and stratagems in Clonedivers and EmpireDivers. The supported-build audit maps 293 of 337 named SDK entries; 44 labels remain unmapped to UI text. Unchanged native names are counted separately from renamed entries with citations. This does not establish complete catalogue or runtime UI coverage.
3. **Clonedivers Overloaded Gonk Droid (`NUX-223 Hellbomb`):** Updates the Clonedivers `NUX-223 Hellbomb` display name from `"Proton Bomb"` to **`"Overloaded Gonk Droid"`** (`0x0772BEDB`, `0xEDC80AFC`, `0xEF0D2866`), updates non-voiced Hellbomb mission call-in prompts, and appends `[Vanilla: NUX-223 Hellbomb]` to all Hellbomb descriptions in both modes.
4. **EmpireDivers `DSS` = `DS-1 Death Star`:** Replaces all Democracy Space Station (`DSS`) titles, tactical actions (`Eagle Storm` -> `TIE Fighter Squadron Sweep`, `Orbital Blockade` -> `Imperial Fleet Blockade`, `Heavy Ordnance Distribution` -> `Superlaser & Turbolaser Support`), HUD bombardment timers, Galactic Map banners, construction phases, and crew/news subtitles in EmpireDivers with Imperial Death Star equivalents (`0` remaining `DSS` or `SEAF` leaks).
5. **Topmost & Clobbered Support:** Serves curated v2.3 overrides even when the Star Wars pack's `TEXT` archive is already topmost (`SW_LOC_CURATED_LOADED`), and stays completely inactive (`0` hooks) in Regular/Vanilla Helldivers 2.
6. **Custom intro captions:** Suppresses only the vanilla recruitment film's timed narration (`0xE7E443A0`) in Star Wars modes. That narration does not describe the replacement movies. Other subtitles and Regular mode remain intact.

0.2.3 corrects the coverage claims in this README and the package description;
its C sources are unchanged from 0.2.2.

0.2.2 corrects the M-102 Gunner, M-103 Supply and M-104 Incinerator FRV counterpart
citations in both modes. It also restores the supported-build `#V_ONE` ammo
modifier and Operation-order location placeholders in Clones/Commandos.
It removes unbound grade/percent placeholders from the enemy resistance label;
the native UI already displays those values in its separate value column.
The candidate has 29 Clones and 115 Empire curated entries. Source/asset audit
and offline tests are separate from the remaining actual UI acceptance; see
`docs/maintenance/2026-11-30-assets-audio.md` in the development repository.
