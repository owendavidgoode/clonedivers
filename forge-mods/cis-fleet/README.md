# Clone Wars Skybox Battle Fleet (`cis-fleet` v0.3.11)

After confirmed bridge travel, sparse live-camera censuses receive a three-second grace period before falling back to ordinary formation creation, and six live-camera seconds cap recovery across intermittent reference readings.

Fleet cleanup now retries one interrupted world lookup during a transition or
shutdown. If the world has gone away or its identity remains uncertain, cleanup
stops. A failed destroy request is never repeated.

During bridge travel, an empty sample between the departing and arriving ships
keeps the old references available for comparison. A new formation waits for
confirmed replacements. Parked flashes and retired ships give up handles
as soon as they observe a death. Reuse between two checks can still go undetected.

The Clones droid appearance options use `src/cis_fleet.lua` as a Bingus
Shared Loader addon in `9ba626afa44a3aa3.patch_35`. Updating the Lua source
requires rebuilding the affected appearance packages.

On game build `25480438`, both settled bridge orbit (`game == 3`) and planetary
mission skyboxes (`game == 4`) show Republic (one *Venator*, one *Acclamator* and six *ARC-170s* in orbit) and
CIS (*Lucrehulk*, *Providence* and *Vulture Droid*) formations. With all
resources available, the fleet uses 41 pooled render units in orbit and
45 on the surface. These cosmetic units use no `EntityManager` slots.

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
publishes live `{ x, y, z, yaw, kind }` world coordinates for up to 2 Republic
(`friendly`) and 5 CIS (`enemy`) capital hulls for `chaos-invasions`.

The standalone Lua fixtures in `tests/fleet_test.lua` and
`tests/bridge_lifecycle_test.lua` cover destination loss and reuse, flight
alignment, 30 simulated minutes of pooling, origin updates, fallbacks,
scene changes, retired handles, missing flash renderers, bridge arrival
timing, shutdown and callback errors.
