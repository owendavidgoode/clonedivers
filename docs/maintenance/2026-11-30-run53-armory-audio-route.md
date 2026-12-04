# Run53 Empire armory and audio readiness

Prepared offline only. Root owns staging and gameplay. No installed file changes,
recording stream, live inspect, inputs, or backup relocation occurred here.

## Exact selection targets

The current supported catalogue is
`D:/ClaudeWork/clonedivers-lab/holistic-harness/agent/control-catalog-25480438.json`.
Saved Empire asset strings are in
`D:/ClaudeWork/qa/v230-holistic/localization-catalogue-supported-tables-20261130.json`,
table `7c7587b563f10985`.

| Slot | Native name | Expected Empire UI title | Inspect acceptance |
| --- | --- | --- | --- |
| Armor | DP-11 Champion of the People | LEGO Stormtrooper / LEGO STORMTROOPER | `outfit.armor == 0xE3AAA79D` |
| Helmet | DP-11 Champion of the People | LEGO Stormtrooper / LEGO STORMTROOPER | `outfit.helmet == 0xEF6D2AD3` |
| Secondary | P-19 Redeemer | Rapid Blaster Pistol / RAPID BLASTER PISTOL | `weapons.secondary == 0xED550938` |

Armor title string IDs: 2740153811 and 3555499414. P-19 title IDs:
151176181 and 1416711028. Description ID 2856919707 says
`A fully-automatic pistol with an extremely high fire rate, allowing for efficient crowd control. (Replaces P-19 Redeemer)`.
These are saved asset labels, not a new runtime lookup claim. Screenshot any
unexpected actual label and use selected ID readback to disambiguate it.

## Ordinary UI route and supported readback

1. At the ship armory, approach its visible interaction prompt using ordinary
   movement and use the displayed interaction action. Capture the resulting UI.
   No saved coordinate or walking duration is qualified for the next spawn.
2. Select the visible armor category and locate LEGO STORMTROOPER. Begin with
   one short arrow-key focus probe and a screenshot of the changed highlight/title.
   Root's actual run52 briefing showed arrows reliably moving M1, while
   `PlayerInput.point(x, y)` moved the Win32 cursor without moving the game's
   virtual UI cursor/focus. Armory-specific focus behavior still needs its own
   current screenshot witness. The point API remains available as bounded
   cursor transport only; its receipt does not prove an item was hovered.
3. With the staged `lab_keyboard_mouse` profile, ordinary menu Select is mapped
   to J, Space and Enter. `perform(keys=('J',), seconds=.1)` is the primary
   evidenced choice; Space is also evidenced in prior selectors. The existing
   `click(x,y)` helper points first, then uses the J alternative for left click,
   so it can select the old virtual focus instead of the requested coordinates.
   Do not use point-before-J/click as a qualified armory selection route without
   a current visible focus change. Observe one short key action before repeating.
   `scroll(ticks)` provides bounded ordinary wheel navigation, 1–12 ticks in
   either direction; use small increments and inspect the changed page.
4. Commit armor, then use `Controls.call('inspect')` and retain its receipt.
   Repeat for matching helmet and secondary with the IDs above. Preserve the
   initial `outfit.body`, cape and unrelated weapon selection. Do not use
   `Controls.loadout` or any native equipment setter for this fixture.
5. Exit the UI, retain a close ship image and readback, then check selected
   secondary and outfit again after landing. `weapons.secondary` is a saved
   profile field, not proof of which weapon is currently in hand. Ordinary weapon
   draw plus the visible model/magazine and subsequent gameplay are required.

**API limit:** current `controls.lua:api.inspect` returns applied outfit, saved
primary/secondary IDs, stratagems and player state. It does **not** return the
hovered row, item grid or focus index. Names come from screenshots before selection;
IDs are verified after ordinary selection. A repeated blind grid walk is not a
supported substitute.

Run14 `20261128-224930-mods-hellforge/observations/empire-ship-before-combat.png`
was viewed again: a human-proportioned Stormtrooper is visible, not a LEGO wearer.
Its first saved inspect also has different armor/helmet/secondary IDs. It qualifies
neither these selections nor LEGO body proportions. Its keyboard/hover receipts
establish input transport, not an armory row map.

## FRV audio capture and listening readiness

The default Python 3.11 and installed Python 3.13 lack `pyaudiowpatch`. This
offline dependency command succeeded without downloading or opening a device:

```powershell
uv run --offline --no-project --python 3.13 --with pyaudiowpatch --with pillow python -c "import sys,pyaudiowpatch,PIL; print(sys.executable); print(pyaudiowpatch.__file__); print(PIL.__version__)"
```

For the root's next active isolated session, from the development checkout:

```powershell
uv run --offline --no-project --python 3.13 --with pyaudiowpatch --with pillow python tools/forge-lab/record_game_audio.py frv-audio-hover-states-01 --seconds 75
```

Run recording in a separate worker with only root coordinating inputs. Wait for
`Recording output loopback`, retain three seconds of pre-roll, then board.
Capture HUD/state images at each boundary and retain ordinary input receipts.
The recorder validates the active session every quarter second, refuses existing
WAV names and non-loopback devices, and writes WAV + metadata to that run's
`audio` directory. No device availability or actual recording is qualified by
the dependency import check. Existing successful recording used
`Line (ZOOM L-8 Audio) [Loopback]`, stereo 44100 Hz, with no callback status flags;
the next run must record its actual device and callback status independently.

Use the already prepared eight-state procedure in `2026-11-30-assets-audio.md`
and blank `QA/next-asset-live-evidence-card.json`. Native and hover-bank runs remain
separate; do not change banks in a running game. Startup, stationary idle,
acceleration, moving coast, brake-to-zero, reverse, stationary return, and
exit/shutdown each require real visible state plus listening. Horn, gun, impact,
destruction and a second actually driven vehicle are separate observations.

Index a saved recording with `tools/analyze-frv-audio-capture.py --wav ...
--metadata ... --inputs .../player-input.jsonl --observations .../observations
--prefix frv-audio- --out ...`. This is stdlib-only. It correlates timestamps and
reports PCM statistics; it never accepts sound identity. Replay the retained WAV
with the app's local audio attachment/preview and note audible behavior per
phase. Whole-file offset correlation, nonzero PCM, or a delivered-but-undriven
second FRV do not close these gates. Recorder timestamps precede opening the
stream, so phase offsets remain approximate. Stop on masking combat, obstruction,
death or lost control and review partial evidence before another targeted phase.

No source defect was established in this readiness review. This plan does not
grant runtime acceptance to G36, FRV propulsion, or G30.
