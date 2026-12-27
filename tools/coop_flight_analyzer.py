#!/usr/bin/env python3
"""Automated co-op flight-recorder & telemetry triage analyzer for Issues #49-#53.

Parses:
  1. `clean-exit` v0.3.9 flight-recorder tags (`trig=...` truncated 64-char D1 tags)
     and full `clean-exit flight_recorder:` log/journal lines (`ph=`, `gt=`, `t=`,
     `g=`, `bc=` 16-slot lock-free ring breadcrumbs).
  2. Local session history / `result.json` records and raw `.log` / `.journal` files
     (with UTF-8 BOM, UTF-16LE/BE, and NUL/control-byte detection).
  3. Cloudflare D1 `/admin/squad` JSON exports (`lobby`, `sessions`, `crashes`,
     `launcher_events`), correlating per-player crash tails and cross-peer
     `match_hash` host-departure cohorts.

Outputs classified co-op failure signatures (`ship_join_package_stall`,
`authority_handoff_race`, `renderer_teardown_wait`, `seat_escrow_leak`,
`bikeshed_pool_exhaustion`, `lobby_host_departure_drop`, etc.) with `[0.0, 1.0]`
confidence scores and verified C11/C++/C#/TS call-site pointers.
"""

from __future__ import annotations

import argparse
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
import json
from pathlib import Path
import re
import sys
from typing import Any, Iterable, Sequence


# ---- Encoding & Control-Byte Safe Game Log / JSON Decoding ------------------

_CONTROL_BYTES_RE = re.compile(r"[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]")


def decode_game_text(raw: bytes | str) -> str:
    """Decode game/mod logs or JSON safely across UTF-8, UTF-16LE/BE, and control bytes."""
    if isinstance(raw, str):
        text = raw.lstrip("\ufeff")
        return _CONTROL_BYTES_RE.sub("", text.replace("\r\n", "\n").replace("\r", "\n"))

    if not raw:
        return ""

    if raw.startswith(b"\xef\xbb\xbf"):
        text = raw[3:].decode("utf-8", errors="replace")
    elif raw.startswith(b"\xff\xfe"):
        text = raw[2:].decode("utf-16-le", errors="replace")
    elif raw.startswith(b"\xfe\xff"):
        text = raw[2:].decode("utf-16-be", errors="replace")
    else:
        sample = raw[: min(len(raw), 512)]
        even_nuls = sum(1 for i in range(0, len(sample), 2) if sample[i] == 0)
        odd_nuls = sum(1 for i in range(1, len(sample), 2) if sample[i] == 0)
        half = max(1, len(sample) // 2)
        if len(sample) >= 4 and odd_nuls / half >= 0.35 and even_nuls / half <= 0.05:
            even_len = len(raw) - (len(raw) % 2)
            text = raw[:even_len].decode("utf-16-le", errors="replace")
        elif len(sample) >= 4 and even_nuls / half >= 0.35 and odd_nuls / half <= 0.05:
            even_len = len(raw) - (len(raw) % 2)
            text = raw[:even_len].decode("utf-16-be", errors="replace")
        else:
            text = raw.decode("utf-8", errors="replace")

    text = text.lstrip("\ufeff").replace("\r\n", "\n").replace("\r", "\n")
    return _CONTROL_BYTES_RE.sub("", text)


def read_game_text_file(path: str | Path) -> str:
    p = Path(path)
    return decode_game_text(p.read_bytes())


def load_json_payload(source: str | Path | bytes) -> Any:
    if isinstance(source, Path):
        text = read_game_text_file(source)
    elif isinstance(source, bytes):
        text = decode_game_text(source)
    else:
        candidate = Path(source)
        if len(source) < 260 and "\n" not in source and not source.lstrip().startswith(("{", "[")):
            if candidate.exists():
                text = read_game_text_file(candidate)
            else:
                text = decode_game_text(source)
        else:
            text = decode_game_text(source)
    return json.loads(text)


# ---- Verified C11 / C++ / C# / TypeScript Call-Site Registry ----------------

@dataclass(frozen=True)
class CallSitePointer:
    mod: str
    file: str
    line: int
    function: str
    binary_rva: str | None
    note: str

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


CALL_SITES: dict[str, CallSitePointer] = {
    "clean_exit_format_summary": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=634,
        function="FormatFlightRecorderSummary",
        binary_rva=None,
        note="Formats <=206-byte lock-free 16-slot ring summary; v2.9.0+ encodes w<hex>,<ST>,<RL>,p<N>,bk<N> inside trig=lobby_drop(...).",
    ),
    "clean_exit_is_quitting": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=829,
        function="IsCleanExitQuitting",
        binary_rva=None,
        note="Pre-v2.9.0 returned TRUE on renderCloseActive != 0; v2.9.0+ checks g_quitting / windowDestroyTick / wmCloseTick only.",
    ),
    "clean_exit_wake_stalled_workers": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=1481,
        function="WakeStalledWorkers",
        binary_rva="helldivers2.exe+0x625F80",
        note="Pre-v2.9.0 blocked non-shutdown wakes on HF_STATE_SHIP; v2.9.0+ enables live worker wakes across HF_STATE_SHIP / PREPARE_MISSION.",
    ),
    "clean_exit_render_wait": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=2853,
        function="RenderWait",
        binary_rva="helldivers2.exe+0xFBE98 / +0xFBF42 / +0x87B06 / +0x88417",
        note="Stingray renderer ticket wait detour; v2.9.0+ tracks g_render_wait_depth separately from g_quitting during live HF_STATE_SHIP RenderFlush.",
    ),
    "clean_exit_wake_render_workers": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=2926,
        function="WakeRenderWorkers",
        binary_rva="helldivers2.exe+0x10BB9A / +0x1060D0",
        note="Generation-tagged 4-wake budget across RenderPoll (+0x10BB9A) and WindowPump (+0x1060D0).",
    ),
    "clean_exit_bikeshed_create": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=3058,
        function="Detour_Bikeshed_CreateTasks",
        binary_rva="helldivers2.exe+0x623E50",
        note="8,192-slot exhaustion backpressure + safe channel {10,0,1,2} drain (1500ms live budget vs 250ms committed-quit budget).",
    ),
    "clean_exit_tm_create": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=3211,
        function="Detour_TaskManager_CreateTasks",
        binary_rva="helldivers2.exe+0x626020 (bypasses +0x626296)",
        note="Pre-fills BIKESHED_INVALID_TASK_ID and passes queue_group=0,priority=0 to skip unguarded +0x626296 loop.",
    ),
    "clean_exit_tm_is_complete": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=3422,
        function="Detour_TaskManager_IsTaskComplete",
        binary_rva="helldivers2.exe+0x626860",
        note="Main-thread wait poll hook nudging WakeStalledWorkers when worker threads stall on task completion barriers.",
    ),
    "clean_exit_stall_sampler": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=3820,
        function="SampleMainThreadStall",
        binary_rva=None,
        note="3000ms non-destructive main-thread RIP/stack sampler active across live ship/mission stalls while not committed-quitting.",
    ),
    "clean_exit_poll_coop": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=4135,
        function="PollFlightCoopAndWorldState",
        binary_rva=None,
        note="Tracks RL/HS/PR/WL/LB/SY/DR transitions via hf->read safe probes and strict 1-tick HS(R>N>R) cookie migration window.",
    ),
    "clean_exit_watchdog": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=4504,
        function="Watchdog",
        binary_rva=None,
        note="Monitors committed_quit (20s), wm_close (20s), window_destroyed (12s), and 3s main-thread stalls.",
    ),
    "clean_exit_fault_veh": CallSitePointer(
        mod="clean-exit",
        file="forge-mods/clean-exit/src/clean_exit.c",
        line=4646,
        function="Fault",
        binary_rva="helldivers2.exe+0x626296",
        note="Vectored exception handler recording lock-free trig=fault(...) and guarding teardown-only +0x626296 AV.",
    ),
    "chaos_record_owned_pkg": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=518,
        function="ChaosRecordOwnedPkg",
        binary_rva=None,
        note="Refuses new package claims while g_ship_release_retries && g_chaos_owned_pkg_count remain non-zero.",
    ),
    "chaos_apply_shared_state": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=1839,
        function="ApplySharedState",
        binary_rva=None,
        note="Adopts host_peer/epoch via ChaosAirNoticeAdoptHostEpoch; v2.9.0+ forces immediate status heartbeat after upstream host change.",
    ),
    "chaos_adopt_host_epoch": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/air_notifications.h",
        line=185,
        function="ChaosAirNoticeAdoptHostEpoch",
        binary_rva=None,
        note="Validates LocalUser.host_peer match before adopting new host epoch on joiners.",
    ),
    "chaos_release_owned_pkgs": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=2104,
        function="ReleaseChaosOwnedPackages",
        binary_rva="game.dll+0x12FE4E0",
        note="Releases up to CHAOS_RELEASE_SLICE (4) refcounted packages/tick during post-migration ship load.",
    ),
    "chaos_preload_foreign_paced": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=2174,
        function="PreloadForeignFactionPackagesPaced",
        binary_rva="game.dll+0x12FE350",
        note="Streams foreign faction packages at 4 pkgs/s in PREPARE_MISSION and 12 pkgs/s in MISSION.",
    ),
    "chaos_service_drop_zones": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=4794,
        function="ServiceChaosDropZones",
        binary_rva=None,
        note="Reconciles active drop-zone seat reservations and pre-touchdown carrier shoot-downs.",
    ),
    "chaos_d12_slot_sync": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=6890,
        function="ChaosEnsureD12SlotAndItemEx",
        binary_rva=None,
        note="Acquires g_d12_sync_lock and syncs registered-items.json on HF_STATE_SHIP.",
    ),
    "chaos_load_entities_detour": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=7616,
        function="ChaosLoadEntitiesDetour",
        binary_rva=None,
        note="LoadEntities hook acquiring g_d12_sync_lock with force_reg_read=1 during entity streaming.",
    ),
    "chaos_handle_host_migration": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=11691,
        function="HandleHostMigration",
        binary_rva=None,
        note="Increments g_mission_epoch and fences owned_alias escrow on 0->1 / 1->0 host-role transitions (paired with HandleJoinerUpstreamHostChanged in v2.9.0+).",
    ),
    "chaos_preload_client_aux": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=12417,
        function="PreloadClientAuxBundles",
        binary_rva="game.dll+0x12FE350",
        note="Warms Eagle, Gunship, and AT-TE bundles on joiners.",
    ),
    "chaos_update_role_check": CallSitePointer(
        mod="chaos-invasions",
        file="forge-mods/chaos-invasions/src/chaos_invasions.c",
        line=12730,
        function="ChaosUpdate",
        binary_rva=None,
        note="Pre-v2.9.0 collapsed role to binary Host(); v2.9.0+ reconciles JOINER(Host A)->JOINER(Host B) upstream host handoff and HOST->SOLO peer departure.",
    ),
    "seaf_worker_heap_scan": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/heavy_seaf_presence.cpp",
        line=1006,
        function="Worker",
        binary_rva=None,
        note="Pre-v2.9.0 scanned heap during HF_STATE_SHIP; v2.9.0+ pauses VirtualQuery/ReadProcessMemory scans outside HF_STATE_MISSION.",
    ),
    "seaf_reconcile_inflight": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/heavy_seaf_presence.cpp",
        line=1752,
        function="HeavyReconcileInflightSeaf",
        binary_rva=None,
        note="Reconciles inflight SEAF seat reservations against living entity counts and shuttle completion.",
    ),
    "seaf_dispatch_calls": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/seaf_squads/seaf_squads.cpp",
        line=154,
        function="DispatchCalls",
        binary_rva="game.dll+0x3326D10",
        note="Calls population() in active mission dispatch and tracks post-spawn shuttle failures via record_unverified_shuttle() for 25s reclamation.",
    ),
    "seaf_ship_asset_tick": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/seaf_squads/seaf_squads.cpp",
        line=189,
        function="Tick",
        binary_rva=None,
        note="Pre-v2.9.0 streamed squad packages on joiner ships and called population() on HF_STATE_SHIP; v2.9.0+ skips joiner ship warmup and probes native_patrol_row() only.",
    ),
    "seaf_deliver_shuttle": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/seaf_squads/delivery.h",
        line=80,
        function="deliver",
        binary_rva="game.dll+0xFD9710",
        note="Spawns SEAF shuttle via RequestEntitySpawn (0xFD9710); v2.9.0+ tracks spawned entity ID for rollback on post-spawn validation failure.",
    ),
    "seaf_uncatalogued_pkg_pin": CallSitePointer(
        mod="heavy-seaf-presence",
        file="forge-mods/heavy-seaf-presence/src/seaf_squads/assets.h",
        line=73,
        function="load_squad_package",
        binary_rva="game.dll+0x12FE350",
        note="Requests custom squad packages into held_packages; v2.9.0+ releases held refcounts via release_held_squad_packages() on mission exit.",
    ),
    "launcher_sanitize_flight_tag": CallSitePointer(
        mod="Clonedivers",
        file="Clonedivers/SquadReportClient.cs",
        line=282,
        function="SanitizeFlightRecorderTag",
        binary_rva=None,
        note="Clips flight_recorder line at first whitespace (`^trig=[A-Za-z0-9_+.,:=()-]{1,64}$`), stripping ph=/g=/bc= from /session.",
    ),
    "telemetry_admin_squad": CallSitePointer(
        mod="telemetry",
        file="telemetry/src/index.ts",
        line=280,
        function="fetch (/admin/squad)",
        binary_rva=None,
        note="Returns latest session per player (RN=1), recent_abnormal_sessions (v2.9.0+), pacing_cohorts, and 25 crashes.",
    ),
}


# ---- Flight Recorder Grammar Tables & Dataclasses ---------------------------

STATE_NAMES: dict[str, str] = {
    "N": "NONE",
    "SP": "SPLASH",
    "TL": "TITLE",
    "SH": "SHIP",
    "MN": "MISSION",
    "PS": "PREPARE_SHIP",
    "PM": "PREPARE_MISSION",
    "U": "UNKNOWN",
}

ROLE_NAMES: dict[str, str] = {
    "S": "SOLO",
    "H": "HOST",
    "J": "JOINER",
    "U": "UNKNOWN",
}

HOST_KIND_NAMES: dict[str, str] = {
    "N": "NONE",
    "S": "SELF",
    "R": "REMOTE",
    "M": "MIGRATED",
    "U": "UNKNOWN",
}

GUARD_LOAD_BITS: tuple[tuple[int, str], ...] = (
    (0x01, "bikeshed"),
    (0x02, "bink"),
    (0x04, "scenegraph"),
    (0x08, "render_bridge"),
    (0x10, "pose_output"),
    (0x20, "cloth_pool"),
)

DROP_REASON_BITS: tuple[tuple[int, str], ...] = (
    (0x01, "role_joiner_lost"),
    (0x02, "peers_collapsed"),
    (0x04, "remote_host_migrated"),
    (0x08, "remote_host_lost"),
)

QUIT_KIND_NAMES: dict[int, str] = {
    1: "lua_application_quit",
    2: "wm_close_requested",
    3: "wm_close_disarmed",
    4: "window_destroyed",
    6: "slow_quit_3000ms",
    9: "nonzero_quit_passthrough",
}

TEARDOWN_KIND_NAMES: dict[int, str] = {
    1: "committed_quit_timeout_20s",
    2: "wm_close_timeout_20s",
    3: "window_destroyed_timeout_12s",
}

RENDER_RETURN_SITES: dict[int, str] = {
    0x87B06: "RENDER_APP_BEGIN_RETURN",
    0x88417: "RENDER_APP_END_RETURN",
    0xFBE98: "RENDER_FLUSH_RETURN",
    0xFBF42: "RENDER_CLOSE_RETURN",
    0x106030: "RenderDevice_WaitLoop_Entry",
    0x1060D0: "RENDER_PUMP_RETURN",
    0x1060D6: "RenderDevice_WindowPump_AfterCall",
    0x10BB9A: "RENDER_POLL_RETURN",
    0x528210: "RenderResource_FlushPoll",
}

BIKESHED_RVAS: dict[int, str] = {
    0x623E50: "Bikeshed_CreateTasks",
    0x624650: "Bikeshed_AddDependencies",
    0x6249D0: "Bikeshed_ReadyTasks",
    0x624D00: "Bikeshed_ExecuteOne",
    0x625F80: "TaskManager::wake_all_workers",
    0x626020: "TaskManager::create_tasks",
    0x626296: "TaskManager::create_tasks_unguarded_channel_loop",
    0x626860: "TaskManager::is_task_complete",
}

GUARD_FAULT_RVAS: dict[tuple[str, int], str] = {
    ("helldivers2.exe", 0x5B3170): "SceneGraph::transform_node",
    ("helldivers2.exe", 0x596F80): "SceneGraph::transform_batch",
    ("helldivers2.exe", 0x58E9E0): "PoseOutput::sync_linked_objects",
    ("helldivers2.exe", 0x801B03): "ClothPool::lookup_or_step",
    ("game.dll", 0x684A70): "game_combat_or_pose_consumer",
    ("game.dll", 0x34C360): "game_entity_component_tick",
    ("game.dll", 0xFD9710): "RequestEntitySpawn",
    ("game.dll", 0xFDC310): "RemoveEntity",
    ("game.dll", 0xFDC820): "DestroyEntity",
    ("game.dll", 0x12FE350): "RefcountedPackageRequest",
    ("game.dll", 0x12FE4E0): "RefcountedPackageRelease",
}


@dataclass
class FlightPhase:
    state_code: str
    state_name: str
    world_mask: int
    level_loaded: bool
    mission_active: bool
    role_code: str
    role_name: str
    peers: int

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


@dataclass
class FlightBreadcrumb:
    code: str
    arg: str | None
    delta_ms: int
    tid: int | None
    decoded: dict[str, Any] = field(default_factory=dict)

    def to_dict(self) -> dict[str, Any]:
        return asdict(self)


@dataclass
class FlightRecorderEvent:
    raw_line: str
    raw_tag: str
    is_truncated_tag: bool
    timestamp_utc: str | None
    pid: int | None
    trigger: str
    detail: str | None
    duration_ms: int | None
    code_rva: str | None
    code_module: str | None
    rva_int: int | None
    rva_symbol: str | None
    enriched_tag_meta: dict[str, Any] = field(default_factory=dict)
    phase: FlightPhase | None = None
    game_tid: int | None = None
    event_tid: int | None = None
    off_game_thread: bool = False
    guards: dict[str, int] = field(default_factory=lambda: {"sg": 0, "po": 0, "cl": 0, "bk": 0, "td": 0})
    breadcrumbs: list[FlightBreadcrumb] = field(default_factory=list)

    def to_dict(self) -> dict[str, Any]:
        d = asdict(self)
        return d


# ---- Flight Recorder Line & Tag Parser --------------------------------------

_JOURNAL_PREFIX_RE = re.compile(
    r"^(?:(?P<ts>20\d\d-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d+)?Z)\s+)?(?:pid=(?P<pid>\d+)\s+)?"
)
_TRIG_TOKEN_RE = re.compile(
    r"trig=(?P<trig>[A-Za-z0-9_]+)(?:\((?P<args>[^)]*)\))?"
)
_PHASE_RE = re.compile(
    r"^ph=(?P<st>[A-Z]+)(?:w(?P<world>\d+))?,(?P<role>[A-Z]+),p(?P<peers>\d+)$"
)
_BREADCRUMB_RE = re.compile(
    r"^(?P<code>[A-Z]{2})(?:\((?P<arg>[^)]*)\))?-(?P<delta>\d+)ms(?:@t(?P<tid>\d+))?$"
)


def _decode_rva_token(tok: str) -> tuple[str, str, int | None, str | None]:
    if tok == "ext":
        return ("ext", "external", None, None)
    if tok.startswith("g+0x") or tok.startswith("g+0X"):
        val = int(tok[4:], 16)
        sym = GUARD_FAULT_RVAS.get(("game.dll", val))
        return (f"g+0x{val:X}", "game.dll", val, sym)
    if tok.startswith("+0x") or tok.startswith("+0X"):
        val = int(tok[3:], 16)
        sym = (
            RENDER_RETURN_SITES.get(val)
            or BIKESHED_RVAS.get(val)
            or GUARD_FAULT_RVAS.get(("helldivers2.exe", val))
        )
        return (f"+0x{val:X}", "helldivers2.exe", val, sym)
    return (tok, "unknown", None, None)


def _decode_breadcrumb(code: str, arg: str | None) -> dict[str, Any]:
    info: dict[str, Any] = {}
    if code == "BT":
        info["event"] = "boot"
    elif code == "LD" and arg is not None:
        mask = int(arg, 16)
        info["guard_mask"] = mask
        info["guards_installed"] = [name for bit, name in GUARD_LOAD_BITS if mask & bit]
    elif code == "ST" and arg is not None:
        if ">" in arg:
            src, dst = arg.split(">", 1)
            info["from_state"] = STATE_NAMES.get(src, src)
            info["to_state"] = STATE_NAMES.get(dst, dst)
            info["from_code"] = src
            info["to_code"] = dst
        else:
            info["from_state"] = None
            info["to_state"] = STATE_NAMES.get(arg, arg)
            info["to_code"] = arg
    elif code == "RL" and arg is not None and ">" in arg:
        src, dst = arg.split(">", 1)
        info["from_role"] = ROLE_NAMES.get(src, src)
        info["to_role"] = ROLE_NAMES.get(dst, dst)
        info["from_code"] = src
        info["to_code"] = dst
    elif code == "HS" and arg is not None and ">" in arg:
        src, dst = arg.split(">", 1)
        info["from_host"] = HOST_KIND_NAMES.get(src, src)
        info["to_host"] = HOST_KIND_NAMES.get(dst, dst)
        info["from_code"] = src
        info["to_code"] = dst
    elif code == "PR" and arg is not None and ">" in arg:
        src, dst = arg.split(">", 1)
        info["from_peers"] = int(src)
        info["to_peers"] = int(dst)
    elif code == "WL" and arg is not None and ">" in arg:
        src, dst = arg.split(">", 1)
        info["from_world"] = int(src)
        info["to_world"] = int(dst)
    elif code in ("LB", "SY") and arg is not None:
        info["source"] = "sync_state" if code == "SY" else "browse_state"
        info["state"] = int(arg)
    elif code == "DR" and arg is not None:
        mask = int(arg, 16)
        info["why_mask"] = mask
        info["reasons"] = [name for bit, name in DROP_REASON_BITS if mask & bit]
    elif code in ("SG", "PO", "CL") and arg is not None:
        info["action"] = int(arg)
    elif code == "BK" and arg is not None and len(arg) >= 2:
        kind_ch = arg[0]
        cnt = int(arg[1:])
        info["action"] = (
            "timeout_fail_closed"
            if kind_ch == "T"
            else ("other" if kind_ch == "X" else "rescued")
        )
        info["count"] = cnt
    elif code == "RW" and arg is not None:
        info["elapsed_ms"] = int(arg)
    elif code == "QT" and arg is not None:
        qkind = int(arg)
        info["quit_kind_id"] = qkind
        info["quit_kind"] = QUIT_KIND_NAMES.get(qkind, f"quit_{qkind}")
    elif code == "FZ" and arg is not None:
        info["state_code"] = arg
        info["state_name"] = STATE_NAMES.get(arg, arg)
    elif code == "TD" and arg is not None:
        tkind = int(arg)
        info["teardown_kind_id"] = tkind
        info["teardown_kind"] = TEARDOWN_KIND_NAMES.get(tkind, f"teardown_{tkind}")
    elif code == "FL" and arg is not None:
        info["exception"] = arg
    return info


def parse_flight_recorder(raw: str) -> FlightRecorderEvent | None:
    """Parse either a bare D1 `trig=...` tag or a full `clean-exit flight_recorder:` line."""
    if not raw:
        return None
    cleaned = decode_game_text(raw).strip()
    if not cleaned:
        return None

    ts_utc: str | None = None
    pid: int | None = None
    m_pre = _JOURNAL_PREFIX_RE.match(cleaned)
    rest = cleaned
    if m_pre:
        ts_utc = m_pre.group("ts")
        if m_pre.group("pid"):
            pid = int(m_pre.group("pid"))
        rest = cleaned[m_pre.end() :].strip()

    marker = "flight_recorder:"
    idx = rest.lower().find(marker)
    if idx >= 0:
        body = rest[idx + len(marker) :].strip()
    elif rest.startswith("trig="):
        body = rest
    else:
        m_any = re.search(r"\btrig=[A-Za-z0-9_+.,:=()-]+", rest)
        if not m_any:
            return None
        body = rest[m_any.start() :].strip()

    parts = body.split()
    if not parts:
        return None

    tag_token = parts[0]
    m_trig = _TRIG_TOKEN_RE.fullmatch(tag_token)
    if not m_trig:
        return None

    trigger = m_trig.group("trig")
    args_raw = m_trig.group("args")
    detail: str | None = None
    duration_ms: int | None = None
    code_rva: str | None = None
    code_module: str | None = None
    rva_int: int | None = None
    rva_symbol: str | None = None
    enriched_meta: dict[str, Any] = {}

    if args_raw:
        arg_tokens = [t.strip() for t in args_raw.split(",") if t.strip()]
        for tok in arg_tokens:
            if tok.endswith("ms") and tok[:-2].isdigit():
                duration_ms = int(tok[:-2])
            elif tok == "ext" or tok.startswith(("+0x", "+0X", "g+0x", "g+0X")):
                code_rva, code_module, rva_int, rva_symbol = _decode_rva_token(tok)
            elif trigger == "lobby_drop" and (
                re.fullmatch(r"w[0-9A-Fa-f]+", tok)
                or tok in STATE_NAMES
                or tok in ROLE_NAMES
                or re.fullmatch(r"p\d+", tok)
                or re.fullmatch(r"(?:sg|po|cl|bk|td)\d+", tok)
            ):
                # Forward-compatible parser for v2.8.1 enriched trig=lobby_drop(w8,MN,J,p1,bk2) tags
                if tok.startswith("w") and len(tok) > 1 and all(c in "0123456789abcdefABCDEF" for c in tok[1:]):
                    mask = int(tok[1:], 16)
                    enriched_meta["why_mask"] = mask
                    enriched_meta["reasons"] = [name for bit, name in DROP_REASON_BITS if mask & bit]
                elif tok in STATE_NAMES:
                    enriched_meta["state_code"] = tok
                    enriched_meta["state_name"] = STATE_NAMES[tok]
                elif tok in ROLE_NAMES:
                    enriched_meta["role_code"] = tok
                    enriched_meta["role_name"] = ROLE_NAMES[tok]
                elif tok.startswith("p") and tok[1:].isdigit():
                    enriched_meta["peers"] = int(tok[1:])
                else:
                    enriched_meta[tok[:2]] = int(tok[2:])
            elif detail is None:
                detail = tok
            else:
                detail = f"{detail},{tok}"

    is_truncated = len(parts) == 1
    phase: FlightPhase | None = None
    game_tid: int | None = None
    event_tid: int | None = None
    guards = {"sg": 0, "po": 0, "cl": 0, "bk": 0, "td": 0}
    breadcrumbs: list[FlightBreadcrumb] = []

    for tok in parts[1:]:
        if tok.startswith("ph="):
            mp = _PHASE_RE.match(tok)
            if mp:
                st_code = mp.group("st")
                w_mask = int(mp.group("world")) if mp.group("world") else 0
                rl_code = mp.group("role")
                peers = int(mp.group("peers"))
                phase = FlightPhase(
                    state_code=st_code,
                    state_name=STATE_NAMES.get(st_code, "UNKNOWN"),
                    world_mask=w_mask,
                    level_loaded=bool(w_mask & 1),
                    mission_active=bool(w_mask & 2),
                    role_code=rl_code,
                    role_name=ROLE_NAMES.get(rl_code, "UNKNOWN"),
                    peers=peers,
                )
        elif tok.startswith("gt=") and tok[3:].isdigit():
            game_tid = int(tok[3:])
        elif tok.startswith("t=") and tok[2:].isdigit():
            event_tid = int(tok[2:])
        elif tok.startswith("g="):
            g_body = tok[2:]
            if g_body != "0":
                for item in g_body.split(","):
                    if len(item) >= 3 and item[:2] in guards and item[2:].isdigit():
                        guards[item[:2]] = int(item[2:])
        elif tok.startswith("bc="):
            bc_body = tok[3:]
            if bc_body and bc_body != "none":
                for slot_tok in bc_body.split("|"):
                    mb = _BREADCRUMB_RE.match(slot_tok)
                    if mb:
                        b_code = mb.group("code")
                        b_arg = mb.group("arg")
                        b_delta = int(mb.group("delta"))
                        b_tid = int(mb.group("tid")) if mb.group("tid") else None
                        breadcrumbs.append(
                            FlightBreadcrumb(
                                code=b_code,
                                arg=b_arg,
                                delta_ms=b_delta,
                                tid=b_tid,
                                decoded=_decode_breadcrumb(b_code, b_arg),
                            )
                        )

    off_game = bool(game_tid and event_tid and game_tid != event_tid)
    return FlightRecorderEvent(
        raw_line=cleaned,
        raw_tag=tag_token,
        is_truncated_tag=is_truncated,
        timestamp_utc=ts_utc,
        pid=pid,
        trigger=trigger,
        detail=detail,
        duration_ms=duration_ms,
        code_rva=code_rva,
        code_module=code_module,
        rva_int=rva_int,
        rva_symbol=rva_symbol,
        enriched_tag_meta=enriched_meta,
        phase=phase,
        game_tid=game_tid,
        event_tid=event_tid,
        off_game_thread=off_game,
        guards=guards,
        breadcrumbs=breadcrumbs,
    )


def extract_flight_recorder_events(text: str) -> list[FlightRecorderEvent]:
    events: list[FlightRecorderEvent] = []
    for line in decode_game_text(text).splitlines():
        if "flight_recorder:" in line.lower() or line.strip().startswith("trig="):
            ev = parse_flight_recorder(line)
            if ev is not None:
                events.append(ev)
    return events


# ---- Companion Diagnostic Log Extraction ------------------------------------

@dataclass
class CompanionSignals:
    flight_events: list[FlightRecorderEvent] = field(default_factory=list)
    stall_samples: list[dict[str, Any]] = field(default_factory=list)
    bikeshed_stalls: list[dict[str, Any]] = field(default_factory=list)
    bikeshed_rescues: int = 0
    bikeshed_timeouts: int = 0
    bikeshed_tm_rejected: int = 0
    render_close_waits: list[dict[str, Any]] = field(default_factory=list)
    chaos_host_migrations: list[dict[str, Any]] = field(default_factory=list)
    chaos_pkg_releases: list[dict[str, Any]] = field(default_factory=list)
    chaos_preload_evictions: int = 0
    seaf_call_refusals: list[str] = field(default_factory=list)
    seaf_assets_refusals: list[str] = field(default_factory=list)
    seaf_custom_limit_hits: int = 0
    seaf_post_spawn_throws: int = 0
    seaf_ship_director_null_hits: int = 0
    scenegraph_repairs: int = 0
    pose_repairs: int = 0
    cloth_repairs: int = 0
    alamo041_mismatch: bool = False
    d3d12_device_hung: bool = False


_STALL_SAMPLE_RE = re.compile(
    r"MAIN_THREAD_STALL_SAMPLE:\s*gap_ms=(?P<gap>\d+)\s+state=(?P<state>-?\d+)\s+tid=(?P<tid>\d+)\s+rip=(?P<rip>\S+)\s+stack=(?P<stack>.*)$"
)
_RENDER_WAIT_RE = re.compile(
    r"RENDER_CLOSE_WAIT:\s*ticket=(?P<ticket>\d+)\s+elapsed_ms=(?P<elapsed>\d+)\s+idle_poll=(?P<idle>\d+)\s+shared_wakes=(?P<wakes>\d+)\s+native_result=(?P<res>\d+)\s+caller=(?P<caller>\S+)"
)
_BIKESHED_STALL_RE = re.compile(
    r"BIKESHED_STALL:\s*max_tasks=(?P<max>\d+)\s+free_head=(?P<free>\d+)\s+active_workers=(?P<workers>-?\d+)"
)
_CHAOS_MIGRATION_RE = re.compile(
    r"CHAOS_HOST_MIGRATION:\s*old_host=(?P<old>\d+)\s+new_host=(?P<new>\d+)\s+landed=(?P<landed>\d+)\s+live=(?P<live>-?\d+)\s+mission_spawned=(?P<spawned>-?\d+)\s+released=(?P<rel>-?\d+)\s+cooldown_rem=(?P<cd>[0-9.]+)s\s+epoch=(?P<epoch>\d+)(?:.*alias_outstanding=(?P<alias>\d+))?"
)
_CHAOS_PKG_RELEASE_RE = re.compile(
    r"CHAOS_PKG_RELEASE:\s*owned=(?P<owned>\d+)\s+released=(?P<rel>\d+)\s+skipped=(?P<skip>\d+)\s+retained=(?P<ret>\d+)"
)


def extract_companion_signals(lines_or_text: str | Iterable[str]) -> CompanionSignals:
    if isinstance(lines_or_text, str):
        lines = decode_game_text(lines_or_text).splitlines()
    else:
        lines = []
        for item in lines_or_text:
            if item:
                lines.extend(decode_game_text(str(item)).splitlines())

    sig = CompanionSignals()
    for line in lines:
        s = line.strip()
        if not s:
            continue
        low = s.lower()
        if "flight_recorder:" in low or s.startswith("trig="):
            ev = parse_flight_recorder(s)
            if ev is not None:
                sig.flight_events.append(ev)

        m_stall = _STALL_SAMPLE_RE.search(s)
        if m_stall:
            sig.stall_samples.append(
                {
                    "gap_ms": int(m_stall.group("gap")),
                    "state": int(m_stall.group("state")),
                    "tid": int(m_stall.group("tid")),
                    "rip": m_stall.group("rip"),
                    "stack": m_stall.group("stack").strip(),
                }
            )

        m_rw = _RENDER_WAIT_RE.search(s)
        if m_rw:
            sig.render_close_waits.append(
                {
                    "ticket": int(m_rw.group("ticket")),
                    "elapsed_ms": int(m_rw.group("elapsed")),
                    "idle_poll": int(m_rw.group("idle")),
                    "shared_wakes": int(m_rw.group("wakes")),
                    "native_result": int(m_rw.group("res")),
                    "caller": m_rw.group("caller"),
                }
            )

        m_bs = _BIKESHED_STALL_RE.search(s)
        if m_bs:
            sig.bikeshed_stalls.append(
                {
                    "max_tasks": int(m_bs.group("max")),
                    "free_head": int(m_bs.group("free")),
                    "active_workers": int(m_bs.group("workers")),
                }
            )

        if "BIKESHED_POOL_GUARD:" in s:
            if "action=rescued" in s:
                m_cnt = re.search(r"rescues=(\d+)", s)
                sig.bikeshed_rescues = max(sig.bikeshed_rescues, int(m_cnt.group(1)) if m_cnt else 1)
            elif "action=timeout_fail_closed" in s:
                m_cnt = re.search(r"timeouts=(\d+)", s)
                sig.bikeshed_timeouts = max(sig.bikeshed_timeouts, int(m_cnt.group(1)) if m_cnt else 1)
            elif "action=tm_create_rejected" in s:
                sig.bikeshed_tm_rejected += 1

        m_cm = _CHAOS_MIGRATION_RE.search(s)
        if m_cm:
            sig.chaos_host_migrations.append(
                {
                    "old_host": int(m_cm.group("old")),
                    "new_host": int(m_cm.group("new")),
                    "landed": int(m_cm.group("landed")),
                    "live": int(m_cm.group("live")),
                    "mission_spawned": int(m_cm.group("spawned")),
                    "released": int(m_cm.group("rel")),
                    "epoch": int(m_cm.group("epoch")),
                    "alias_outstanding": int(m_cm.group("alias") or 0),
                }
            )

        m_pr = _CHAOS_PKG_RELEASE_RE.search(s)
        if m_pr:
            sig.chaos_pkg_releases.append(
                {
                    "owned": int(m_pr.group("owned")),
                    "released": int(m_pr.group("rel")),
                    "skipped": int(m_pr.group("skip")),
                    "retained": int(m_pr.group("ret")),
                }
            )

        if "CHAOS_PRELOAD_WATCHDOG:" in s and "package_evicted=1" in s:
            sig.chaos_preload_evictions += 1

        if "SQUAD_CALL_REFUSED:" in s or "SUPPORT_SQUAD_REFUSED:" in s:
            sig.seaf_call_refusals.append(s)
            if "custom squad limit reached (18 troops)" in low:
                sig.seaf_custom_limit_hits += 1
            if any(
                phrase in low
                for phrase in (
                    "entity has no network identity",
                    "network identity no longer resolves",
                    "shuttle ownership or identity not verified",
                    "dropship destination missing",
                    "dropship destination differs",
                    "explicit roster not accepted",
                    "passenger role differs",
                )
            ):
                sig.seaf_post_spawn_throws += 1

        if "SQUAD_ASSETS_REFUSED:" in s or "SQUADS_REFUSED:" in s:
            sig.seaf_assets_refusals.append(s)
            if "invalid game pointer" in low or "unreadable game data" in low:
                sig.seaf_ship_director_null_hits += 1

        if "SCENEGRAPH_BOUNDS_GUARD:" in s:
            sig.scenegraph_repairs += 1
        if "POSE_BOUNDS_GUARD:" in s:
            sig.pose_repairs += 1
        if "CLOTH_POOL_GUARD:" in s:
            sig.cloth_repairs += 1

        if "alamo 041" in low or "alamo041" in low or "alamo_041" in low:
            sig.alamo041_mismatch = True
        if any(
            tok in low
            for tok in (
                "dxgi_error_device_hung",
                "dxgi_error_device_removed",
                "dxgi_error_device_reset",
                "0x887a0006",
                "0x887a0005",
                "0x887a0007",
                "out of video memory",
            )
        ):
            sig.d3d12_device_hung = True

    return sig


# ---- Incident Normalization & Signature Classifier --------------------------

@dataclass
class NormalizedIncidentInput:
    source_kind: str
    incident_id: str
    player: str | None = None
    host_label: str | None = None
    launcher_version: str | None = None
    match_hash: str | None = None
    mode: str | None = None
    director_mode: str | None = None
    exit_code: int = 0
    duration_sec: float | None = None
    missions_started: int | None = None
    missions_completed: int | None = None
    squad_size: int | None = None
    crash_class: str | None = None
    status_summary: str | None = None
    received_utc: str | None = None
    flight_tag: str | None = None
    log_text: str = ""
    peer_cohort_notes: list[str] = field(default_factory=list)
    peer_host_departed: bool = False


@dataclass
class SignatureMatch:
    signature: str
    issue_refs: list[str]
    confidence: float
    severity: str
    summary: str
    evidence: list[str]
    call_sites: list[CallSitePointer]

    def to_dict(self) -> dict[str, Any]:
        return {
            "signature": self.signature,
            "issue_refs": list(self.issue_refs),
            "confidence": round(self.confidence, 3),
            "severity": self.severity,
            "summary": self.summary,
            "evidence": list(self.evidence),
            "call_sites": [cs.to_dict() for cs in self.call_sites],
        }


@dataclass
class IncidentReport:
    incident_id: str
    source_kind: str
    player: str | None
    match_hash: str | None
    exit_code: int
    primary_signature: str
    primary_confidence: float
    issue_refs: list[str]
    flight_events: list[FlightRecorderEvent]
    matches: list[SignatureMatch]
    telemetry_blind_spots: list[str]

    def to_dict(self) -> dict[str, Any]:
        return {
            "incident_id": self.incident_id,
            "source_kind": self.source_kind,
            "player": self.player,
            "match_hash": self.match_hash,
            "exit_code": self.exit_code,
            "primary_signature": self.primary_signature,
            "primary_confidence": round(self.primary_confidence, 3),
            "issue_refs": list(self.issue_refs),
            "flight_events": [ev.to_dict() for ev in self.flight_events],
            "matches": [m.to_dict() for m in self.matches],
            "telemetry_blind_spots": list(self.telemetry_blind_spots),
        }


def _pick(d: dict[str, Any], *keys: str) -> Any:
    for k in keys:
        if k in d and d[k] is not None:
            return d[k]
    return None


def _pick_str(d: dict[str, Any], *keys: str) -> str | None:
    for k in keys:
        val = d.get(k)
        if isinstance(val, str):
            stripped = val.strip()
            if stripped:
                return stripped
    return None


def _pick_int(d: dict[str, Any], *keys: str) -> int | None:
    for k in keys:
        val = d.get(k)
        if isinstance(val, int) and not isinstance(val, bool):
            return int(val)
    return None


def _count_backend_missions(record: dict[str, Any]) -> tuple[int | None, int | None]:
    reqs = _pick(record, "backendRequests", "backend_requests")
    if not isinstance(reqs, list):
        return (None, None)
    started = 0
    completed = 0
    for entry in reqs:
        url = ""
        if isinstance(entry, str):
            url = entry
        elif isinstance(entry, dict):
            url = str(_pick(entry, "path", "url", "endpoint", "uri") or "")
        low = url.lower()
        if "/operation/mission/start" in low:
            started += 1
        elif "/operation/mission/end" in low:
            completed += 1
    return (started, completed)


def normalize_session_record(record: dict[str, Any], default_id: str = "session-0") -> NormalizedIncidentInput:
    """Normalize local `result.json`, `SquadSessionReport`, or `SquadCrashReport` dicts."""
    inc_id = str(
        _pick(record, "runId", "run_id", "sessionId", "session_id", "id") or default_id
    )
    exit_raw = _pick(record, "exit_code", "exitCode", "gameExitCode", "sandboxExit")
    if isinstance(exit_raw, bool):
        exit_code = 0
    else:
        try:
            exit_code = int(exit_raw) if exit_raw is not None else 0
        except (TypeError, ValueError):
            exit_code = 0

    dur_raw = _pick(record, "duration_sec", "durationSec", "observedSeconds", "durationSeconds")
    duration_sec = (
        float(dur_raw)
        if isinstance(dur_raw, (int, float)) and not isinstance(dur_raw, bool)
        else None
    )

    m_start = _pick_int(record, "missions_started", "missionsStarted")
    m_done = _pick_int(record, "missions_completed", "missionsCompleted")
    if m_start is None and m_done is None:
        b_start, b_done = _count_backend_missions(record)
        m_start, m_done = b_start, b_done

    squad_size = _pick_int(record, "squad_size", "squadSize", "maxPlayers", "playerCount")
    flight_tag = _pick_str(record, "flight_recorder_tag", "flightRecorderTag")

    log_chunks: list[str] = []
    for key in ("log_tail", "logTail", "log", "stdout", "stderr", "error", "failure", "cleanupError"):
        val = record.get(key)
        if isinstance(val, str) and val.strip():
            log_chunks.append(val)
    for list_key in ("relevantLogLines", "RelevantLogLines", "logLines", "lines"):
        arr = record.get(list_key)
        if isinstance(arr, list):
            log_chunks.extend(str(x) for x in arr if x is not None and str(x).strip())

    status_summary = _pick_str(record, "status_summary", "statusSummary", "summary", "status")
    crash_class = _pick_str(record, "crash_class", "crashClass", "kind", "error_class")

    raw_launcher_ver = _pick(record, "launcher_version", "launcherVersion")
    launcher_version: str | None = None
    if isinstance(raw_launcher_ver, str) and raw_launcher_ver.strip():
        launcher_version = raw_launcher_ver.strip()
    elif raw_launcher_ver is not None:
        # Preserve non-string marker so _classify_era flags unsupported launcher_version metadata without crashing.
        launcher_version = f"__invalid_type__:{type(raw_launcher_ver).__name__}"

    kind = "crash_report" if ("crash_class" in record or "log_tail" in record) else (
        "result_json" if ("runId" in record or "observedSeconds" in record or "backendRequests" in record) else "squad_session"
    )

    return NormalizedIncidentInput(
        source_kind=kind,
        incident_id=inc_id,
        player=_pick_str(record, "player", "Player", "nickname"),
        host_label=_pick_str(record, "host_label", "hostLabel"),
        launcher_version=launcher_version,
        match_hash=_pick_str(record, "match_hash", "matchHash"),
        mode=_pick_str(record, "mode", "Mode"),
        director_mode=_pick_str(record, "director_mode", "directorMode"),
        exit_code=exit_code,
        duration_sec=duration_sec,
        missions_started=m_start,
        missions_completed=m_done,
        squad_size=squad_size,
        crash_class=crash_class,
        status_summary=status_summary,
        received_utc=_pick_str(record, "received_utc", "completedUtc", "startedUtc"),
        flight_tag=flight_tag,
        log_text="\n".join(log_chunks),
    )


def _clamp01(val: float) -> float:
    return max(0.0, min(0.99, val))


_CATALOG_REV_RE = re.compile(r"(?:^|[^a-z0-9])r(?P<rev>\d{2,3})-[0-9a-f]{4}\b", re.IGNORECASE)
_LAUNCHER_SEMVER_RE = re.compile(
    r"^\s*v?(?P<maj>\d+)\.(?P<min>\d+)\.(?P<pat>\d+)(?:[-+][A-Za-z0-9._-]+)?\s*$"
)


def _classify_era(
    inp: NormalizedIncidentInput,
    evs: Sequence[FlightRecorderEvent],
) -> tuple[str, str | None]:
    """Return ('legacy' | 'v29_plus' | 'conflict' | 'unknown', era_note_or_none)."""
    votes: list[tuple[str, bool]] = []
    unsupported_notes: list[str] = []
    if inp.launcher_version is not None:
        if not isinstance(inp.launcher_version, str) or inp.launcher_version.startswith("__invalid_type__:"):
            unsupported_notes.append(f"non-string launcher_version ({inp.launcher_version!r})")
        else:
            mv = _LAUNCHER_SEMVER_RE.match(inp.launcher_version)
            if mv and int(mv.group("maj")) >= 2:
                tup = (int(mv.group("maj")), int(mv.group("min")), int(mv.group("pat")))
                votes.append((f"launcher_version={inp.launcher_version!r}", tup >= (2, 9, 0)))
            else:
                unsupported_notes.append(f"unsupported launcher_version={inp.launcher_version!r}")
    if isinstance(inp.match_hash, str) and inp.match_hash:
        mr = _CATALOG_REV_RE.search(inp.match_hash)
        if mr:
            votes.append((f"match_hash={inp.match_hash!r}", int(mr.group("rev")) >= 34))
    log_blob = inp.log_text if isinstance(inp.log_text, str) else ""
    has_v29_log_markers = (
        "CHAOS_UPSTREAM_HOST_CHANGED" in log_blob
        or "cd29:" in log_blob
        or any(ev.trigger == "lobby_drop" and bool(ev.enriched_tag_meta) for ev in evs)
    )
    if has_v29_log_markers:
        votes.append(("v2.9/r34_log_markers=True", True))

    if not votes:
        extra = f" (ignored {', '.join(unsupported_notes)})" if unsupported_notes else ""
        return (
            "unknown",
            f"No launcher_version or rNN-xxxx match_hash present in input{extra}; version-specific root-cause attribution (pre-v2.9.0/<=r33 defect vs v2.9.0+/r34+ behavior) is unverified.",
        )
    if any(v for _, v in votes) and any(not v for _, v in votes):
        detail = ", ".join(lbl for lbl, _ in votes)
        return (
            "conflict",
            f"Conflicting version/catalog signals ({detail}); era-specific root-cause attribution is uncertain until installed launcher and mod archive revisions are verified.",
        )
    if all(v for _, v in votes):
        return ("v29_plus", None)
    return ("legacy", None)


def classify_incident(
    inp: NormalizedIncidentInput,
    min_confidence: float = 0.20,
) -> IncidentReport:
    """Classify a normalized session, crash, or flight-recorder event into #49-#53 signatures."""
    combined_text_parts = []
    if inp.log_text:
        combined_text_parts.append(inp.log_text)
    if inp.status_summary:
        combined_text_parts.append(inp.status_summary)
    sig = extract_companion_signals("\n".join(combined_text_parts))

    if inp.flight_tag:
        tag_ev = parse_flight_recorder(inp.flight_tag)
        if tag_ev is not None:
            # Avoid duplicating if identical raw_tag already came from full log_tail
            if not any(ev.raw_tag == tag_ev.raw_tag and not ev.is_truncated_tag for ev in sig.flight_events):
                if not any(ev.raw_line == tag_ev.raw_line for ev in sig.flight_events):
                    sig.flight_events.insert(0, tag_ev)

    evs = sig.flight_events
    blind_spots: list[str] = []
    for ev in evs:
        if ev.is_truncated_tag:
            blind_spots.append(
                f"D1 flight_recorder_tag `{ev.raw_tag}` was whitespace-clipped by SquadReportClient.SanitizeFlightRecorderTag, omitting ph=/g=/bc= ring context."
            )

    matches: list[SignatureMatch] = []

    # Helper aggregates across all flight events in this incident
    all_bcs = [bc for ev in evs for bc in ev.breadcrumbs]
    dr_masks = [bc.decoded.get("why_mask", 0) for bc in all_bcs if bc.code == "DR"]
    for ev in evs:
        if "why_mask" in ev.enriched_tag_meta:
            dr_masks.append(int(ev.enriched_tag_meta["why_mask"]))
    combined_dr = 0
    for m in dr_masks:
        combined_dr |= int(m)

    has_host_migration_bc = any(
        bc.code == "HS" and bc.decoded.get("to_code") == "M" for bc in all_bcs
    ) or bool(combined_dr & 0x04)
    has_remote_host_lost_bc = any(
        bc.code == "HS" and bc.decoded.get("from_code") == "R" and bc.decoded.get("to_code") in ("N", "S")
        for bc in all_bcs
    ) or bool(combined_dr & 0x08)
    has_role_promotion_bc = any(
        bc.code == "RL" and bc.decoded.get("from_code") == "J" and bc.decoded.get("to_code") in ("H", "S")
        for bc in all_bcs
    ) or bool(combined_dr & 0x01)
    has_peer_join_bc = any(
        bc.code in ("LB", "SY")
        or (bc.code == "PR" and bc.decoded.get("to_peers", 0) > bc.decoded.get("from_peers", 0) and bc.decoded.get("to_peers", 0) >= 2)
        or (bc.code == "RL" and bc.decoded.get("from_code") == "S" and bc.decoded.get("to_code") in ("H", "J"))
        for bc in all_bcs
    )

    # 1. ship_join_package_stall (#49 / #52)
    stall_evs = [ev for ev in evs if ev.trigger == "watchdog_freeze"]
    ship_stall_score = 0.0
    ship_stall_evidence: list[str] = []
    for ev in stall_evs:
        st_code = ev.phase.state_code if ev.phase else ev.enriched_tag_meta.get("state_code")
        dur = ev.duration_ms or 3000
        if st_code in ("SH", "PS", "PM"):
            ship_stall_score = max(ship_stall_score, 0.84)
            ship_stall_evidence.append(
                f"`{ev.raw_tag}` observed in `{STATE_NAMES.get(st_code, st_code)}` ({dur} ms main-thread freeze)."
            )
            if ev.phase and (ev.phase.peers >= 2 or ev.phase.role_code in ("H", "J")):
                ship_stall_score += 0.08
                ship_stall_evidence.append(
                    f"Co-op phase `{ev.phase.state_code},{ev.phase.role_code},p{ev.phase.peers}` active during ship freeze."
                )
        elif ev.is_truncated_tag:
            # Bare D1 tag trig=watchdog_freeze(3102ms,+0x1060D6) without ph=
            ship_stall_score = max(ship_stall_score, 0.68)
            ship_stall_evidence.append(
                f"Truncated D1 freeze tag `{ev.raw_tag}` ({dur} ms); inspect RVA `{ev.code_rva}` for ship-join wait site."
            )
            if (inp.squad_size or 0) >= 2 or inp.host_label:
                ship_stall_score += 0.10
                ship_stall_evidence.append(
                    f"Session metadata indicates co-op squad (squad_size={inp.squad_size}, host_label={inp.host_label!r})."
                )
        if ev.rva_int in (0xFBE98, 0xFBF42, 0x106030, 0x1060D0, 0x1060D6, 0x10BB9A, 0x626860) or (
            ev.code_module == "game.dll" and ev.rva_int == 0x12FE350
        ):
            ship_stall_score += 0.08
            ship_stall_evidence.append(
                f"Stall RVA `{ev.code_rva}` ({ev.rva_symbol or 'wait/package barrier'}) matches ship-join render/package wait path."
            )

    if has_peer_join_bc and (stall_evs or sig.stall_samples):
        ship_stall_score += 0.09
        ship_stall_evidence.append("Flight-recorder ring shows lobby/sync/peer-join transition immediately preceding freeze.")

    for sm in sig.stall_samples:
        if sm["state"] in (3, 5, 6):  # SHIP=3, PREPARE_SHIP=5, PREPARE_MISSION=6
            ship_stall_score = max(ship_stall_score, 0.86)
            ship_stall_evidence.append(
                f"`MAIN_THREAD_STALL_SAMPLE` gap={sm['gap_ms']}ms in state={sm['state']} rip={sm['rip']} stack={sm['stack']}."
            )

    era, era_note = _classify_era(inp, evs)
    record_era_blind_spot = era == "conflict"

    # Ship-state RenderFlush premature 250ms pool_timeout (pre-v2.9.0 / <= r33 renderCloseActive=1 bug, or unexpected <=320ms regression)
    for ev in evs:
        if (
            ev.trigger == "abnormal_teardown"
            and ev.detail == "pool_timeout"
            and (ev.duration_ms is not None and ev.duration_ms <= 320)
            and ev.phase is not None
            and ev.phase.state_code == "SH"
            and not any(bc.code == "QT" for bc in ev.breadcrumbs)
        ):
            if era == "legacy":
                ship_stall_score = max(ship_stall_score, 0.82)
                ship_stall_evidence.append(
                    f"Pre-v2.9.0 (`<= r33`): in-play `HF_STATE_SHIP` hit `{ev.raw_tag}` (~250ms quit budget instead of 1500ms live budget) without `QT(...)` due to legacy `RenderWait` conflating `RenderFlush` with quit."
                )
            elif era == "v29_plus":
                ship_stall_score = max(ship_stall_score, 0.78)
                ship_stall_evidence.append(
                    f"v2.9.0+ (`r34+`) regression check: in-play `HF_STATE_SHIP` hit `{ev.raw_tag}` (<=320ms pool_timeout without `QT(...)`); verify `g_quitting` vs `g_render_wait_depth` separation."
                )
            elif era == "conflict":
                ship_stall_score = max(ship_stall_score, 0.70)
                ship_stall_evidence.append(
                    f"Uncertain version era ({era_note}): `{ev.raw_tag}` in `HF_STATE_SHIP` without `QT(...)`; verify installed `clean-exit` version (`<=0.3.9` legacy quit-budget conflation vs `>=0.3.10` regression)."
                )
            else:
                record_era_blind_spot = True
                ship_stall_score = max(ship_stall_score, 0.80)
                ship_stall_evidence.append(
                    f"Unverified version era (missing `launcher_version` / `rNN-xxxx` `match_hash`): `{ev.raw_tag}` in `HF_STATE_SHIP` without `QT(...)`; verify installed `clean-exit` version (`<=0.3.9` legacy quit-budget conflation vs `>=0.3.10` regression)."
                )

    if ship_stall_score >= min_confidence:
        if era == "v29_plus":
            ship_summary = "Main gameplay thread stalled >=3s on ship/join barrier during peer package streaming or RenderFlush/TaskManager wait (v2.9.0+/r34+: inspect live HF_STATE_SHIP worker-wake telemetry and peer bundle load)."
        elif era == "legacy":
            ship_summary = "Main gameplay thread stalled >=3s on ship/join barrier while streaming peer packages or waiting on RenderFlush/TaskManager (pre-v2.9.0/<=r33 lacked HF_STATE_SHIP worker wakes)."
        elif era == "conflict":
            ship_summary = "Uncertain version era (conflicting launcher vs catalog metadata): main gameplay thread stalled on ship/join barrier; verify installed clean-exit/heavy-seaf versions before attributing cause."
        else:
            record_era_blind_spot = True
            ship_summary = "Main gameplay thread stalled on ship/join barrier during peer package streaming or RenderFlush/TaskManager wait (version era unverified; supply launcher_version / rNN-xxxx match_hash to distinguish <=r33 vs r34+)."
        matches.append(
            SignatureMatch(
                signature="ship_join_package_stall",
                issue_refs=["#49", "#52"],
                confidence=_clamp01(ship_stall_score),
                severity="high",
                summary=ship_summary,
                evidence=ship_stall_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_wake_stalled_workers"],
                    CALL_SITES["clean_exit_render_wait"],
                    CALL_SITES["clean_exit_is_quitting"],
                    CALL_SITES["clean_exit_tm_is_complete"],
                    CALL_SITES["clean_exit_stall_sampler"],
                    CALL_SITES["chaos_d12_slot_sync"],
                    CALL_SITES["chaos_load_entities_detour"],
                    CALL_SITES["seaf_worker_heap_scan"],
                    CALL_SITES["seaf_ship_asset_tick"],
                ],
            )
        )

    # 2. authority_handoff_race (#50 / #53)
    handoff_score = 0.0
    handoff_evidence: list[str] = []
    if has_host_migration_bc:
        handoff_score = max(handoff_score, 0.85)
        handoff_evidence.append("Flight-recorder ring recorded `HS(R>M)` / `DR(0x4)` remote host cookie migration.")
    if sig.chaos_host_migrations:
        handoff_score = max(handoff_score, 0.86)
        for cm in sig.chaos_host_migrations:
            handoff_evidence.append(
                f"`CHAOS_HOST_MIGRATION` old_host={cm['old_host']}->new_host={cm['new_host']} epoch={cm['epoch']} live={cm['live']} alias_outstanding={cm['alias_outstanding']}."
            )
    if (has_remote_host_lost_bc or has_role_promotion_bc) and any(
        ev.trigger in ("fault", "abnormal_teardown", "watchdog_freeze")
        or (ev.phase and ev.phase.state_code in ("MN", "PS", "SH") and ev.guards.get("bk", 0) > 0)
        for ev in evs
    ):
        handoff_score = max(handoff_score, 0.84)
        handoff_evidence.append(
            "Host departure / role handoff (`HS(R>N|S)` or `RL(J>H|S)`) coincided with Bikeshed pressure, stall, or fault."
        )
    if sig.chaos_pkg_releases and (has_host_migration_bc or has_remote_host_lost_bc or has_role_promotion_bc or inp.peer_host_departed):
        handoff_score = max(handoff_score, 0.80)
        total_rel = sum(x["released"] for x in sig.chaos_pkg_releases)
        max_ret = max(x["retained"] for x in sig.chaos_pkg_releases)
        handoff_evidence.append(
            f"`CHAOS_PKG_RELEASE` drained {total_rel} foreign packages (max retained={max_ret}) across post-migration transition."
        )
    if inp.peer_host_departed:
        handoff_score = max(handoff_score, 0.78)
        handoff_evidence.extend(inp.peer_cohort_notes)
        if (inp.missions_started or 0) > (inp.missions_completed or 0):
            handoff_score += 0.10
            handoff_evidence.append(
                f"Mission incomplete across peer host departure (`missions_started={inp.missions_started}` > `missions_completed={inp.missions_completed}`)."
            )
    # 3-4 player surviving non-promoted joiner signature: HS(R>M) or DR(0x4) while role stays JOINER (J) and peers >= 2
    for ev in evs:
        if (
            (has_host_migration_bc or (combined_dr & 0x04))
            and ev.phase is not None
            and ev.phase.role_code == "J"
            and ev.phase.peers >= 2
        ):
            if era == "legacy":
                handoff_score = max(handoff_score, 0.91)
                handoff_evidence.append(
                    f"Surviving non-promoted joiner (`ph={ev.phase.state_code},J,p{ev.phase.peers}` with `HS(R>M)`/`DR(0x4)`, pre-v2.9.0/`<= r33`): legacy binary `Host()` stayed 0->0 so `HandleHostMigration` never ran on this peer."
                )
            elif era == "v29_plus":
                handoff_score = max(handoff_score, 0.91)
                handoff_evidence.append(
                    f"Surviving non-promoted joiner (`ph={ev.phase.state_code},J,p{ev.phase.peers}` with `HS(R>M)`/`DR(0x4)`, v2.9.0+/`r34+`): upstream host handoff observed; verify `CHAOS_UPSTREAM_HOST_CHANGED` epoch reset and new-host heartbeat sync."
                )
            elif era == "conflict":
                handoff_score = max(handoff_score, 0.78)
                handoff_evidence.append(
                    f"Uncertain version era ({era_note}): surviving non-promoted joiner (`ph={ev.phase.state_code},J,p{ev.phase.peers}` with `HS(R>M)`/`DR(0x4)`); verify installed `chaos-invasions` version (`<=0.5.107` binary-Host omission vs `>=0.5.108` handoff)."
                )
            else:
                record_era_blind_spot = True
                handoff_score = max(handoff_score, 0.90)
                handoff_evidence.append(
                    f"Surviving non-promoted joiner (`ph={ev.phase.state_code},J,p{ev.phase.peers}` with `HS(R>M)`/`DR(0x4)`, unverified version era): upstream host handoff observed; verify installed `chaos-invasions` version (`<=0.5.107` binary-Host omission vs `>=0.5.108` `CHAOS_UPSTREAM_HOST_CHANGED` handoff)."
                )

    if handoff_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="authority_handoff_race",
                issue_refs=["#50", "#53"],
                confidence=_clamp01(handoff_score),
                severity="critical" if inp.exit_code != 0 else "high",
                summary="Mid-mission or post-departure host authority handoff window hit role-collapse, epoch sync, or post-migration ship package-drain contention.",
                evidence=handoff_evidence,
                call_sites=[
                    CALL_SITES["chaos_update_role_check"],
                    CALL_SITES["chaos_handle_host_migration"],
                    CALL_SITES["chaos_apply_shared_state"],
                    CALL_SITES["chaos_adopt_host_epoch"],
                    CALL_SITES["chaos_release_owned_pkgs"],
                    CALL_SITES["chaos_record_owned_pkg"],
                    CALL_SITES["clean_exit_poll_coop"],
                ],
            )
        )

    # 3. lobby_host_departure_drop (#50 / #53)
    drop_evs = [ev for ev in evs if ev.trigger == "lobby_drop"]
    drop_score = 0.0
    drop_evidence: list[str] = []
    if drop_evs:
        for ev in drop_evs:
            if ev.is_truncated_tag and not ev.enriched_tag_meta:
                drop_score = max(drop_score, 0.74)
                drop_evidence.append(
                    f"Session uploaded bare `{ev.raw_tag}` tag; exact `DR(...)` bitmask and `ph=` state were clipped at first space by `SanitizeFlightRecorderTag`."
                )
            else:
                drop_score = max(drop_score, 0.88)
                reasons = [name for bit, name in DROP_REASON_BITS if combined_dr & bit]
                ph_desc = (
                    f"{ev.phase.state_code},{ev.phase.role_code},p{ev.phase.peers}"
                    if ev.phase
                    else str(ev.enriched_tag_meta)
                )
                drop_evidence.append(
                    f"`{ev.raw_line}` recorded co-op drop in `{ph_desc}` (reasons={reasons or ['unspecified']})."
                )
        if (inp.missions_started or 0) > (inp.missions_completed or 0):
            drop_score += 0.08
            drop_evidence.append(
                f"Active mission lost before completion (`missions_started={inp.missions_started}`, `missions_completed={inp.missions_completed}`)."
            )
        if inp.peer_host_departed:
            drop_score += 0.06
            drop_evidence.extend(inp.peer_cohort_notes)

    if drop_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="lobby_host_departure_drop",
                issue_refs=["#50", "#53"],
                confidence=_clamp01(drop_score),
                severity="high" if (inp.missions_started or 0) > (inp.missions_completed or 0) else "medium",
                summary="Joiner lost remote host or dropped to solo/ship after host departure.",
                evidence=drop_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_poll_coop"],
                    CALL_SITES["clean_exit_format_summary"],
                    CALL_SITES["launcher_sanitize_flight_tag"],
                    CALL_SITES["telemetry_admin_squad"],
                ],
            )
        )

    # 4. renderer_teardown_wait (#51 / #50)
    rw_score = 0.0
    rw_evidence: list[str] = []
    for ev in evs:
        if ev.trigger == "abnormal_teardown" and ev.detail == "render_wait":
            rw_score = max(rw_score, 0.92)
            rw_evidence.append(
                f"`{ev.raw_tag}` fired on render fence wait ({ev.duration_ms} ms at `{ev.code_rva}` {ev.rva_symbol or ''})."
            )
        elif any(bc.code == "RW" for bc in ev.breadcrumbs):
            rw_bcs = [bc for bc in ev.breadcrumbs if bc.code == "RW"]
            max_rw = max((bc.decoded.get("elapsed_ms", 0) for bc in rw_bcs), default=0)
            rw_score = max(rw_score, 0.76)
            rw_evidence.append(f"Flight-recorder ring contains `RW({max_rw})` render barrier stall breadcrumb.")
    for rw in sig.render_close_waits:
        rw_score = max(rw_score, 0.88 if (rw["shared_wakes"] > 0 or rw["native_result"] == 0) else 0.72)
        rw_evidence.append(
            f"`RENDER_CLOSE_WAIT` elapsed={rw['elapsed_ms']}ms shared_wakes={rw['shared_wakes']} native_result={rw['native_result']} caller={rw['caller']}."
        )

    if rw_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="renderer_teardown_wait",
                issue_refs=["#51", "#50"],
                confidence=_clamp01(rw_score),
                severity="medium" if inp.exit_code == 0 else "high",
                summary="Main thread blocked >=250ms in Stingray renderer ticket wait (`RenderFlush` / `RenderClose` / app destructor) requiring shared worker wakes.",
                evidence=rw_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_render_wait"],
                    CALL_SITES["clean_exit_wake_render_workers"],
                    CALL_SITES["clean_exit_is_quitting"],
                ],
            )
        )

    # 5. seat_escrow_leak (#50 / #53 / Heavy SEAF co-op)
    seat_score = 0.0
    seat_evidence: list[str] = []
    seaf_signal_kinds = (
        int(sig.seaf_custom_limit_hits > 0)
        + int(sig.seaf_post_spawn_throws > 0)
        + int(sig.seaf_ship_director_null_hits > 0)
    )
    if sig.seaf_custom_limit_hits > 0:
        if era == "legacy":
            seat_score = max(seat_score, 0.88)
            seat_evidence.append(
                f"Pre-v2.9.0 (`<= r33`): observed {sig.seaf_custom_limit_hits} `custom squad limit reached (18 troops)` refusal(s); legacy `unverified_troops += 6` leaked 6 seats per post-spawn throw."
            )
        elif era == "v29_plus":
            seat_score = max(seat_score, 0.78)
            seat_evidence.append(
                f"v2.9.0+ (`r34+`): observed {sig.seaf_custom_limit_hits} `custom squad limit reached (18 troops)` refusal(s); active custom troops + pending calls + 25s-tracked `unverified_shuttles` hit the 18-troop cap (check for suspected reclamation regression only if cap stays latched >25s after shuttle departure)."
            )
        elif era == "conflict":
            seat_score = max(seat_score, 0.68)
            seat_evidence.append(
                f"Uncertain version era ({era_note}): observed {sig.seaf_custom_limit_hits} `custom squad limit reached (18 troops)` refusal(s); verify installed `heavy-seaf-presence` version (`<=1.2.0-clonedivers.48` legacy leak vs `>=1.2.0-clonedivers.49` active cap/reclamation)."
            )
        else:
            record_era_blind_spot = True
            seat_score = max(seat_score, 0.74)
            seat_evidence.append(
                f"Unverified version era (missing `launcher_version` / `rNN-xxxx` `match_hash`): observed {sig.seaf_custom_limit_hits} `custom squad limit reached (18 troops)` refusal(s); cannot attribute to pre-v2.9.0 seat leak without confirming `heavy-seaf-presence <= 1.2.0-clonedivers.48` (`<= r33`) vs normal `>= 1.2.0-clonedivers.49` (`r34+`) 18-troop cap saturation."
            )
    if sig.seaf_post_spawn_throws > 0:
        if era == "legacy":
            seat_score = max(seat_score, 0.93)
            seat_evidence.append(
                f"Pre-v2.9.0 (`<= r33`): observed {sig.seaf_post_spawn_throws} post-`RequestEntitySpawn` (`0xFD9710`) validation throw(s) while `entered == true`, leaking 6 custom squad seats."
            )
        elif era == "v29_plus":
            seat_score = max(seat_score, 0.82)
            seat_evidence.append(
                f"v2.9.0+ (`r34+`): observed {sig.seaf_post_spawn_throws} post-`RequestEntitySpawn` (`0xFD9710`) validation throw(s); `DispatchCalls` tracks `spawned_id` in `unverified_shuttles` for 25s gone-reclamation (suspected regression only if `spawned_id == 0` fell back to `unverified_troops += 6`)."
            )
        elif era == "conflict":
            seat_score = max(seat_score, 0.72)
            seat_evidence.append(
                f"Uncertain version era ({era_note}): observed {sig.seaf_post_spawn_throws} post-`RequestEntitySpawn` (`0xFD9710`) validation throw(s); cannot distinguish legacy 6-seat leak from `1.2.0-clonedivers.49+` `unverified_shuttles` tracking without verifying installed archive version."
            )
        else:
            record_era_blind_spot = True
            seat_score = max(seat_score, 0.84)
            seat_evidence.append(
                f"Unverified version era (missing `launcher_version` / `rNN-xxxx` `match_hash`): observed {sig.seaf_post_spawn_throws} post-`RequestEntitySpawn` (`0xFD9710`) validation throw(s); verify installed `heavy-seaf-presence` version (`<=1.2.0-clonedivers.48` 6-seat leak vs `>=1.2.0-clonedivers.49` 25s `unverified_shuttles` reclamation)."
            )
    if sig.seaf_ship_director_null_hits > 0:
        if era == "legacy":
            seat_score = max(seat_score, 0.90)
            seat_evidence.append(
                "Pre-v2.9.0 (`<= r33`): `SQUAD_ASSETS_REFUSED` with `invalid game pointer` / `unreadable game data` from legacy ship-state `population()` check latching `failed=true`."
            )
        elif era == "v29_plus":
            seat_score = max(seat_score, 0.80)
            seat_evidence.append(
                "v2.9.0+ (`r34+`): `SQUAD_ASSETS_REFUSED` / `SQUADS_REFUSED` reported `invalid game pointer` / `unreadable game data`; inspect `prove()` / `native_patrol_row()` validation during host warmup (suspected regression if emitted on a joiner ship)."
            )
        elif era == "conflict":
            seat_score = max(seat_score, 0.70)
            seat_evidence.append(
                f"Uncertain version era ({era_note}): `SQUAD_ASSETS_REFUSED` / `SQUADS_REFUSED` reported `invalid game pointer` / `unreadable game data`; verify installed `heavy-seaf-presence` version before attributing between legacy ship `population()` call and `r34+` host warmup validation."
            )
        else:
            record_era_blind_spot = True
            seat_score = max(seat_score, 0.80)
            seat_evidence.append(
                "Unverified version era (missing `launcher_version` / `rNN-xxxx` `match_hash`): `SQUAD_ASSETS_REFUSED` / `SQUADS_REFUSED` reported `invalid game pointer` / `unreadable game data`; verify installed `heavy-seaf-presence` version (`<=1.2.0-clonedivers.48` legacy ship `population()` call vs `>=1.2.0-clonedivers.49` host warmup validation)."
            )
    elif sig.seaf_assets_refusals:
        seat_score = max(seat_score, 0.72)
        seat_evidence.extend(sig.seaf_assets_refusals[:2])

    if era == "unknown" and seaf_signal_kinds >= 2:
        seat_score += 0.09

    if seat_score >= min_confidence:
        if era == "v29_plus":
            seat_summary = "Heavy SEAF custom 18-troop cap refusal, post-spawn shuttle validation refusal (tracked via 25s `unverified_shuttles` reclamation), or host warmup pointer check failure observed."
        elif era == "conflict":
            seat_summary = "Uncertain version era (conflicting launcher vs catalog signals): Heavy SEAF squad cap or pointer refusal observed; verify installed `heavy-seaf-presence` archive version before attributing root cause."
        elif era == "unknown":
            seat_summary = "Unverified version era (missing launcher_version / rNN-xxxx match_hash): Heavy SEAF squad cap, post-spawn validation, or pointer refusal observed; verify installed `heavy-seaf-presence` version (`<=1.2.0-clonedivers.48` vs `>=1.2.0-clonedivers.49`) before attributing root cause."
        else:
            seat_summary = "Pre-v2.9.0 Heavy SEAF squad delivery leaked custom 6-seat escrow (`unverified_troops`), phantom inflight troop delta, or latched `failed=true` on legacy ship `population()` check."
        matches.append(
            SignatureMatch(
                signature="seat_escrow_leak",
                issue_refs=["#50", "#53"],
                confidence=_clamp01(seat_score),
                severity="high" if era == "legacy" else "medium",
                summary=seat_summary,
                evidence=seat_evidence,
                call_sites=[
                    CALL_SITES["seaf_dispatch_calls"],
                    CALL_SITES["seaf_deliver_shuttle"],
                    CALL_SITES["seaf_reconcile_inflight"],
                    CALL_SITES["seaf_ship_asset_tick"],
                    CALL_SITES["seaf_uncatalogued_pkg_pin"],
                    CALL_SITES["chaos_service_drop_zones"],
                ],
            )
        )

    if record_era_blind_spot and era_note and era_note not in blind_spots:
        blind_spots.append(era_note)

    # 6. bikeshed_pool_exhaustion (#50 / #51 / #53)
    bk_score = 0.0
    bk_evidence: list[str] = []
    for ev in evs:
        if ev.trigger == "abnormal_teardown" and ev.detail == "pool_timeout":
            bk_score = max(bk_score, 0.93)
            bk_evidence.append(
                f"`{ev.raw_tag}`: 8,192-slot Stingray Bikeshed task pool remained exhausted after {ev.duration_ms}ms drain budget, failing closed with `0xFFFFFFFF`."
            )
        if ev.rva_int in (0x626296, 0x623E50, 0x626020):
            bk_score = max(bk_score, 0.94)
            bk_evidence.append(
                f"Event RVA `{ev.code_rva}` (`{ev.rva_symbol}`) directly hits Stingray Bikeshed / TaskManager allocation path."
            )
        if ev.guards.get("bk", 0) > 0:
            bk_score = max(bk_score, 0.68)
            bk_evidence.append(f"Flight-recorder guard counter reported `bk={ev.guards['bk']}` Bikeshed interventions.")
        for bc in ev.breadcrumbs:
            if bc.code == "BK":
                act = bc.decoded.get("action")
                cnt = bc.decoded.get("count")
                bk_score = max(bk_score, 0.88 if act == "timeout_fail_closed" else 0.70)
                bk_evidence.append(f"Breadcrumb `BK` recorded `{act}` (batch count={cnt}, -{bc.delta_ms}ms).")
    if sig.bikeshed_timeouts > 0:
        bk_score = max(bk_score, 0.92)
        bk_evidence.append(f"`BIKESHED_POOL_GUARD` logged {sig.bikeshed_timeouts} `timeout_fail_closed` event(s).")
    if sig.bikeshed_stalls:
        for bs in sig.bikeshed_stalls:
            if bs["free_head"] == 0:
                bk_score = max(bk_score, 0.89)
                bk_evidence.append(
                    f"`BIKESHED_STALL` snapshot captured `free_head=0` across `max_tasks={bs['max_tasks']}` (`active_workers={bs['active_workers']}`)."
                )

    if bk_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="bikeshed_pool_exhaustion",
                issue_refs=["#50", "#51", "#53"],
                confidence=_clamp01(bk_score),
                severity="high" if inp.exit_code != 0 or sig.bikeshed_timeouts > 0 else "medium",
                summary="Stingray's 8,192-slot Bikeshed task pool saturated under D3D12 resource-release / package-unload burst.",
                evidence=bk_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_bikeshed_create"],
                    CALL_SITES["clean_exit_tm_create"],
                    CALL_SITES["clean_exit_fault_veh"],
                ],
            )
        )

    # 7. teardown_watchdog_intervention (#51)
    td_score = 0.0
    td_evidence: list[str] = []
    for ev in evs:
        if ev.trigger == "abnormal_teardown" and ev.detail in (
            "committed_quit",
            "wm_close",
            "window_destroyed",
            "nonzero_quit",
            "AV",
        ):
            td_score = max(td_score, 0.94)
            td_evidence.append(
                f"`{ev.raw_tag}` recorded clean-exit teardown intervention (exit_code={inp.exit_code})."
            )
    if (inp.crash_class or "").lower() in ("harmlessquit", "harmless_quit", "harmless-quit"):
        td_score = max(td_score, 0.85)
        td_evidence.append(f"Crash class `{inp.crash_class}` flagged teardown-only exit.")

    if td_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="teardown_watchdog_intervention",
                issue_refs=["#51"],
                confidence=_clamp01(td_score),
                severity="low" if inp.exit_code == 0 else "medium",
                summary="Post-quit or window-destroy shutdown hung or faulted at +0x626296 and was cleanly retired by clean-exit watchdog/VEH.",
                evidence=td_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_watchdog"],
                    CALL_SITES["clean_exit_fault_veh"],
                ],
            )
        )

    # 8. native_guard_fault_or_oob
    fault_score = 0.0
    fault_evidence: list[str] = []
    for ev in evs:
        if ev.trigger == "fault":
            fault_score = max(fault_score, 0.92)
            fault_evidence.append(
                f"In-play severe fault `{ev.raw_tag}` in `{ev.code_module or 'unknown'}` ({ev.rva_symbol or 'unmapped RVA'}, off_game_thread={ev.off_game_thread})."
            )
        oob_total = ev.guards.get("sg", 0) + ev.guards.get("po", 0) + ev.guards.get("cl", 0)
        if oob_total > 0:
            fault_score = max(fault_score, 0.65)
            fault_evidence.append(
                f"Bounds guards repaired OOB engine structures (`sg={ev.guards['sg']}, po={ev.guards['po']}, cl={ev.guards['cl']}`)."
            )
    if sig.scenegraph_repairs or sig.pose_repairs or sig.cloth_repairs:
        fault_score = max(fault_score, 0.68)
        fault_evidence.append(
            f"Companion logs reported SceneGraph={sig.scenegraph_repairs}, PoseOutput={sig.pose_repairs}, ClothPool={sig.cloth_repairs} guard repairs."
        )

    if fault_score >= min_confidence:
        matches.append(
            SignatureMatch(
                signature="native_guard_fault_or_oob",
                issue_refs=["#49", "#50", "#52", "#53"],
                confidence=_clamp01(fault_score),
                severity="critical" if any(ev.trigger == "fault" for ev in evs) or inp.exit_code != 0 else "medium",
                summary="In-play native exception or out-of-bounds SceneGraph / PoseOutput / ClothPool access observed.",
                evidence=fault_evidence,
                call_sites=[
                    CALL_SITES["clean_exit_fault_veh"],
                    CALL_SITES["clean_exit_format_summary"],
                ],
            )
        )

    # 9. d3d12_device_or_vram_hang & lobby_pack_mismatch
    if sig.d3d12_device_hung or inp.exit_code in (-2005270522, -2005270523, 0x887A0006, 0x887A0005):
        matches.append(
            SignatureMatch(
                signature="d3d12_device_or_vram_hang",
                issue_refs=["#49", "#52"],
                confidence=0.91,
                severity="critical",
                summary="Direct3D 12 device removed/hung or VRAM exhaustion during heavy package/texture streaming.",
                evidence=["Observed DXGI_ERROR_DEVICE_HUNG / DEVICE_REMOVED or video-memory failure signal."],
                call_sites=[CALL_SITES["clean_exit_render_wait"]],
            )
        )

    if sig.alamo041_mismatch:
        matches.append(
            SignatureMatch(
                signature="lobby_pack_mismatch",
                issue_refs=["#49", "#50"],
                confidence=0.90,
                severity="high",
                summary="Alamo 041 / pack match_hash or optional_mask mismatch rejected or desynced co-op join.",
                evidence=["Observed Alamo 041 / pack mismatch diagnostic in session summary or log tail."],
                call_sites=[CALL_SITES["telemetry_admin_squad"]],
            )
        )

    matches.sort(key=lambda m: (-m.confidence, m.signature))

    if not matches:
        clean_match = SignatureMatch(
            signature="clean_coop_or_solo_session",
            issue_refs=[],
            confidence=0.95 if inp.exit_code == 0 else 0.45,
            severity="info" if inp.exit_code == 0 else "medium",
            summary="No co-op freeze, host-departure drop, teardown wait, or seat-escrow failure signature detected.",
            evidence=[f"exit_code={inp.exit_code}, missions_started={inp.missions_started}, missions_completed={inp.missions_completed}."],
            call_sites=[],
        )
        matches.append(clean_match)

    top = matches[0]
    seen_issues: list[str] = []
    for m in matches:
        for ref in m.issue_refs:
            if ref not in seen_issues:
                seen_issues.append(ref)

    return IncidentReport(
        incident_id=inp.incident_id,
        source_kind=inp.source_kind,
        player=inp.player,
        match_hash=inp.match_hash,
        exit_code=inp.exit_code,
        primary_signature=top.signature,
        primary_confidence=top.confidence,
        issue_refs=seen_issues,
        flight_events=evs,
        matches=matches,
        telemetry_blind_spots=blind_spots,
    )


# ---- D1 `/admin/squad` Multi-Table Correlator -------------------------------

@dataclass
class SquadExportReport:
    total_sessions: int
    total_crashes: int
    total_lobby_presence: int
    total_launcher_events: int
    signature_counts: dict[str, int]
    lobby_mismatches: list[dict[str, Any]]
    launcher_failures: list[dict[str, Any]]
    incidents: list[IncidentReport]

    def to_dict(self) -> dict[str, Any]:
        return {
            "total_sessions": self.total_sessions,
            "total_crashes": self.total_crashes,
            "total_lobby_presence": self.total_lobby_presence,
            "total_launcher_events": self.total_launcher_events,
            "signature_counts": dict(self.signature_counts),
            "lobby_mismatches": list(self.lobby_mismatches),
            "launcher_failures": list(self.launcher_failures),
            "incidents": [inc.to_dict() for inc in self.incidents],
        }


def _parse_iso_ts(val: str | None) -> float | None:
    if not val or not isinstance(val, str):
        return None
    s = val.strip()
    if s.endswith("Z"):
        s = s[:-1] + "+00:00"
    try:
        dt = datetime.fromisoformat(s)
        if dt.tzinfo is None:
            dt = dt.replace(tzinfo=timezone.utc)
        return dt.timestamp()
    except ValueError:
        return None


def analyze_admin_squad_export(
    export_data: dict[str, Any],
    min_confidence: float = 0.20,
) -> SquadExportReport:
    """Correlate `/admin/squad` D1 JSON (`lobby`, `sessions`, `recent_abnormal_sessions`, `crashes`, `launcher_events`)."""
    lobby = export_data.get("lobby") if isinstance(export_data.get("lobby"), list) else []
    latest_sessions = export_data.get("sessions") if isinstance(export_data.get("sessions"), list) else []
    abnormal_sessions = (
        export_data.get("recent_abnormal_sessions")
        if isinstance(export_data.get("recent_abnormal_sessions"), list)
        else []
    )
    crashes = export_data.get("crashes") if isinstance(export_data.get("crashes"), list) else []
    launcher_events = (
        export_data.get("launcher_events") if isinstance(export_data.get("launcher_events"), list) else []
    )

    # Merge `sessions` (latest per player) and `recent_abnormal_sessions` (last 40 abnormal rows)
    # by session ID so a player's later clean run never hides an earlier abnormal session.
    sessions: list[dict[str, Any]] = []
    by_session_id: dict[Any, int] = {}
    seen_unidentified: set[tuple[Any, ...]] = set()
    for s_row in [*latest_sessions, *abnormal_sessions]:
        if not isinstance(s_row, dict):
            continue
        raw_id = s_row.get("id") if s_row.get("id") is not None else _pick(s_row, "runId", "run_id", "sessionId", "session_id")
        if raw_id is not None and not isinstance(raw_id, (dict, list)):
            norm_key = str(raw_id)
            if norm_key in by_session_id:
                existing = sessions[by_session_id[norm_key]]
                for k, v in s_row.items():
                    if existing.get(k) in (None, "") and v not in (None, ""):
                        existing[k] = v
                continue
            by_session_id[norm_key] = len(sessions)
            sessions.append(dict(s_row))
        else:
            fallback_sig = (
                s_row.get("player"),
                s_row.get("received_utc"),
                s_row.get("exit_code"),
                s_row.get("flight_recorder_tag"),
                s_row.get("match_hash"),
            )
            if fallback_sig in seen_unidentified:
                continue
            seen_unidentified.add(fallback_sig)
            sessions.append(dict(s_row))

    # 1. Check active lobby presence rows for pack/mode/optional_mask drift across playing squadmates
    lobby_mismatches: list[dict[str, Any]] = []
    if len(lobby) >= 2:
        modes = sorted({str(r.get("mode") or "") for r in lobby if isinstance(r, dict) and r.get("mode")})
        hashes = sorted({str(r.get("match_hash") or "") for r in lobby if isinstance(r, dict) and r.get("match_hash")})
        masks = sorted({str(r.get("optional_mask") or "") for r in lobby if isinstance(r, dict) and r.get("optional_mask")})
        directors = sorted({str(r.get("director_mode") or "") for r in lobby if isinstance(r, dict) and r.get("director_mode")})
        if len(hashes) > 1 or len(masks) > 1 or len(modes) > 1:
            lobby_mismatches.append(
                {
                    "players": [r.get("player") for r in lobby if isinstance(r, dict)],
                    "modes": modes,
                    "match_hashes": hashes,
                    "optional_masks": masks,
                    "director_modes": directors,
                    "note": "Active squad_presence peers have divergent match_hash / optional_mask / mode (Alamo 041 / ship-join desync risk).",
                }
            )

    # 2. Normalize merged sessions and pair each crash_report to its best matching session
    #    (same player & compatible match_hash within 15 min, preferring abnormal sessions and smallest |dt|
    #    so a later clean session never steals a crash from an earlier abnormal session).
    norm_sessions: list[NormalizedIncidentInput] = [
        normalize_session_record(s_row, default_id=f"session-{s_row.get('id', idx)}")
        for idx, s_row in enumerate(sessions)
    ]
    session_timestamps = [_parse_iso_ts(inp.received_utc) for inp in norm_sessions]
    matched_crash_indices: set[int] = set()
    claimed_session_indices: set[int] = set()

    for c_idx, c_row in enumerate(crashes):
        if not isinstance(c_row, dict):
            continue
        c_player = _pick_str(c_row, "player", "Player", "nickname")
        c_hash = _pick_str(c_row, "match_hash", "matchHash")
        c_ts = _parse_iso_ts(_pick_str(c_row, "received_utc", "completedUtc", "startedUtc"))

        best_s_idx: int | None = None
        best_rank: tuple[int, float] | None = None
        for s_idx, inp in enumerate(norm_sessions):
            if s_idx in claimed_session_indices:
                continue
            if inp.player != c_player:
                continue
            if inp.match_hash and c_hash and inp.match_hash != c_hash:
                continue
            s_ts = session_timestamps[s_idx]
            if s_ts is not None and c_ts is not None:
                dt = abs(c_ts - s_ts)
                if dt > 900.0:
                    continue
            else:
                dt = 900.0
            is_clean_candidate = 0 if (inp.exit_code != 0 or bool(inp.flight_tag)) else 1
            rank = (is_clean_candidate, dt)
            if best_rank is None or rank < best_rank:
                best_rank = rank
                best_s_idx = s_idx

        if best_s_idx is not None:
            matched_crash_indices.add(c_idx)
            claimed_session_indices.add(best_s_idx)
            inp = norm_sessions[best_s_idx]
            inp.crash_class = inp.crash_class or _pick_str(c_row, "crash_class", "crashClass")
            c_exit = _pick_int(c_row, "exit_code", "exitCode")
            if inp.exit_code == 0 and c_exit is not None:
                inp.exit_code = c_exit
            c_tail = str(c_row.get("log_tail") or "") if isinstance(c_row.get("log_tail"), str) else ""
            c_sum = str(c_row.get("summary") or "") if isinstance(c_row.get("summary"), str) else ""
            inp.log_text = "\n".join(x for x in (inp.log_text, c_sum, c_tail) if x)

    # Standalone crash reports not paired with a latest-per-player session row (recall RN=1 in /admin/squad!)
    for c_idx, c_row in enumerate(crashes):
        if c_idx in matched_crash_indices or not isinstance(c_row, dict):
            continue
        norm_sessions.append(
            normalize_session_record(c_row, default_id=f"crash-{c_row.get('id', c_idx)}")
        )

    # 3. Cross-peer same-`match_hash` cohort correlation (#50 / #53 host-departure cascade detection)
    by_hash: dict[str, list[NormalizedIncidentInput]] = {}
    for inp in norm_sessions:
        if inp.match_hash:
            by_hash.setdefault(inp.match_hash, []).append(inp)

    for m_hash, cohort in by_hash.items():
        if len(cohort) < 2:
            continue
        for peer in cohort:
            peer_ts = _parse_iso_ts(peer.received_utc)
            is_joiner_like = (
                bool(peer.host_label and peer.player and peer.host_label.lower() != peer.player.lower())
                or (peer.flight_tag or "").startswith("trig=lobby_drop")
                or "RL(S>J)" in peer.log_text
                or ",J,p" in peer.log_text
            )
            if not is_joiner_like and (peer.missions_started or 0) <= (peer.missions_completed or 0):
                continue
            for other in cohort:
                if other is peer:
                    continue
                if not other.player:
                    continue
                if peer.player and peer.player.strip().lower() == other.player.strip().lower():
                    continue
                other_ts = _parse_iso_ts(other.received_utc)
                close_in_time = (
                    peer_ts is None
                    or other_ts is None
                    or abs(peer_ts - other_ts) <= 1800.0
                )
                other_is_host_for_peer = bool(
                    peer.host_label
                    and other.player
                    and peer.host_label.lower() == other.player.lower()
                )
                other_faulted_or_quit = (
                    other.exit_code != 0
                    or bool(other.crash_class)
                    or "abnormal_teardown" in (other.flight_tag or "")
                    or "fault" in (other.flight_tag or "")
                )
                if close_in_time and (other_is_host_for_peer or other_faulted_or_quit):
                    peer.peer_host_departed = True
                    peer.peer_cohort_notes.append(
                        f"Same-`match_hash` (`{m_hash}`) squadmate `{other.player}` exited (`exit_code={other.exit_code}`, tag={other.flight_tag!r}, crash={other.crash_class!r}) within cohort window."
                    )

    incidents = [classify_incident(inp, min_confidence=min_confidence) for inp in norm_sessions]

    sig_counts: dict[str, int] = {}
    for inc in incidents:
        sig_counts[inc.primary_signature] = sig_counts.get(inc.primary_signature, 0) + 1

    launcher_failures = [
        {
            "id": ev.get("id"),
            "player": ev.get("player"),
            "operation": ev.get("operation"),
            "outcome": ev.get("outcome"),
            "error_class": ev.get("error_class"),
            "summary": ev.get("summary"),
        }
        for ev in launcher_events
        if isinstance(ev, dict) and ev.get("outcome") in ("failed", "blocked")
    ]

    return SquadExportReport(
        total_sessions=len(sessions),
        total_crashes=len(crashes),
        total_lobby_presence=len(lobby),
        total_launcher_events=len(launcher_events),
        signature_counts=sig_counts,
        lobby_mismatches=lobby_mismatches,
        launcher_failures=launcher_failures,
        incidents=incidents,
    )


# ---- Auto-Detecting Payload Analyzer & Formatting ---------------------------

def analyze_any(
    payload: Any,
    source_label: str = "input",
    min_confidence: float = 0.20,
) -> SquadExportReport | list[IncidentReport]:
    """Analyze an `/admin/squad` dict, session-history list, single session dict, or raw log text."""
    if isinstance(payload, dict):
        if (
            any(k in payload for k in ("sessions", "recent_abnormal_sessions", "crashes", "lobby", "launcher_events"))
            and isinstance(payload.get("sessions", []), list)
            and isinstance(payload.get("recent_abnormal_sessions", []), list)
        ):
            return analyze_admin_squad_export(payload, min_confidence=min_confidence)
        inp = normalize_session_record(payload, default_id=source_label)
        return [classify_incident(inp, min_confidence=min_confidence)]

    if isinstance(payload, list):
        out: list[IncidentReport] = []
        for idx, item in enumerate(payload):
            if isinstance(item, dict):
                inp = normalize_session_record(item, default_id=f"{source_label}-{idx}")
                out.append(classify_incident(inp, min_confidence=min_confidence))
            elif isinstance(item, str):
                inp = NormalizedIncidentInput(
                    source_kind="log_line",
                    incident_id=f"{source_label}-{idx}",
                    log_text=item,
                )
                out.append(classify_incident(inp, min_confidence=min_confidence))
        return out

    if isinstance(payload, (str, bytes)):
        text = decode_game_text(payload)
        stripped = text.lstrip()
        if stripped.startswith(("{", "[")):
            try:
                parsed = json.loads(stripped)
                return analyze_any(parsed, source_label=source_label, min_confidence=min_confidence)
            except json.JSONDecodeError:
                pass
        inp = NormalizedIncidentInput(
            source_kind="raw_log",
            incident_id=source_label,
            log_text=text,
        )
        return [classify_incident(inp, min_confidence=min_confidence)]

    raise TypeError(f"Unsupported payload type: {type(payload)!r}")


def format_markdown(result: SquadExportReport | Sequence[IncidentReport]) -> str:
    lines: list[str] = []
    if isinstance(result, SquadExportReport):
        lines.append("# Co-Op Flight Recorder & `/admin/squad` Triage Report")
        lines.append("")
        lines.append(
            f"- **Sessions:** {result.total_sessions} | **Crashes:** {result.total_crashes} | **Active Lobby:** {result.total_lobby_presence} | **Launcher Events:** {result.total_launcher_events}"
        )
        if result.signature_counts:
            summary_pairs = ", ".join(f"`{k}`={v}" for k, v in sorted(result.signature_counts.items()))
            lines.append(f"- **Signature Breakdown:** {summary_pairs}")
        if result.lobby_mismatches:
            lines.append(f"- **Lobby Pack/Mask Warnings:** {len(result.lobby_mismatches)}")
            for mm in result.lobby_mismatches:
                lines.append(f"  - Players {mm['players']}: hashes={mm['match_hashes']} masks={mm['optional_masks']}")
        lines.append("")
        incidents = result.incidents
    else:
        lines.append("# Co-Op Flight Recorder Triage Report")
        lines.append("")
        incidents = list(result)

    for inc in incidents:
        issues = ", ".join(inc.issue_refs) if inc.issue_refs else "none"
        lines.append(
            f"## `{inc.incident_id}` — `{inc.primary_signature}` (confidence `{inc.primary_confidence:.2f}`, issues: {issues})"
        )
        meta_bits = [f"source=`{inc.source_kind}`", f"exit_code=`{inc.exit_code}`"]
        if inc.player:
            meta_bits.append(f"player=`{inc.player}`")
        if inc.match_hash:
            meta_bits.append(f"match_hash=`{inc.match_hash}`")
        lines.append("- " + " | ".join(meta_bits))
        for m in inc.matches:
            lines.append(f"- **[{m.severity.upper()}] `{m.signature}` ({m.confidence:.2f}):** {m.summary}")
            for ev_line in m.evidence:
                lines.append(f"  - Evidence: {ev_line}")
            for cs in m.call_sites[:4]:
                rva_sfx = f" (`{cs.binary_rva}`)" if cs.binary_rva else ""
                lines.append(f"  - Call-site: `{cs.file}:{cs.line}` `{cs.function}`{rva_sfx}")
        for bs in inc.telemetry_blind_spots:
            lines.append(f"- *Telemetry Note:* {bs}")
        lines.append("")
    return "\n".join(lines).rstrip() + "\n"


def format_table(result: SquadExportReport | Sequence[IncidentReport]) -> str:
    incidents = result.incidents if isinstance(result, SquadExportReport) else list(result)
    header = f"{'INCIDENT':<24} {'PLAYER':<14} {'PRIMARY SIGNATURE':<32} {'CONF':>5} {'EXIT':>11} {'ISSUES':<12}"
    sep = "-" * len(header)
    rows = [header, sep]
    for inc in incidents:
        issues = ",".join(inc.issue_refs) or "-"
        rows.append(
            f"{inc.incident_id[:24]:<24} {(inc.player or '-')[:14]:<14} {inc.primary_signature[:32]:<32} {inc.primary_confidence:>5.2f} {inc.exit_code:>11} {issues[:12]:<12}"
        )
    return "\n".join(rows) + "\n"


def main(argv: Sequence[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Classify Clonedivers co-op Issues #49-#53 from flight_recorder tags, session JSON, or D1 /admin/squad exports."
    )
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument("--tag", help="Single flight_recorder_tag (`trig=...`) or full `clean-exit flight_recorder:` line.")
    src.add_argument("--input", help="Path to `/admin/squad` JSON, `result.json`, session-history JSON, or `.log`/`.journal` file.")
    parser.add_argument(
        "--format",
        choices=("json", "markdown", "table"),
        default="json",
        help="Output format (default: json).",
    )
    parser.add_argument(
        "--min-confidence",
        type=float,
        default=0.20,
        help="Minimum signature confidence threshold in [0.0, 1.0] (default: 0.20).",
    )
    args = parser.parse_args(argv)

    if args.tag is not None:
        result = analyze_any(args.tag, source_label="cli-tag", min_confidence=args.min_confidence)
    else:
        p = Path(args.input)
        raw_bytes = p.read_bytes()
        result = analyze_any(raw_bytes, source_label=p.name, min_confidence=args.min_confidence)

    if args.format == "json":
        if isinstance(result, SquadExportReport):
            payload_out: Any = result.to_dict()
        else:
            payload_out = [inc.to_dict() for inc in result]
        sys.stdout.write(json.dumps(payload_out, indent=2) + "\n")
    elif args.format == "markdown":
        sys.stdout.write(format_markdown(result))
    else:
        sys.stdout.write(format_table(result))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
