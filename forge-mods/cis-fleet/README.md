# Star Wars Skybox Battle Fleet (`cis-fleet` v0.4.0)

Both Clones (`9ba626afa44a3aa3.patch_35`) and Empire (`9ba626afa44a3aa3.patch_1074`)
embed `src/cis_fleet.lua` (`9283799d76d06123.a14e8dfa2cd117e2`) as a Bingus
Shared Loader addon. Updating the Lua source requires rebuilding the affected
appearance or vista packages.

On game build `25480438`, both settled bridge orbit (`game == 3`) and planetary
mission skyboxes (`game == 4`) render faction-matched skybox battle formations
using 41 pooled render units in orbit and 45 on the surface at zero
`EntityManager` slot cost:

- **Clones (Clone Wars):** Republic (*Venator*, *Acclamator*, and *ARC-170*
  wings firing blue turbolasers) vs. CIS (*Lucrehulk*, *Providence*, and
  *Vulture Droid* wings firing red turbolasers).
- **Empire (Galactic Civil War):** Imperial Navy (*Imperial Star Destroyer*,
  *Arquitens*-class light cruiser, and *TIE/LN* wings firing green turbolasers)
  vs. Rebel Alliance (*MC80* winged cruisers, *EF76 Nebulon-B* escort frigates,
  *CR90* Corellian corvette, and *T-65B X-Wing* wings firing red turbolasers).

Each launched streak and impact flash tracks its destination hull. If the
destination disappears, the effect returns to the pool without leaving a
flash in empty space. Losing the source after launch still allows a streak
to reach a surviving hull. Reuse binds a new destination.

When a render unit dies, the fleet stops moving or destroying its handle
for the rest of that scene. Impact flashes skip missing renderers and use
the remaining pool. After a confirmed bridge transition, the three-second
settling interval starts with the first stable camera and reference sample.
The observer checks for arrival during scene warmup so short transitions
pay the delay once. A sparse reference sample during a confirmed cinematic
keeps the formation retired while the camera pose remains identity.

In planetary surface missions (`game == 4`), `_G.ClonediversCisFleet.orbital_origins`
(also aliased as `_G.ClonediversEmpireFleet.orbital_origins`) publishes live
`{ x, y, z, yaw, kind }` world coordinates (and 1-based `[1..3]` array coordinates)
for up to 2 `friendly` and 5 `enemy` capital hulls for `chaos-invasions`
hull-linked orbital salvos. In Empire mode, the friendly *Imperial Star Destroyer*
spawns the resident `7dcb6f44af36ada1` vista resource overhead while enemy Rebel
hulls never use friendly ISD unit IDs, keeping `chaos-invasions` `native_origins`
unambiguous on every planet.

`python tools/clonewars_v23/run_fleet_test.py` runs all three standalone Lua
fixtures — `tests/fleet_test.lua`, `tests/bridge_lifecycle_test.lua`, and
`tests/empire_fleet_test.lua` — and fails if any fails. `--test <file>` runs one.
