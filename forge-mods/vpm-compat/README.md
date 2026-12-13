# Vanilla Plus 0.2.1-clonedivers.5 compatibility candidate

If an entity reload is reported during the final startup probe, a fresh bounded retry window remains available. This guard affects startup only. Match Your Colors remains disabled.

The game-thread bootstrap retries temporarily unavailable module metadata
and unreadable layout or compatibility probes at 250 ms intervals, up to
eight checks in total. A read failure after the first write stays terminal. A new
entities-ready event can restart an exhausted read-only wait. Incompatible
layouts, changes to the verified vendor, write failures and vendor errors
remain terminal. Initialization runs at most once. This wrapper cannot reset
an individual upstream component after initialization.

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
disk. Match Your Colors v1.5 is deliberately refused at its dedicated initializer
(RVA 0x4AC90) before options, hooks, ticks or its worker can be registered. The
seven-byte pinned prologue becomes `mov eax,1; ret; nop`. The pack uses its
ordinary nonzero-init failure path, so its status may say initialization failed;
the wrapper log explicitly identifies the intentional disable. Settings cannot
re-enable it. Its uninitialized shutdown is a no-op. The other 24 registered
components (21 running in the supplied session, three disabled by upstream
Vanilla Plus conflict policy) retain their code, descriptors and settings.

Offline tests map the pinned DLL without loading DllMain, execute its actual
init-dispatch thunk and uninitialized MYC shutdown, verify the refusal result,
and compare every image byte outside the seven-byte patch. Read, pin, write,
readback and rollback failures keep the vendor entry point uncalled. These
checks do not substitute for a gameplay/Wine qualification run.

Late upstream initialization is intentional: the 0.2.1 distribution supports
initializing while the game is running. Its practical behavior, all component
startups, transitions, shutdown, and Linux/Wine still require qualification.
Live unload is disabled for this candidate. The loaded vendor module is retained
until process exit, since its callbacks and hooks may still refer to it.

The original upstream LICENSE is bundled unchanged. This does not claim to be
an upstream release or replace the unavailable 0.2.1 source with an older build.

Build with `uv run --no-project build.py --upstream <zip> --zig <zig.exe> --sdk <sdk>`.
The source may be the SHA-pinned original upstream ZIP or the SHA-pinned prior
0.2.1-clonedivers.1 compatibility ZIP, which preserves the exact upstream DLL,
license, icon and README. The original DLL SHA-256 is checked in either lane.
Keep compiler caches and TEMP/TMP under this mod's build directory.
