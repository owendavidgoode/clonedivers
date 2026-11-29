# CIS bridge fleet

The Clones droids-only appearance shard embeds `src/cis_fleet.lua` as a Bingus
Shared Loader addon. `tools/build_clones_r26.py` includes it in patch 35 for all
five texture tiers. Native-bots and Empire packs do not include this resource.

On game build 25480438, a settled ship scene gets three Providence capital ships
and six orbiting Vultures. The script uses engine scene-unit APIs, without AI
director or network spawn calls. It removes its units on scene changes and
recreates them on the next ship. Mission scenery is not implemented here.

The resource IDs must be available before spawning. Stingray IdString64 values
are temporary, so only their hex strings survive between frames. Lua root nodes
are one-based. Cleanup checks that the world still exists before touching units.
A script error cleans up its partial formation and stops retries; errors from
the original game update callback propagate unchanged.

Run `tests/fleet_test.lua` with the game's Lua VM, passing the source file as the
first argument. The fixture covers temporary IDs, root indices, missing
resources, duplicate loading, scene transitions, world destruction, partial
spawn failure, shutdown, and original callback returns/errors. Packaging tests
are in `tools/test_slim_lua_addon.py`.

Live QA: automatic packaged discovery, formation counts, and ship/mission/ship
cleanup were verified in HF session `bf17ef497edf47e4a91d725ad9c0f2c1`.
Providence silhouettes were visually verified. Vulture visibility, both droid
options, all texture tiers, and the final shutdown hardening still require the
remaining live matrix before release.
