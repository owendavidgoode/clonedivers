# Ethan’s Linux Forge 2.4.0 checks

Use an x86-64 Linux machine, Python 3.11 or newer, your own user account and the approved Forge candidate. Keep the entire portable directory together, including `forge/` and any supplied local appearance files. The separate Steam edition has its own installation. Leave Steam launch options, saves and ordinary game files alone. Keep a separate, disposable QA prefix outside `steamapps`. Do not use sudo to run these tools or install a replacement runtime for a missing prerequisite.

## Before play

1. Compare the package checksum against the independently supplied build receipt. Verify both the launcher and bridge came from the same build. Obtain both the **launcher** and **bridge** executable SHA256 values from the build owner. Start a fresh baseline if either file changes. A checksum inside the same untrusted package cannot establish provenance.
2. Use approved Forge setup normally. Confirm it shows the intended dedicated prefix, supported build 25480438, Forge 0.5.0-beta and engine 0.1.58. Stop if the sandbox, ownership, update or account checks fail. Keep the original failure. Avoid sharing raw logs, codes, profile files or account screenshots.
3. Run the offline tests and take a baseline after setup, before your first launch. Replace the sample paths and both checksums. Use a fresh private results directory. Avoid shared or synced directories.

```bash
umask 077
qa="$HOME/qa/ethan"
app="$HOME/qa/Clonedivers"
forge="$HOME/qa/dedicated/pfx/drive_c/HellForge"
launcher_sha='replace-with-reviewed-launcher-digest'
bridge_sha='replace-with-reviewed-bridge-digest'
python3 -B "$qa/test_collect.py" || exit 1
python3 -B "$qa/test_memory.py" || exit 1
results=$(mktemp -d "$HOME/forge-checks.XXXXXXXX") || exit 1
cd "$results" || exit 1
common=(--app "$app" --forge "$forge" --launcher-sha256 "$launcher_sha" --bridge-sha256 "$bridge_sha")
python3 -B "$qa/collect.py" "${common[@]}" --out install.json
```

The collector never starts an app, sends data, alters a prefix or reads account payloads. It checks pinned filenames, executable headers, build metadata, profile and receipt presence. It reads only a named completed session’s structured result. Output excludes names, paths, account IDs, run IDs, free text and error messages. It reports `checksPassed` for the requested checks only. Exit 0 means those checks passed, 1 means evidence was incomplete or failed and 2 means the input was refused. Keep the local JSON and review it before deciding what to share. If the build changes, make a new baseline.

## One row per completed run

- Start from Regular. Check ship arrival, deployment, return, ordinary menu quit and whether the launcher becomes ready. Check an immediate ordinary relaunch. Repeat in Clones, Commandos, Empire, then Regular again. Use the recommended tier and the highest and lowest safe tiers. Keep mode, tier, enabled options and party role separate in local notes.
- If the owner authorized account testing, use the ordinary verified sync. Never enter any account code into this tool. Compare previously owned pages, individually reopen the owned set, confirm locked pages remain locked and check persistence after a restart. The known fixture has 16 owned pages. Use the actual count for your own test account. Do not purchase, grant, restore, edit or reset anything. A receipt only proves a file exists. If sync is unavailable, leave progression skipped and mark it unverified.
- Check unchanged bindings, DPI and focus, intro sound and captions, voice picker and ordinary equipment. Compare the blue FX-12 dome in Clones with crimson in Empire. Check the E-Web stays red while ship effects stay green in clear weather and smoke. Stop for missing audio, a stuck launch, instability, unexpectedly changed ownership or performance pressure. After a naturally occurring failure, record the outcome locally. Retry once through the supported launcher only when it has finished cleanup. Do not induce a crash, force-kill, clear locks or modify system limits.
- For co-op, use only a consenting invited QA party on matching builds. Keep all join details private. Separate solo from host and guest. Only run host migration with explicit coordination.

After the session finishes, use the 32-hex **local directory name** under `$forge/logs/sessions` containing that run’s `result.json`. No code is needed. A pre-baseline, unfinished or mismatched result is refused. Example flags below illustrate a successful Empire run. Set each observation to `yes`, `no` or `skip` according to what you actually saw. Omit the progression flags entirely when not testing that feature.

```bash
read -r -p "Local result folder name: " run
python3 -B "$qa/collect.py" "${common[@]}" --baseline install.json --session "$run" \
  --mode empire --tier lighter --ship yes --mission yes --returned yes --relaunch yes \
  --progression existing --owned 16 --locked yes --persisted yes --out empire-lighter-01.json
unset run
```

Modes are `regular`, `clonedivers`, `commandos` and `empire`. Use `full`, `lighter`, `reduced1024`, `reduced512` or `potato256`. Progression can be `sync`, `existing` or `skip`. Observations are manual. The tool does not infer a visible ship, mission, purchased content or rendered tier from the launcher’s status. A failed launch without a complete record remains a failure. Keep a short local note with the stage and whether the next normal attempt succeeded.

## Optional local memory comparison

Use a separate run for this check. Keep the same Forge launcher open throughout. Start with no game running or launching.

1. In **Settings**, choose **Save Report…** and note the newly saved ZIP. This is the idle snapshot. Launch one game. Record the mode, tier and times of the ship, missions and returns in your own notes.
2. Quit through the game menu. Wait for Forge to report that the session has ended. Save a second report immediately. Keep the launcher open, leave the game closed and wait at least five full minutes after saving.
3. Save a third report. Compare the three local ZIPs from the private results directory. Enter paths in order when prompted. Keep the ZIPs private. They include more diagnostic information than this comparison needs.

```bash
read -r -p "Idle report path " idle
read -r -p "Ended report path " ended
read -r -p "Five-minute report path " after
python3 -B "$qa/memory.py" --idle "$idle" --ended "$ended" --after "$after" --out memory-01.json
unset idle ended after
```

The reader opens only `memory-telemetry.json` in each ZIP. Exit 0 indicates consistent observations, 1 indicates incomplete evidence and 2 indicates refused input. In a coherent comparison, `afterMinusIdleSystemBytes` gives each available system counter’s change from idle to the final report. An incomplete run still deserves review. Keep the first failure. Any restart, new session or changed build needs a fresh comparison.

The launcher samples about every 15 seconds while active and retains the latest 512 points. The first and last samples can fall outside the game process lifetime. A missing or ambiguous process splits a series. A match by name alone cannot establish ownership or prove that cleanup succeeded. Compare report-time system memory separately from the last in-game readings. Retained system memory can include other applications and caches.

- Anonymous, file-backed and shared resident memory are components of RSS. Avoid adding them to RSS again. Swap is separate. Missing values appear as `null`. See [Linux process and memory counters](https://docs.kernel.org/filesystems/proc.html).
- Requested GPU buffers and resident GPU storage can overlap. Compare the columns separately. Each depends on the driver and kernel. See [DRM client usage statistics](https://docs.kernel.org/gpu/drm-usage-stats.html).

This comparison cannot establish frame pacing, identify a leak or certify a build.

## Remaining evidence

The separate run collector `collect.py` does not record audio, video, inputs, system metrics or private chat. Windows WASAPI controls cannot qualify Proton. Listen and report only your own observations unless a separate approved game-only audio route has demonstrated isolation using simultaneous independent tones on this machine. Never use desktop mix or microphone. Repeat quiet, crowded and wrong-item controls separately. Keep performance sampling separate and approved. Compare matched conditions at idle, ship, mission, return and after exit. Include frame times, resident memory, video memory, shared GPU memory and swap where available. Missing telemetry stays unknown. One successful run does not establish long-session stability, crash recovery or cross-platform co-op.
