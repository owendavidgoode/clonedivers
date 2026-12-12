#!/usr/bin/env python3
"""Stage a reversible Clones lab candidate and record real game observations.

The production profile is never used. A durable backup precedes each changed
file; `stop` restores the installation after the harness restores its fixture.
This is a development tool and is not part of the published game pack.
"""
from __future__ import annotations

import argparse
import ctypes
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile
import time
import zipfile

if sys.platform == 'win32':
    ctypes.windll.user32.SetProcessDpiAwarenessContext(ctypes.c_void_p(-4))

from qa_locations import load_locations

_QA_LOCATIONS = load_locations(repo_default=Path(__file__).resolve().parents[2])
REPO = _QA_LOCATIONS['repo']
HARNESS = _QA_LOCATIONS['harness']
AREA = _QA_LOCATIONS['area']
FORGE = _QA_LOCATIONS['forge']
BACKUP_ROOT = Path('C:/Users/goode/Clonedivers-QA/rollback-backups')
BACKUP_RESERVE = 64 * 1024 * 1024
MODE_FOLDERS = {
    'clonedivers': 'clonedivers-26000000000000000000000000000001',
    'empire': 'empire-55000000000000000000000000000001',
    'commandos': 'commandos-b7bbad0b422f414eab999bf2bb4dbed6',
}
sys.path.insert(0, str(HARNESS))
from hd2h import builds, capture, hellforge, mission, navigate, session, winapi
from hd2h.paths import Paths
from hd2h.state import State
from hd2h.mailbox import Mailbox


def log(message: str) -> None:
    print(f'[{datetime.now(timezone.utc).isoformat(timespec="seconds")}] {message}', flush=True)


def digest(path: Path) -> str:
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def save(path: Path, data: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(path.suffix + '.tmp')
    with temporary.open('w', encoding='utf-8') as stream:
        stream.write(json.dumps(data, indent=2, default=str) + '\n')
        stream.flush()
        os.fsync(stream.fileno())
    temporary.replace(path)


def replace_verified(source: Path, target: Path, expected: str, previous: str | None) -> None:
    """Keep installed bytes intact until a complete same-volume copy is verified."""
    fd, name = tempfile.mkstemp(prefix=f'.{target.name}.stage-', dir=target.parent)
    temporary = Path(name)
    try:
        # Retain the writable descriptor across copystat, including read-only
        # source attributes. A failed copy never truncates the installed target.
        shutil.copy2(source, temporary)
        os.fsync(fd)
        if digest(temporary) != expected:
            raise ValueError('Staged temporary file hash mismatch')
        idle()
        current = digest(target) if target.exists() else None
        if current != previous:
            raise ValueError('Installed preimage changed during temporary copy')
        os.close(fd)
        fd = None
        temporary.replace(target)
    finally:
        if fd is not None:
            os.close(fd)
        try:
            temporary.unlink(missing_ok=True)
        except PermissionError:
            # copystat may have copied a read-only attribute onto our own temp.
            temporary.chmod(0o600)
            temporary.unlink()


class BackupIndex:
    """Index completed receipts once; verify only the backup chosen for reuse.

    Every indexed file is an immutable rollback object, never an installed file.
    Linking keeps each run's existing .bin path and restoration schema intact.
    """
    def __init__(self, root: Path):
        self.root = root.resolve()
        self.by_hash: dict[str, Path] = {}
        self.original_targets: dict[Path, Path] = {}
        if not root.exists():
            return
        self._plain_path(root)
        for manifest in sorted(root.glob('*/restoration.json')):
            self._plain_path(manifest)
            if manifest.stat().st_size > 4 * 1024 * 1024:
                raise ValueError('Historical rollback receipt is oversized')
            state = json.loads(manifest.read_text(encoding='utf-8-sig'))
            if state.get('phase') != 'restored':
                continue
            for row in state['changes']:
                if not row.get('backup'):
                    continue
                previous = row.get('previous')
                backup = Path(row['backup'])
                if (not isinstance(previous, str) or not re.fullmatch('[0-9a-f]{64}', previous)
                        or backup.suffix != '.bin' or backup.resolve().parent != manifest.resolve().parent):
                    raise ValueError('Historical rollback object escaped its receipt or has an invalid hash')
                self.by_hash.setdefault(previous, backup)
                self.original_targets[backup] = Path(row['target'])

    def _plain_path(self, path: Path) -> None:
        absolute = path.absolute()
        if not absolute.is_relative_to(self.root):
            raise ValueError('Rollback path escaped the backup root')
        for item in (absolute, *absolute.parents):
            if item.is_symlink() or item.is_junction():
                raise ValueError('Rollback paths must not be links or junctions')
            if item == self.root:
                break

    def preserve(self, installed: Path, saved: Path, expected: str) -> dict:
        """Finish a verified independent backup before the caller records/writes it."""
        self._plain_path(saved)
        if saved.exists():
            raise FileExistsError('New rollback object already exists')
        size = installed.stat().st_size
        source = self.by_hash.get(expected)
        if source is not None:
            self._plain_path(source)
            if not source.is_file() or source.stat().st_size != size:
                raise ValueError('Historical rollback object is missing or changed size')
            historical_target = self.original_targets.get(source)
            if source.samefile(installed) or (historical_target is not None and historical_target.is_file()
                                              and source.samefile(historical_target)):
                raise ValueError('Historical rollback object aliases the installed file')
            before = source.stat()
            if digest(source) != expected:
                raise ValueError('Historical rollback backup hash mismatch')
            after = source.stat()
            stamp = lambda stat: (stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns)
            if stamp(before) != stamp(after):
                raise ValueError('Historical rollback object changed during verification')
            try:
                os.link(source, saved)
            except OSError:
                # Cross-volume or unsupported hardlinks still use a fresh copy.
                # Never overwrite an existing destination after an uncertain error.
                if saved.exists():
                    raise
            else:
                if saved.samefile(installed) or stamp(saved.stat()) != stamp(after):
                    saved.unlink()
                    raise ValueError('Linked rollback object changed during preparation')
                return {'method': 'hardlink', 'source': str(source)}
        if shutil.disk_usage(saved.parent).free < size + BACKUP_RESERVE:
            raise OSError(f'Not enough rollback space: {size + BACKUP_RESERVE} bytes required before copy')
        created = False
        try:
            with installed.open('rb') as original:
                with saved.open('xb') as backup:
                    created = True
                    shutil.copyfileobj(original, backup, length=1024 * 1024)
                    backup.flush()
                    os.fsync(backup.fileno())
            shutil.copystat(installed, saved)
            if digest(saved) != expected:
                raise ValueError('Backup hash mismatch')
        except BaseException:
            if created:
                saved.unlink(missing_ok=True)
            raise
        self.by_hash.setdefault(expected, saved)
        self.original_targets[saved] = installed
        return {'method': 'copy', 'source': str(installed)}


def observation_path(folder: Path, label: str) -> Path:
    """Reserve a capture stem so repeat probes cannot erase earlier evidence."""
    folder.mkdir(parents=True, exist_ok=True)
    for index in range(1, 10001):
        stem = folder / (label if index == 1 else f'{label}-{index:02d}')
        if stem.with_suffix('.png').exists() or stem.with_suffix('.json').exists():
            continue
        try:
            # Exclusive creation also separates concurrent probes with one label.
            with stem.with_suffix('.reserved').open('x'):
                pass
            return stem
        except FileExistsError:
            continue
    raise RuntimeError('Observation label exhausted; refusing to overwrite evidence')


def idle() -> None:
    if winapi.processes('helldivers2.exe') or hellforge.runners():
        raise RuntimeError('A game or Forge runner is active; no staging/restoration is allowed')


def paths() -> Paths:
    return Paths.for_hellforge(FORGE, AREA / 'harness-home', 'clonedivers-armory')


def mode_settings(original: dict, prepared: dict) -> dict:
    """Apply the core exporter's mode/companion policy to a reversible fixture."""
    result = json.loads(json.dumps(original))
    selected = prepared['packId']
    overhauls = set(prepared['overhaulIds'])
    companions = set(prepared['modeCompanions'])
    required = set(prepared['requiredCompanions'])
    if selected not in overhauls or not required <= companions or overhauls & companions:
        raise ValueError('Invalid exported mode policy')
    disabled = set(result.get('disabled', []))
    disabled.difference_update(overhauls | companions)
    disabled.update((overhauls-{selected}) | (companions-required))
    result['disabled'] = sorted(disabled)
    return result


def code_archive_target(mods: Path, candidate: Path, expected_id: str | None = None) -> Path:
    """Replace the installed archive by manifest ID, keeping rollback exact.

    HellForge rejects both copies when versions share an ID; filenames are not
    version-selection policy. Never silently stage alongside a folder install.
    """
    def archive_id(path: Path) -> str | None:
        with zipfile.ZipFile(path) as archive:
            names = [n for n in archive.namelist() if n.endswith('hellforge-mod.json')]
            if len(names) != 1:
                return None
            return json.loads(archive.read(names[0])).get('id')
    wanted = archive_id(candidate)
    if not wanted:
        raise ValueError('Candidate must contain exactly one code-mod manifest')
    if expected_id is not None and wanted != expected_id:
        raise ValueError(f'Expected candidate {expected_id}, observed {wanted}')
    matches = [p for p in mods.glob('*.zip') if archive_id(p) == wanted]
    folders = [p for p in mods.iterdir() if p.is_dir() and not p.name.startswith('.')
               and (p/'hellforge-mod.json').is_file()
               and json.loads((p/'hellforge-mod.json').read_text(encoding='utf-8-sig')).get('id') == wanted]
    if folders or len(matches) > 1:
        raise ValueError(f'Ambiguous or folder-installed candidate: {wanted}')
    return matches[0] if matches else mods/candidate.name


def stage(prepared: Path, host_options: str = 'standard', frv_hover: Path | None = None,
          keyboard_mouse: bool = False, vpm_compat: Path | None = None,
          exclude_mods: tuple[str, ...] = (), chaos_candidate: Path | None = None,
          localization_candidate: Path | None = None,
          asset_overlay_directory: Path | None = None,
          asset_overlay_manifest: Path | None = None,
          asset_overlay_sha256: str | None = None,
          melee_candidate: Path | None = None,
          allocation_plan: dict | None = None) -> dict:
    idle()
    if (AREA / 'active-candidate.json').exists():
        raise RuntimeError('A candidate is already staged; stop/recover it first')
    data = json.loads(prepared.read_text(encoding='utf-8-sig'))
    selection = data['selection']
    mode = selection['Mode']
    if mode not in MODE_FOLDERS or selection['GameBuild'] != '25480438':
        raise ValueError('This staging scenario requires a pinned Star Wars mode')
    source = Path(data['output']).resolve(strict=True)
    target = FORGE / 'mods' / MODE_FOLDERS[mode]
    rows = []
    source_pins = {}
    for file in selection['Files']:
        name = file['Name']
        if Path(name).name != name:
            raise ValueError('Unexpected candidate path')
        candidate = source / name
        if candidate.stat().st_size != file['Size'] or digest(candidate) != file['Sha256']:
            raise ValueError(f'Candidate pin mismatch: {name}')
        source_pins[str(candidate)] = file['Sha256']
        rows.append((candidate, target / name))
    rows.extend((source / name, target / name) for name in ('manifest.json', 'clonedivers-export.json'))
    if frv_hover is not None:
        frv_files = json.loads((frv_hover/'bundle-report.json').read_text())
        expected_frv = {'9ba626afa44a3aa3.patch_1048'+suffix
                        for suffix in ('', '.stream', '.gpu_resources')}
        if (not isinstance(frv_files, list) or len(frv_files) != 3
                or any(not isinstance(file, dict) for file in frv_files)
                or {file.get('name') for file in frv_files} != expected_frv):
            raise ValueError('FRV candidate requires exactly one complete triplet')
        for file in frv_files:
            name = file['name']
            if name not in ('9ba626afa44a3aa3.patch_1048', '9ba626afa44a3aa3.patch_1048.stream',
                            '9ba626afa44a3aa3.patch_1048.gpu_resources'):
                raise ValueError('Unexpected FRV candidate archive')
            candidate = frv_hover/'bundle'/name
            if candidate.stat().st_size != file['size'] or digest(candidate) != file['sha256']:
                raise ValueError('FRV candidate pin mismatch')
            source_pins[str(candidate)] = file['sha256']
            rows.append((candidate, target/name))
    for name, version in (('chaos-invasions', '0.5.2'), ('empire-lego-yoda', '0.2.3'),
                          ('starwars-localization', '0.2.1')):
        archive = REPO / f'forge-mods/{name}/dist/{name}-{version}.zip'
        if name == 'chaos-invasions' and chaos_candidate is not None:
            archive = chaos_candidate
        if name == 'starwars-localization' and localization_candidate is not None:
            archive = localization_candidate
        rows.append((archive, code_archive_target(FORGE / 'mods', archive, 'clonedivers.'+name)))
    if vpm_compat is not None:
        rows.append((vpm_compat, code_archive_target(FORGE/'mods', vpm_compat)))
    if melee_candidate is not None:
        rows.append((melee_candidate, code_archive_target(
            FORGE/'mods', melee_candidate, 'vibeslacker.dedicated-melee-slot')))
    overlay = None
    overlay_args = (asset_overlay_directory, asset_overlay_manifest, asset_overlay_sha256)
    if any(value is not None for value in overlay_args):
        if not all(value is not None for value in overlay_args):
            raise ValueError('Asset overlay requires directory, manifest and manifest hash')
        import asset_overlay
        overlay_rows, overlay = asset_overlay.plan(
            *overlay_args, data, target, FORGE/'mods', [installed for _, installed in rows])
        rows.extend(overlay_rows)
    if allocation_plan is not None:
        import staging_noop
        allocation_plan = staging_noop.snapshot(allocation_plan)
        generated_rows = []
        if keyboard_mouse:
            generated_rows.append((FORGE/'userdata/profiles/clonedivers-armory/cloud/input_settings.config', 1024*1024))
        if 'packId' in data:
            generated_rows.append((FORGE/'mods/hellforge-mods.json', 1024*1024))
        if host_options == 'standard':
            generated_rows.append((FORGE/'mods/clonedivers-host-options.json', 1024*1024))
        # Recheck every credited no-op before any backup directory/source fixture.
        staging_noop.verify_layout(allocation_plan, rows, generated_rows)
    backups = BackupIndex(BACKUP_ROOT)
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    backup = BACKUP_ROOT / stamp
    backup.mkdir(parents=True, exist_ok=False)
    if keyboard_mouse:
        from lab_input_bindings import keyboard_mouse_alternatives
        target_input = FORGE/'userdata/profiles/clonedivers-armory/cloud/input_settings.config'
        fixture_input = backup/'lab-input-settings.config'
        input_text = keyboard_mouse_alternatives(target_input.read_text(encoding='utf-8'))
        if allocation_plan is not None:
            staging_noop.generated_text(allocation_plan, target_input, input_text)
        fixture_input.write_text(input_text, encoding='utf-8')
        rows.append((fixture_input, target_input))
    if 'packId' in data:
        settings_path = FORGE / 'mods/hellforge-mods.json'
        settings = json.loads(settings_path.read_text(encoding='utf-8-sig'))
        fixture = backup / 'mode-settings.json'
        selected_settings = mode_settings(settings, data)
        known = set(settings.get('order', [])) | set(settings.get('disabled', []))
        if set(exclude_mods) - known:
            raise ValueError('Isolation exclusions must name installed mod IDs')
        selected_settings['disabled'] = sorted(set(selected_settings['disabled']) | set(exclude_mods))
        if allocation_plan is not None:
            staging_noop.generated_text(allocation_plan, settings_path, json.dumps(selected_settings, indent=2, default=str) + '\n')
        save(fixture, selected_settings)
        rows.append((fixture, settings_path))
    elif mode != 'clonedivers':
        raise ValueError('Export the core mode policy before testing another universe')
    if host_options == 'standard':
        # These are the shipped defaults, not the user's persisted stress preset.
        # The shared file participates in the same durable rollback as assets.
        fixture = backup / 'standard-host-options.json'
        standard_options = {'format': 1, 'chaosIntensity': 'clone-wars', 'heavySeaf': 'clone-wars',
                       'theaterPreset': 'clone-wars', 'activeMode': mode,
                       'fasterCorpseCleanup': True, 'corpseTurboReaper': True,
                       'corpseDelaySeconds': 0, 'targetActiveUnits': 820, 'virtualTheaterBudget': 2050,
                       'spawnRadiusMinM': 55, 'spawnRadiusMaxM': 365, 'seafWaveCeiling': 78,
                       'mapRadiusPermille': 920,
                       'updatedUtc': datetime.now(timezone.utc).isoformat()}
        if allocation_plan is not None:
            staging_noop.generated_text(allocation_plan, FORGE/'mods/clonedivers-host-options.json', json.dumps(standard_options, indent=2, default=str) + '\n')
        save(fixture, standard_options)
        rows.append((fixture, FORGE / 'mods/clonedivers-host-options.json'))
    elif host_options != 'inherited':
        raise ValueError('Unknown host-options scenario')
    state = {'backup': str(backup), 'prepared': str(prepared), 'hostOptions': host_options,
             'isolationExclusions': list(exclude_mods),
             'frvHoverCandidate': str(frv_hover) if frv_hover else None,
             'localizationCandidate': str(localization_candidate) if localization_candidate else None,
             'meleeCandidate': str(melee_candidate) if melee_candidate else None,
             'assetOverlay': overlay,
             'changes': [], 'phase': 'staging'}
    if allocation_plan is not None and len(rows) != len(allocation_plan['rows']):
        raise ValueError('Allocation row count changed after generation')
    for row_index, (candidate, installed) in enumerate(rows):
        allocation_row = allocation_plan['rows'][row_index] if allocation_plan is not None else None
        if allocation_row is not None and staging_noop.verify_row(allocation_row, candidate, installed):
            # Never turn a credited no-op into a backup/copy, including on drift.
            continue
        overlay_pin = overlay['pins'].get(str(installed)) if overlay else None
        if overlay_pin:
            asset_overlay.verify_row(candidate, installed, overlay_pin)
        new = overlay_pin['sha256'] if overlay_pin else source_pins.get(str(candidate)) or digest(candidate)
        old = overlay_pin['previousSha256'] if overlay_pin else (digest(installed) if installed.exists() else None)
        if new == old:
            continue
        if allocation_row is not None:
            staging_noop.verify_row(allocation_row, candidate, installed)
        saved = backup / f'{len(state["changes"]):03d}.bin'
        preservation = None
        if old:
            preservation = backups.preserve(installed, saved, old)
        state['changes'].append({'target': str(installed), 'backup': str(saved) if old else None,
                                 'previous': old, 'candidate': new, 'preservation': preservation})
        save(AREA / 'active-candidate.json', state)
        idle()
        if overlay_pin:
            # Backup/receipt persistence can take time. Refuse drift before copy;
            # the post-copy check below still compares with the reviewed pin.
            asset_overlay.verify_row(candidate, installed, overlay_pin)
        if allocation_row is not None:
            staging_noop.verify_row(allocation_row, candidate, installed)
        replace_verified(candidate, installed, new, old)
        if digest(installed) != new:
            raise ValueError('Staged file hash mismatch')
    state['phase'] = 'staged'
    save(AREA / 'active-candidate.json', state)
    log(f'Staged {len(state["changes"])} changed files; originals backed up and profile default untouched')
    return state


def restore() -> None:
    idle()
    path = AREA / 'active-candidate.json'
    if not path.exists():
        return
    state = json.loads(path.read_text())
    for row in reversed(state['changes']):
        target = Path(row['target']).resolve()
        lab_input = (FORGE/'userdata/profiles/clonedivers-armory/cloud/input_settings.config').resolve()
        if not target.is_relative_to((FORGE / 'mods').resolve()) and target != lab_input:
            raise ValueError('Restore target escaped mods directory')
        current = digest(target) if target.exists() else None
        if current is not None and current not in (row['candidate'], row['previous']):
            raise ValueError(f'Concurrent edit; refusing to overwrite {target}')
        if row['backup']:
            backup = Path(row['backup'])
            if digest(backup) != row['previous']:
                raise ValueError('Rollback backup changed')
            if current == row['previous']:
                # A retry must not require space for another full copy of an
                # already restored file. Backup verification may have taken
                # time, so do not skip over a concurrent edit to the target.
                if (digest(target) if target.exists() else None) != current:
                    raise ValueError('Installed preimage changed during backup verification')
                continue
            replace_verified(backup, target, row['previous'], current)
            if digest(target) != row['previous']:
                raise ValueError('Rollback verification failed')
        elif target.exists():
            target.unlink()
    state['phase'] = 'restored'
    save(Path(state['backup']) / 'restoration.json', state)
    path.unlink()
    log('Original installation restored and SHA-verified')


def active() -> dict:
    value = State(paths().state).load()
    if not value or value.get('profile') != 'clonedivers-armory' or value.get('pid') not in session.running():
        raise RuntimeError('No active isolated lab game')
    return value


def accepted_mission_start(trace: Path, offset: int) -> dict | None:
    """Only accept a complete successful request written after this Ready press."""
    if not trace.exists():
        return None
    with trace.open('rb') as stream:
        stream.seek(offset)
        lines = stream.read().splitlines(keepends=True)
    for line in lines:
        if not line.endswith(b'\n'):
            continue
        try:
            event = json.loads(line)
        except (ValueError, UnicodeDecodeError):
            continue
        if event.get('path') == '/Operation/Mission/Start' and event.get('status') == 200:
            return event
    return None


def ordinary_ready(manifest: dict, *, inputs=None, check=None, deadline=None) -> list:
    """Ready is one input with an accepted backend trace, never a mission pass.

    The A03 route supplies its session-bound focus and briefing checks. Legacy
    callers retain a diagnostic launch only and cannot issue an A03 receipt.
    """
    from mission_driver import MissionTrace
    from ordinary_windows import foreground_input, require_private
    trace = Path(manifest['hellforge_run']) / 'backend/requests.jsonl'
    if inputs is None:
        def check(reserve=0):
            require_private(manifest, session.live_reads(manifest['pid'], builds.KNOWN['25480438']))
        inputs = foreground_input(manifest, check)
    if not callable(check):
        raise RuntimeError('missing ordinary Ready boundary')
    cutoff = min(deadline if deadline is not None else math.inf, time.monotonic()+20)
    cursors = []
    def before_send(reserve):
        check(reserve)
        if time.monotonic()+reserve >= cutoff:
            raise TimeoutError('Ready budget expired')
        cursors.append(MissionTrace(trace))
    inputs.perform(keys=('B',), seconds=.15, before_send=before_send)
    if len(cursors) != 1:
        raise mission.MissionError('expected exactly one ordinary Ready')
    cursor = cursors[0]
    while time.monotonic() < cutoff:
        if hasattr(inputs, 'foreground'):
            inputs.foreground()
        event = cursor.read()
        if event is not None:
            save(observation_path(Path(manifest['run']), 'accepted-mission-start').with_suffix('.json'), event)
            return [True, 'ordinary Ready and backend Mission/Start accepted', cursor]
        time.sleep(.2)
    raise mission.MissionError('Ordinary Ready produced no new accepted Mission/Start; launch is unqualified')


def ordinary_case(**options):
    """Use an isolated fixture and external review inbox. No implicit start."""
    from ordinary_actions import run_case
    return run_case(**options)


def snapshot(label: str) -> dict:
    if not label or any(c not in 'abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_' for c in label):
        raise ValueError('Invalid snapshot label')
    manifest = active()
    out = Path(manifest['run']) / 'observations'
    stem = observation_path(out, label)
    build = builds.KNOWN[manifest['facts']['build']]
    result = session.live_reads(manifest['pid'], build)
    result['capturedUtc'] = datetime.now(timezone.utc).isoformat()
    result['image'] = capture.shoot(manifest['pid'], stem.with_suffix('.png'))
    if result.get('state') in (3, 4):
        _, _, reader, deployer = mission._context(paths(), manifest, log)
        try:
            result['board'] = deployer.probe.board()
            result['control'] = deployer.probe.control()
            if result.get('state') == 4:
                probe = deployer.probe
                game = probe.ptr(probe.base + 0x3326340)
                level = probe.ptr(game + 0xAE288) if game else None
                director = probe.ptr(probe.base + 0x3326D10)
                result['missionDifficulty'] = {
                    'level': probe.u8(level + 0xF9) if level else None,
                    'director': probe.u32(director + 0x518C4) if director else None,
                }
        finally:
            reader.close()
    save(stem.with_suffix('.json'), result)
    log(f'Observation {stem.name}: {result.get("state_name")} -> {out}')
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest='command', required=True)
    start = sub.add_parser('start')
    start.add_argument('--prepared', type=Path, default=Path('D:/ClaudeWork/qa/v230-resume/live-feedback/prepared.json'))
    start.add_argument('--intro', action='store_true')
    start.add_argument('--record-intro', action='store_true', help='Capture untouched startup frames and output audio for 100 seconds')
    start.add_argument('--host-options', choices=('standard', 'inherited'), default='standard')
    start.add_argument('--frv-hover', type=Path)
    start.add_argument('--keyboard-mouse', action='store_true', help='Use reversible J/K mouse-action alternatives in the isolated profile')
    start.add_argument('--vpm-compat', type=Path, help='Stage the explicit VPM compatibility candidate with durable rollback')
    start.add_argument('--exclude-mod', action='append', default=[], help='Temporarily disable an installed mod ID for crash isolation; restored on stop')
    start.add_argument('--chaos-candidate', type=Path, help='Explicit Chaos candidate archive for reversible validation')
    start.add_argument('--melee-candidate', type=Path, help='Explicit Dedicated Melee Slot candidate with durable rollback')
    sub.add_parser('stop')
    sub.add_parser('ship')
    sub.add_parser('status')
    shot = sub.add_parser('snapshot'); shot.add_argument('label')
    deploy = sub.add_parser('prepare-mission', help='Prepare a lab mission; does not launch or qualify it')
    deploy.add_argument('--difficulty', type=int, default=1)
    deploy.add_argument('--faction', choices=['terminid','automaton','illuminate'], default='terminid')
    deploy.add_argument('--mission-pick', type=int, default=0, help='Index among the currently open missions')
    deploy.add_argument('--planet', type=int, help='Choose a specific campaign planet')
    deploy.add_argument('--region-tag', type=int, help='Filter the board by its native region tag')
    ready = sub.add_parser('ready', help='Press ordinary Ready after selecting a drop point and complete loadout')
    ready.add_argument('--difficulty', type=int, required=True)
    sub.add_parser('leave')
    inputs = sub.add_parser('input')
    inputs.add_argument('--keys', nargs='*', default=[])
    inputs.add_argument('--seconds', type=float, default=.1)
    inputs.add_argument('--mouse', choices=['left', 'right'])
    inputs.add_argument('--dx', type=int, default=0)
    inputs.add_argument('--dy', type=int, default=0)
    inputs.add_argument('--label', default='after-input')
    args = parser.parse_args()
    AREA.mkdir(parents=True, exist_ok=True)
    if args.command == 'start':
        if State(paths().state).load():
            raise RuntimeError('A prior harness session requires recovery')
        stage(args.prepared, args.host_options, args.frv_hover, args.keyboard_mouse, args.vpm_compat,
              tuple(args.exclude_mod), args.chaos_candidate, melee_candidate=args.melee_candidate)
        try:
            manifest = session.start(paths(), preset='private', take_over=False, note=log)
            if args.keyboard_mouse:
                manifest['lab_keyboard_mouse'] = True
                State(paths().state).update(lab_keyboard_mouse=True)
            save(AREA / 'current-run.json', manifest)
            if args.record_intro:
                from concurrent.futures import ThreadPoolExecutor
                from record_game_audio import record
                with ThreadPoolExecutor(max_workers=1) as workers:
                    recording = workers.submit(record, 'untouched-startup', 100)
                    for index in range(20):
                        snapshot(f'intro-{index:02d}')
                        time.sleep(5)
                    recording.result()
            elif args.intro:
                for index in range(10):
                    snapshot(f'intro-{index:02d}')
                    time.sleep(9)
        except BaseException:
            if State(paths().state).load():
                session.stop(paths(), note=log)
            restore()
            raise
    elif args.command == 'stop':
        if State(paths().state).load():
            result = session.stop(paths(), note=log)
            save(AREA / 'last-stop.json', result)
        restore()
    elif args.command == 'ship':
        navigate.to_ship(paths(), active(), note=log)
        snapshot('ship')
    elif args.command == 'status':
        manifest = active()
        print(json.dumps(session.live_reads(manifest['pid'], builds.KNOWN[manifest['facts']['build']]), indent=2))
    elif args.command == 'snapshot':
        snapshot(args.label)
    elif args.command == 'prepare-mission':
        manifest = active()
        _, _, reader, deployer = mission._context(paths(), manifest, log)
        try:
            result = {'selection': deployer.select(args.difficulty, planet=args.planet, faction=args.faction,
                                                   mission_pick=args.mission_pick, region_tag=args.region_tag),
                      'briefing': deployer.brief_and_seat(), 'drop': deployer.drop(), 'launchAccepted': False}
            save(Path(manifest['run']) / 'prepared-mission.json', result)
        finally:
            reader.close()
        snapshot('prepared-mission')
    elif args.command == 'ready':
        manifest = active()
        _, _, reader, deployer = mission._context(paths(), manifest, log)
        result = {'startedUtc': datetime.now(timezone.utc).isoformat(), 'path': 'ordinary-ready', 'qualified': False, 'scope': 'diagnostic-launch'}
        try:
            board, loadout = deployer.probe.board(), deployer.probe.loadout()
            if board.get('sel_difficulty') != args.difficulty or not loadout or loadout.get('phase') != 0:
                raise mission.MissionError('Complete the selected mission briefing and loadout first')
            result['board'] = board
            result['launch'] = deployer.launch(ready=lambda: ordinary_ready(manifest))
            result['control'] = deployer.wait_control()
        except BaseException as error:
            result['error'] = str(error)
            raise
        finally:
            reader.close()
            save(observation_path(Path(manifest['run']), 'ordinary-launch').with_suffix('.json'), result)
        snapshot('mission')
    elif args.command == 'leave':
        mission.leave(paths(), active(), note=log)
    elif args.command == 'input':
        from hd2h.player_input import PlayerInput
        PlayerInput(active()).perform(keys=tuple(args.keys), seconds=args.seconds,
                                      mouse=args.mouse, dx=args.dx, dy=args.dy)
        snapshot(args.label)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
