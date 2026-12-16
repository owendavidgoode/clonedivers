# Doubled Stratagems 0.1.0

Private QA experiment for HellForge SDK 20 and build 25480438. Set `enabled=1` in
`options.ini` on matching gameplay installs before starting a session. Default off.
Remove this mod or restore `enabled=0` and restart to roll back.

D11 and D12 keep the four player picks. Four automatic bonuses follow them, starting
with Precision Strike, Shield Generator Relay, Supply Pack and Machine Gun Sentry.
Duplicates draw deterministic replacements from the vanilla pool. Reinforce, SOS,
Resupply and other existing mission grants stay separate. The mod does not edit
the loadout picker, saved profiles, difficulty registration or the engine grant patch.

The post-builder requires four incoming picks, the standard mission prefix, unique
known stock types and space for all four additions inside 16 HUD slots. It copies
initial mission grant state and resolves each type's uses through the game.
The post-layout pass recognizes the bonus sequence and uses the measured native
widgets in a four-column grid. It updates both slide endpoints and invokes the
stock position setter. If it cannot identify the entries it leaves the layout alone.

Run `build-offline.ps1` with `-Cli`, `-Zig`, `-BuildRoot` and `-Out` for a private
source ZIP, DLL and synthetic regression host. The build copies the shared
difficulty reader from Chaos when building in the repo.

QA must check the runtime pin log, incoming slot ordering, grant and HUD log lines,
viewport fit at different HUD scales, arrow input, uses, cooldowns, death/rejoin,
peer agreement, loadout persistence and rollback. Static fixtures cannot prove these.
Keep out of stable distribution until validated.
