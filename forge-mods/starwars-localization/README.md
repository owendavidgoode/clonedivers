# Star Wars Localization Bridge (`clonedivers.starwars-localization` `0.2.18`)

0.2.18 supplies missing titles and descriptions for 29 observed stratagem rows, including type 28 artillery. It aligns the Clones MG-206 with DC-15LE Heavy Repeater and times five Death Star captions to the Empire bridge recordings. Scrambler uses the same key for its uppercase title and description, so the title stays intact.

0.2.17 corrects twelve Imperial mission captions and thirteen Republic command captions to match their recordings. The playback and timing are unchanged.

0.2.16 leaves existing captions alone if two custom files offer conflicting TEXT at the same highest numeric patch priority, including numbers with leading zeroes.

0.2.15 corrects nine Empire subtitles for ship dialogue, a squad callout and radio warnings. The selected clips and caption timings are unchanged.

0.2.14 matches the Imperial officer’s “The Rebel must be stopped.” subtitle to both voice takes and preserves the 1.87 second timing.

Per-player (`gameplay: false`, `coop: per-player`, SDK 16–20, build `25480438`) runtime localization bridge (`0.2.17`) for **Clonedivers** and **EmpireDivers**:

1. **Forge Credits Multi-Table Restoration:** Restores all `14` US English `TEXT` tables (`20,306` strings) in memory whenever HellForge's auto-generated `forge-credits` patch stages last in `9ba626afa44a3aa3`, while protecting every `Forge Credits` string (`"forge credit"`, case-insensitive) and `WARBOND LOCKED` (`0xF8AD8A16`) globally across all baseline US tables.
2. **Curated Helldivers 2 Counterpart Descriptions:** Adds `(Replaces <Vanilla Name>)` / `[Vanilla: <Vanilla Name>]` citations for renamed weapons, boosters, vehicles and stratagems in Clonedivers and EmpireDivers. The supported-build audit maps 301 of 337 named SDK entries. Of those, 293 match normalized titles and eight use reviewed native keys. The remaining 36 labels include internal actions and variants without confirmed UI links. Unchanged native names are counted separately from renamed entries with citations. This does not establish complete catalogue or runtime UI coverage.
3. **Overloaded Gonk Droid in both packs**. Updates the mission `NUX-223 Hellbomb` display name from `"Proton Bomb"` to **`"Overloaded Gonk Droid"`** (`0x0772BEDB`, `0xEDC80AFC`, `0xEF0D2866`), updates non-voiced Hellbomb mission call-in prompts, and appends `[Vanilla: NUX-223 Hellbomb]` to all Hellbomb descriptions in both modes.
4. **EmpireDivers `DSS` = `DS-1 Death Star`:** Replaces all Democracy Space Station (`DSS`) titles, tactical actions (`Eagle Storm` -> `TIE Fighter Squadron Sweep`, `Orbital Blockade` -> `Imperial Fleet Blockade`, `Heavy Ordnance Distribution` -> `Superlaser & Turbolaser Support`), HUD bombardment timers, Galactic Map banners, construction phases, and crew/news subtitles in EmpireDivers with Imperial Death Star equivalents (`0` remaining `DSS` or `SEAF` leaks).
5. **Topmost & Clobbered Support:** Serves curated v2.3 overrides even when the Star Wars pack's `TEXT` archive is already topmost (`SW_LOC_CURATED_LOADED`), and stays completely inactive (`0` hooks) in Regular/Vanilla Helldivers 2.
6. **Custom intro captions:** The bridge suppresses the vanilla recruitment caption (`0xE7E443A0`) only when the current mode and the highest-priority startup movie match. It verifies the exact BINK stream extent against the Clones/Commandos Venator or Empire film. A missing, damaged, unknown or wrong-mode movie leaves the caption to the game. Regular mode and other dialogue keep their existing behavior.

7. **Empire voice picker** shows Imperial Voice 4 for the clean Imperial slot in both text styles. The former encrypted voice is absent from the active catalog. Armor names and other modes are unchanged.

0.2.13 checks that the intro movie descriptor is complete and outside the directory tables before trusting its companion stream. A damaged or truncated patch can no longer select the wrong narration captions.

0.2.12 stops the bridge from restoring older captions when it cannot read a newer provider beneath Forge Credits. A valid archive without the requested table still lets the search continue. A scan error leaves the game's own text in place. Repair the damaged pack and restart to load its captions.

0.2.11 aligns the Clones and Commandos twenty-second departure warning with the original pilot speaking as Pelican 1. Only the timed C6C583A5 caption changes. Both approved US banks must be present, the corresponding replacement stream must be absent, and the original LAAT-1 caption and timing must match. The three abort checks remain independent of this warning. Earlier packs with a custom warning retain their own caption. Empire and display names remain unchanged.

0.2.10 keeps the original flag and ship names in their assigned descriptions in both modes, and restores the Eagle Rearm citation in Empire. Four descriptions per mode use the correct verbs for lighting. The SEAF Artillery alternate description remains unchanged.

0.2.9 aligns two Empire extraction abort captions with the pilot’s spoken “Troopers.” The third line retains “Stormtroopers.” Mission Control now reports “Man down! Deploying reinforcements.” in Clones and Commandos and “Trooper lost. Sending replacement.” in Empire. All timings and extraction instructions stay unchanged.

0.2.8 updates two timed Empire support lines to say “Give the troopers space to work.” Both selected r60 takes use “troopers.” The timestamps, mission prompts, Clones and Commandos captions and all recordings stay unchanged.

0.2.7 aligns 11 Empire and 7 Clones/Commandos timed lines with the selected dialogue, including Death Star, TIE and Republic lines. The original timestamp markers, display names outside subtitles and all voice recordings are unchanged. The private source comparison used r31 and r60. Recheck these lines when changing the recordings.

0.2.6 aligns three Clones and Commandos extraction-abort subtitles with the original game audio restored in appearance r31. Only the timed lines `3163f674`, `a70b2295` and `f4462291` change. Their existing timestamps and punctuation stay intact. Two exact pilot banks must be present, the three custom stream overrides must be absent, and the expected Clone actor and aircraft names must still be in those timed lines. Missing evidence retains the pack captions. Empire, Regular, unrelated pilot lines and all LAAT display names remain unchanged.

To exercise the private regression controls, set `SW_LOC_CLONES_EXPORT` to a new r31 mixed export, `SW_LOC_CLONES_OLD_EXPORT` to a retained r30 mixed export and `SW_LOC_EMPIRE_EXPORT` to r60 before the offline build. The older view must retain the custom stream overrides. The test reads the exports without installing anything. Matching route metadata does not replace in-game subtitle and playback checks.

0.2.5 aligns the mission Gonk display and call-in prompts in both modes. The B-100 backpack, aircraft payloads and spoken lines remain distinct. The Clones invasion title and DSS cooldown now keep the native formatting without unbound placeholders. The MG-206 remains the DC-15LE Heavy Repeater in Clones. Its description cites the Heavy Machine Gun. The DC-15A title belongs to the StA-52.

0.2.4 adds movie verification during localization setup. It reads the winning film once in 32 KiB blocks using Windows SHA256. For optional read-only tests set `SW_LOC_CLONES_EXPORT` and `SW_LOC_EMPIRE_EXPORT` to the Commandos r30 full and Empire r59 or r60 full launcher exports with all default options. The tests also exercise a later movie override in a separate temporary fixture.

0.2.3 corrects the coverage claims in this README and the package description;
its C sources are unchanged from 0.2.2.

0.2.2 corrects the M-102 Gunner, M-103 Supply and M-104 Incinerator FRV counterpart
citations in both modes. It also restores the supported-build `#V_ONE` ammo
modifier and Operation-order location placeholders in Clones/Commandos.
It removes unbound grade/percent placeholders from the enemy resistance label;
the native UI already displays those values in its separate value column.
The candidate has 31 Clones and 128 Empire curated entries. Source/asset audit
and offline tests are separate from the remaining actual UI acceptance; see
`docs/maintenance/2026-11-30-assets-audio.md` in the development repository.
