# Vanilla Plus 0.2.1 entity-layout compatibility candidate

This is an **unqualified development candidate**, not a published replacement.
HellForge 0.5 relocates the EntityManager descriptor array. Upstream 0.2.1
retains twelve compiled accesses to the old `0xF32F18` offset, causing water
diving and other avatar-dependent components to reject valid avatars.

The bootstrap retains the exact upstream 0.2.1 / `6b59e34` DLL (SHA-256
`420d881fd496acbc6fa630b9d8af6b3e8ee1bc2d5f2c9ee7fab0066892024e1b`).
It hashes the file with write/delete sharing denied before loading it. After
entity tables are ready, on the game thread, two record-access instructions and
two capacity witnesses must agree on a supported layout. All twelve upstream
instructions must match before their four-byte displacement operands change in
memory. Failed writes attempt exact rollback; the upstream entry point is never
called after any qualification or patch failure. No vendor binary is patched on
disk. The original component settings and code remain intact.

Late upstream initialization is intentional: the 0.2.1 distribution supports
initializing while the game is running. Its practical behavior, all component
startups, transitions, shutdown, and Linux/Wine still require qualification.
Live unload is disabled for this candidate. The loaded vendor module is retained
until process exit, since its callbacks and hooks may still refer to it.

The original upstream LICENSE is bundled unchanged. This does not claim to be
an upstream release or replace the unavailable 0.2.1 source with an older build.
