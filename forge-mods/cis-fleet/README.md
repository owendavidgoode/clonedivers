# Clone Wars Skybox Battle Fleet (`cis-fleet` v0.3.0)

The Clones droids-only appearance shard embeds `src/cis_fleet.lua` as a Bingus
Shared Loader addon inside `9ba626afa44a3aa3.patch_35` alongside procedural
Republic *Acclamator*-class Assault Ships (`0x1d3164c519d7b0c1`), CIS
*Lucrehulk*-class Battleships (`0x552a186dd607b6a8`), and HDR ship-to-ship
turbolaser/impact VFX units (`bolt_blue`, `bolt_red`, `hull_flash`), registered
in resident orbital skybox package `0xd7c2e611770fa32f`.

On game build `25480438`, both settled bridge orbit (`game == 3`) and planetary
mission skyboxes (`game == 4`) spawn opposing Republic (*Venator* + *Acclamator*
+ dogfighting *ARC-170*s) and CIS (*Lucrehulk* + *Providence* + *Vulture Droid*s)
fleets exchanging continuous pooled broadside turbolaser salvos and hull impact
flashes (`43` pooled render units in orbit, `48` on planetary missions, zero
runtime spawn/destroy churn, `< 0.02 ms` per tick, zero `EntityManager` slots).

In planetary surface missions (`game == 4`), `_G.ClonediversCisFleet.orbital_origins`
publishes live `{ x, y, z, yaw, kind }` world coordinates for all `5` Republic
(`friendly`) and `5` CIS (`enemy`) capital hulls so `chaos-invasions` surprise
orbital strikes trace directly down from visible hulls overhead.

Run `tools/clonewars_v23/run_fleet_test.py` (or `tests/fleet_test.lua` on the
game's LuaJIT VM) to verify resource lifetime, 3D broadside & fighter tangent
alignment, 30+ minute zero-leak pooling, `orbital_origins`, fallbacks, world
transitions, and callback error propagation.
