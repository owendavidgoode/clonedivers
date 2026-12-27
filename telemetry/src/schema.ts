import { isIPv6 } from 'node:net';

export const MAX_BYTES = 512 * 1024;
export const MAX_SQUAD_BYTES = 32 * 1024;
export const ID = /^[a-f0-9]{32}$/;
export type RecordRow = { kind: string; utc: string; fields: Record<string, string | number | boolean | null> };
export type Chunk = { version: 1; deviceId: string; sessionId: string; chunkId: string; nickname: string; records: RecordRow[] };
export type SquadSessionInput = {
  player: string;
  host_label: string;
  launcher_version: string;
  match_hash: string;
  mode: string;
  perf_tier: string;
  gpu: string;
  ram_gb: number | null;
  duration_sec: number | null;
  exit_code: number;
  avg_fps: number | null;
  low1_fps: number | null;
  status_summary: string;
  director_mode: 'standard' | 'campaign-arc' | 'adaptive-frontline' | 'behind-enemy-lines';
  missions_started: number | null;
  missions_completed: number | null;
  squad_size: number | null;
  flight_recorder_tag: string;
};
export type CrashReportInput = {
  player: string;
  launcher_version: string;
  match_hash: string;
  mode: string;
  perf_tier: string;
  gpu: string;
  ram_gb: number | null;
  exit_code: number;
  crash_class: string;
  summary: string;
  log_tail: string;
};
export type LauncherEventInput = {
  player: string;
  platform: 'windows' | 'linux';
  launcher_version: string;
  operation: string;
  outcome: 'ok' | 'recovered' | 'failed' | 'blocked';
  error_class: string;
  summary: string;
  match_hash: string;
  mode: string;
  perf_tier: string;
  gpu: string;
  ram_gb: number | null;
  duration_sec: number | null;
};
export type SquadPresenceInput = {
  presence_id: string;
  player: string;
  platform: 'windows' | 'linux';
  launcher_version: string;
  mode: '' | 'clonedivers' | 'commandos' | 'empire' | 'regular';
  perf_tier: string;
  match_hash: string;
  optional_mask: string;
  director_mode: 'standard' | 'campaign-arc' | 'adaptive-frontline' | 'behind-enemy-lines';
  theater_preset: '' | 'standard' | 'clone-wars' | 'level12-ultrakill';
  enemy_mask: string;
  status: 'lobby' | 'playing';
};

const kinds = new Set(['context', 'event', 'resource', 'frame', 'crash']);
const key = /^[a-zA-Z][a-zA-Z0-9_.]{0,79}$/;
const safeVersion = /^(?:(?:linux|v)[.-]?)?\d+(?:\.\d+){1,3}(?:[-+][a-zA-Z0-9._-]{1,16})?$/i;
const forbiddenVersionToken = /(?<!\d)\d{17}(?!\d)|\b(?:gh[pousr]_[A-Za-z0-9_]{12,}|github_pat_[A-Za-z0-9_]{12,})/i;
const safeCrashClass = /^[a-zA-Z0-9_.-]{1,64}$/;
const validOperations = new Set([
  'setup_install', 'setup_account', 'setup_pack', 'pack_apply', 'mode_switch',
  'account_sync', 'verify_repair', 'self_update', 'forge_upgrade', 'launch',
  'bridge_connect', 'cache_clean', 'ui_exception',
]);
const validPlatforms = new Set(['windows', 'linux']);
const validOutcomes = new Set(['ok', 'recovered', 'failed', 'blocked']);
const validDirectorModes = new Set(['standard', 'campaign-arc', 'adaptive-frontline', 'behind-enemy-lines']);
const validPresenceStatuses = new Set(['lobby', 'playing']);
const validEnemyMasks = new Set(['0', '1', '3', '4', '5', '7', 'c', 'd', 'f']);
const safeMatchHash = /^[a-z0-9]{1,16}-[0-9a-f]{4}$/i;
const safeOptionalMask = /^[0-9a-f]{1,8}$/i;
const safePresenceId = /^[0-9a-f]{16,32}$/i;
const safePerfTierToken = /^[a-zA-Z0-9 _.-]{1,32}$/;
const safeFlightRecorderTag = /^trig=[A-Za-z0-9_+.,:=()-]{1,64}$/;
const redactedMarker = /<(?:user|ip|email|steam-id|url-redacted|host|redacted(?:-key|-token)?)>/i;
const suppressedCrashClasses = new Set(['clean', 'harmlessquit', 'harmless_quit', 'harmless-quit']);
const octet = '(?:25[0-5]|2[0-4][0-9]|[01]?[0-9]?[0-9])';
const ipv4 = new RegExp('(?<![0-9]\\.?)' + octet + '(?:\\.' + octet + '){3}(?![0-9]|\\.[0-9])', 'g');

function object(v: unknown): v is Record<string, unknown> { return v !== null && typeof v === 'object' && !Array.isArray(v); }
function date(v: unknown): v is string { return typeof v === 'string' && v.length <= 40 && /^20\d\d-/.test(v) && Number.isFinite(Date.parse(v)); }

function pick(obj: Record<string, unknown>, ...names: string[]): unknown {
  for (const name of names) {
    if (Object.prototype.hasOwnProperty.call(obj, name) && obj[name] !== undefined) return obj[name];
  }
  return undefined;
}

const SECRET_SUFFIX = '(?:steamLoginSecure|password|passwd|secret|token|ticket|sessionid|authorization|invitation|(?:api|private)[_.-]?key)';
const SECRET_KEY_ASSIGN = new RegExp(`(${SECRET_SUFFIX}(?:\\\\"|["'])?[ \\t]*[=:][ \\t]*)`, 'gi');
const NEXT_ASSIGN_BEFORE_QUOTE = new RegExp(`(?:^|[\\s,;{\\[])((?:\\\\"|["'])?[a-z0-9_.-]*${SECRET_SUFFIX}(?:\\\\"|["'])?[ \\t]*[=:][ \\t]*)$`, 'i');
const NEWLINE_OPENER = /^[ \t]*(?:[{,\[]|[a-z0-9_.-]+[ \t]*[=:]|(?:\\"|["'])[a-z0-9_.-]+(?:\\"|["'])[ \t]*[=:])[ \t]*$/i;
const PEM_BLOCK = /-----BEGIN [A-Z0-9 ]*(?:PRIVATE KEY|SECRET|TOKEN|KEY)-----(?:\n[ \t]*(?:Proc-Type|DEK-Info|Version|Comment|Charset):[^\n]*(?=\n|$))*(?:\n[ \t]*(?=\n))*(?:\n[ \t]*[A-Za-z0-9+/=]+[ \t]*(?=\n|$))*(?:\n[ \t]*-----END [A-Z0-9 ]*-----)?/gi;

function redactSecretAssignments(input: string): string {
  SECRET_KEY_ASSIGN.lastIndex = 0;
  let out = '';
  let cursor = 0;
  let m: RegExpExecArray | null;
  while ((m = SECRET_KEY_ASSIGN.exec(input)) !== null) {
    if (m.index < cursor) continue;
    let valStart = m.index + m[0].length;
    if (input[valStart] === '\n') {
      const nextLineMatch = input.slice(valStart + 1).match(/^([ \t]*)([^\n]*)/);
      if (nextLineMatch) {
        const candidateLine = nextLineMatch[2];
        const startsQuote = candidateLine.startsWith('\\"') || candidateLine.startsWith('"') || candidateLine.startsWith("'");
        if (startsQuote && !NEWLINE_OPENER.test(candidateLine)) {
          valStart += 1 + nextLineMatch[1].length;
        } else if (!startsQuote && candidateLine.length > 0 && !/[:=]/.test(candidateLine) && !NEWLINE_OPENER.test(candidateLine)) {
          valStart += 1 + nextLineMatch[1].length;
        }
      }
    }
    const quote = input.startsWith('\\"', valStart)
      ? '\\"'
      : input[valStart] === '"' || input[valStart] === "'"
        ? input[valStart]
        : '';
    let valEnd = -1;
    if (quote) {
      const bodyStart = valStart + quote.length;
      const pemMatch = input.slice(bodyStart).match(/^[ \t]*<redacted-key>[ \t]*/);
      if (pemMatch) {
        const afterPem = bodyStart + pemMatch[0].length;
        valEnd = input.startsWith(quote, afterPem) ? afterPem + quote.length : afterPem;
      }
      let i = bodyStart;
      let firstNewline = -1;
      let lastLineStart = valStart;
      while (valEnd === -1 && i < input.length) {
        if (input[i] === '\r' || input[i] === '\n') {
          if (firstNewline === -1) firstNewline = i;
          i++;
          lastLineStart = i;
          continue;
        }
        if (quote === '\\"') {
          if (input[i] === '\\') {
            let bs = 0;
            while (i + bs < input.length && input[i + bs] === '\\') bs++;
            if (input[i + bs] === '"' && bs % 4 === 1) {
              const closeIdx = i + bs - 1;
              const after = closeIdx + 2;
              const nextAssign = input.slice(bodyStart, closeIdx).match(NEXT_ASSIGN_BEFORE_QUOTE);
              if (firstNewline === -1) {
                valEnd = nextAssign ? closeIdx - nextAssign[1].length : after;
              } else {
                const lineBefore = input.slice(lastLineStart, closeIdx);
                const restOnLine = input.slice(after).match(/^[ \t]*(?:$|[\r\n,}\];)])/);
                valEnd = !nextAssign && !NEWLINE_OPENER.test(lineBefore) && restOnLine ? after : firstNewline;
              }
              break;
            }
            i += bs + (input[i + bs] === '"' ? 1 : 0);
            continue;
          }
          i++;
          continue;
        }
        if (input[i] === '\\' && i + 1 < input.length && input[i + 1] !== '\r' && input[i + 1] !== '\n') {
          i += 2;
          continue;
        }
        if (input[i] === quote) {
          const after = i + 1;
          const nextAssign = input.slice(bodyStart, i).match(NEXT_ASSIGN_BEFORE_QUOTE);
          if (firstNewline === -1) {
            valEnd = nextAssign ? i - nextAssign[1].length : after;
          } else {
            const lineBefore = input.slice(lastLineStart, i);
            const restOnLine = input.slice(after).match(/^[ \t]*(?:$|[\r\n,}\];)])/);
            valEnd = !nextAssign && !NEWLINE_OPENER.test(lineBefore) && restOnLine ? after : firstNewline;
          }
          break;
        }
        i++;
      }
      if (valEnd === -1) valEnd = firstNewline !== -1 ? firstNewline : input.length;
    } else {
      const unquoted = input.slice(valStart).match(/^[^\s;,"'}\]]+/);
      if (unquoted) valEnd = valStart + unquoted[0].length;
    }
    if (valEnd > valStart) {
      out += input.slice(cursor, valStart) + '<redacted>';
      cursor = valEnd;
      SECRET_KEY_ASSIGN.lastIndex = cursor;
    }
  }
  return cursor === 0 ? input : out + input.slice(cursor);
}

export function sanitizeText(raw: string, allowNewlines = false): string {
  let text = raw.replace(/\r\n?/g, '\n').replace(/[\x00-\x08\x0b\x0c\x0e-\x1f\x7f]/g, allowNewlines ? '' : ' ');
  text = redactSecretAssignments(
    text
      .replace(PEM_BLOCK, '<redacted-key>')
      .replace(/([\\/](?:Users|home)[\\/]+|(?<![\w./-])\/(?:run\/)?media\/)[^/\\\r\n"']+(?:'[a-z0-9_][^/\\\r\n"']*)*/gi, '$1<user>')
      .replace(/(?:\b[a-z][a-z0-9+.-]{1,31}:(?:\\{0,4}\/){2}|(^|[\s"'(=])\/\/(?:[a-z0-9_.-]+\.[a-z]{2,}\b|(?:[a-z0-9_.-]+|\[[\da-f:.]+\])(?::\d{1,5}\b|(?::\d{1,5})?\/)))[^\s"']*/gi, '$1<url-redacted>')
      .replace(/(?<![a-z0-9._%+-])[a-z0-9._%+-]+@[a-z0-9.-]+\.[a-z]{2,}/gi, '<email>')
      .replace(/(?<![\p{L}\p{N}_]|::)(?:[\da-f]{1,4}:[\da-f]{0,4}:|::)[\da-f:.]{0,43}(?:%[\w.-]+)?(?![:\p{L}\p{N}_])/giu,
        v => isIPv6(v.split('%', 1)[0].replace(/\.$/, '')) ? '<ip>' : v)
      .replace(ipv4, '<ip>')
      .replace(/(?<!\d)\d{17}(?!\d)/g, '<steam-id>')
      .replace(/(?<![\w:\\/])\\{2,}[^\\/\s"]+/g, '<host>')
      .replace(/(Bearer\s+)[A-Za-z0-9._~+/=-]+/gi, '$1<redacted>')
      .replace(/\b(gh[pousr]_[A-Za-z0-9_]{16,}|github_pat_[A-Za-z0-9_]{16,})\b/g, '<redacted-token>'),
  ).replace(/@(everyone|here)\b/gi, '@\u200b$1');
  if (!allowNewlines) text = text.replace(/[\n\t]/g, ' ');
  return text.trim();
}

function reqString(v: unknown, maxLen: number, label: string): string {
  if (typeof v !== 'string') throw new Error(`Invalid ${label}`);
  if (v.length > maxLen * 2) throw new Error(`Invalid ${label}`);
  // The validated launcher version can be a four-part number, just like an IP.
  const cleaned = label === 'launcher_version' ? v.trim() : sanitizeText(v, false);
  if (!cleaned || cleaned.length > maxLen) throw new Error(`Invalid ${label}`);
  return cleaned;
}

function optString(v: unknown, maxLen: number, label: string, allowNewlines = false): string {
  if (v === undefined || v === null || v === '') return '';
  if (typeof v !== 'string' || v.length > maxLen) throw new Error(`Invalid ${label}`);
  return sanitizeText(v, allowNewlines);
}

function optNumber(v: unknown, min: number, max: number, label: string): number | null {
  if (v === undefined || v === null) return null;
  if (typeof v !== 'number' || !Number.isFinite(v) || v < min || v > max) throw new Error(`Invalid ${label}`);
  return v;
}

function intField(v: unknown, fallback: number, label: string): number {
  if (v === undefined || v === null) return fallback;
  if (typeof v !== 'number' || !Number.isInteger(v) || v < -2147483648 || v > 4294967295) throw new Error(`Invalid ${label}`);
  return v;
}

function checkEnvelope(v: unknown, label: string): Record<string, unknown> {
  if (!object(v)) throw new Error(`Invalid ${label}`);
  const keys = Object.keys(v);
  if (!keys.length || keys.length > 40) throw new Error(`Invalid ${label}`);
  for (const k of keys) {
    if (k === '__proto__' || k === 'constructor' || k === 'prototype') throw new Error(`Invalid ${label}`);
  }
  return v;
}

function reqLauncherVersion(obj: Record<string, unknown>): string {
  const v = reqString(pick(obj, 'launcher_version', 'launcherVersion', 'LauncherVersion', 'version', 'Version'), 40, 'launcher_version');
  if (!safeVersion.test(v) || forbiddenVersionToken.test(v)) throw new Error('Invalid launcher_version');
  return v;
}

function optSmallInt(v: unknown, min: number, max: number, label: string): number | null {
  if (v === undefined || v === null) return null;
  if (typeof v !== 'number' || !Number.isInteger(v) || v < min || v > max) throw new Error(`Invalid ${label}`);
  return v;
}

export function validateSession(v: unknown): SquadSessionInput {
  const obj = checkEnvelope(v, 'session');
  const player = reqString(pick(obj, 'player', 'Player', 'nickname', 'Nickname', 'player_name', 'playerName'), 64, 'player');
  const launcherVersion = reqLauncherVersion(obj);
  const durationRaw = optNumber(pick(obj, 'duration_sec', 'durationSec', 'DurationSec', 'durationSeconds'), 0, 604800, 'duration_sec');
  const directorRaw = optString(pick(obj, 'director_mode', 'directorMode', 'DirectorMode'), 32, 'director_mode').toLowerCase();
  const directorMode = directorRaw || 'standard';
  if (!validDirectorModes.has(directorMode)) throw new Error('Invalid director_mode');
  const rawFlightTag = pick(obj, 'flight_recorder_tag', 'flightRecorderTag', 'FlightRecorderTag');
  let flightRecorderTag = '';
  if (rawFlightTag !== undefined && rawFlightTag !== null && rawFlightTag !== '') {
    if (typeof rawFlightTag !== 'string' || rawFlightTag.length > 80) throw new Error('Invalid flight_recorder_tag');
    const trimmedTag = rawFlightTag.trim();
    if (!safeFlightRecorderTag.test(trimmedTag) || redactedMarker.test(trimmedTag) || /(?<!\d)\d{17}(?!\d)|[0-9a-f]{40,}/i.test(trimmedTag)) {
      throw new Error('Invalid flight_recorder_tag');
    }
    const sanitizedTag = sanitizeText(trimmedTag, false);
    if (sanitizedTag !== trimmedTag || redactedMarker.test(sanitizedTag)) {
      throw new Error('Invalid flight_recorder_tag');
    }
    flightRecorderTag = trimmedTag;
  }
  return {
    player,
    host_label: optString(pick(obj, 'host_label', 'hostLabel', 'HostLabel', 'host'), 64, 'host_label'),
    launcher_version: launcherVersion,
    match_hash: optString(pick(obj, 'match_hash', 'matchHash', 'MatchHash'), 80, 'match_hash'),
    mode: optString(pick(obj, 'mode', 'Mode'), 48, 'mode'),
    perf_tier: optString(pick(obj, 'perf_tier', 'perfTier', 'PerfTier', 'tier', 'Tier'), 48, 'perf_tier'),
    gpu: optString(pick(obj, 'gpu', 'Gpu', 'GPU'), 120, 'gpu'),
    ram_gb: optNumber(pick(obj, 'ram_gb', 'ramGb', 'RamGb'), 0, 2048, 'ram_gb'),
    duration_sec: durationRaw === null ? null : Math.round(durationRaw),
    exit_code: intField(pick(obj, 'exit_code', 'exitCode', 'ExitCode'), 0, 'exit_code'),
    avg_fps: optNumber(pick(obj, 'avg_fps', 'avgFps', 'AvgFps'), 0, 2000, 'avg_fps'),
    low1_fps: optNumber(pick(obj, 'low1_fps', 'low1Fps', 'Low1Fps', 'onePercentLowFps'), 0, 2000, 'low1_fps'),
    status_summary: optString(pick(obj, 'status_summary', 'statusSummary', 'StatusSummary', 'summary', 'Summary'), 280, 'status_summary'),
    director_mode: directorMode as SquadSessionInput['director_mode'],
    missions_started: optSmallInt(pick(obj, 'missions_started', 'missionsStarted', 'MissionsStarted'), 0, 99, 'missions_started'),
    missions_completed: optSmallInt(pick(obj, 'missions_completed', 'missionsCompleted', 'MissionsCompleted'), 0, 99, 'missions_completed'),
    squad_size: optSmallInt(pick(obj, 'squad_size', 'squadSize', 'SquadSize'), 1, 4, 'squad_size'),
    flight_recorder_tag: flightRecorderTag,
  };
}

export function validateCrash(v: unknown): CrashReportInput {
  const obj = checkEnvelope(v, 'crash');
  const player = reqString(pick(obj, 'player', 'Player', 'nickname', 'Nickname', 'player_name', 'playerName'), 64, 'player');
  const launcherVersion = reqLauncherVersion(obj);
  const crashClass = reqString(pick(obj, 'crash_class', 'crashClass', 'CrashClass', 'triageClass', 'TriageClass'), 64, 'crash_class');
  if (!safeCrashClass.test(crashClass) || suppressedCrashClasses.has(crashClass.toLowerCase())) {
    throw new Error('Invalid crash_class');
  }
  return {
    player,
    launcher_version: launcherVersion,
    match_hash: optString(pick(obj, 'match_hash', 'matchHash', 'MatchHash'), 80, 'match_hash'),
    mode: optString(pick(obj, 'mode', 'Mode'), 48, 'mode'),
    perf_tier: optString(pick(obj, 'perf_tier', 'perfTier', 'PerfTier', 'tier', 'Tier'), 48, 'perf_tier'),
    gpu: optString(pick(obj, 'gpu', 'Gpu', 'GPU'), 120, 'gpu'),
    ram_gb: optNumber(pick(obj, 'ram_gb', 'ramGb', 'RamGb'), 0, 2048, 'ram_gb'),
    exit_code: intField(pick(obj, 'exit_code', 'exitCode', 'ExitCode'), 1, 'exit_code'),
    crash_class: crashClass,
    summary: reqString(pick(obj, 'summary', 'Summary', 'message', 'Message'), 500, 'summary'),
    log_tail: optString(pick(obj, 'log_tail', 'logTail', 'LogTail', 'tail', 'Tail', 'errorTail'), MAX_SQUAD_BYTES, 'log_tail', true).slice(-2048),
  };
}

export function validateLauncherEvent(v: unknown): LauncherEventInput {
  const obj = checkEnvelope(v, 'launcher_event');
  const player = reqString(pick(obj, 'player', 'Player', 'nickname', 'Nickname', 'player_name', 'playerName'), 64, 'player');
  const launcherVersion = reqLauncherVersion(obj);
  const platform = reqString(pick(obj, 'platform', 'Platform', 'os', 'OS'), 16, 'platform').toLowerCase();
  if (!validPlatforms.has(platform)) throw new Error('Invalid platform');
  const operation = reqString(pick(obj, 'operation', 'Operation'), 40, 'operation').toLowerCase();
  if (!validOperations.has(operation)) throw new Error('Invalid operation');
  const outcome = reqString(pick(obj, 'outcome', 'Outcome'), 16, 'outcome').toLowerCase();
  if (!validOutcomes.has(outcome)) throw new Error('Invalid outcome');
  const errorClass = optString(pick(obj, 'error_class', 'errorClass', 'ErrorClass'), 64, 'error_class');
  if (errorClass && !safeCrashClass.test(errorClass)) throw new Error('Invalid error_class');
  const durationRaw = optNumber(pick(obj, 'duration_sec', 'durationSec', 'DurationSec', 'durationSeconds'), 0, 604800, 'duration_sec');
  return {
    player,
    platform: platform as 'windows' | 'linux',
    launcher_version: launcherVersion,
    operation,
    outcome: outcome as 'ok' | 'recovered' | 'failed' | 'blocked',
    error_class: errorClass,
    summary: optString(pick(obj, 'summary', 'Summary', 'message', 'Message'), 500, 'summary'),
    match_hash: optString(pick(obj, 'match_hash', 'matchHash', 'MatchHash'), 80, 'match_hash'),
    mode: optString(pick(obj, 'mode', 'Mode'), 48, 'mode'),
    perf_tier: optString(pick(obj, 'perf_tier', 'perfTier', 'PerfTier', 'tier', 'Tier'), 48, 'perf_tier'),
    gpu: optString(pick(obj, 'gpu', 'Gpu', 'GPU'), 120, 'gpu'),
    ram_gb: optNumber(pick(obj, 'ram_gb', 'ramGb', 'RamGb'), 0, 2048, 'ram_gb'),
    duration_sec: durationRaw === null ? null : Math.round(durationRaw),
  };
}

function normalizePresenceMode(raw: string): '' | 'clonedivers' | 'commandos' | 'empire' | 'regular' {
  const m = raw.trim().toLowerCase();
  if (!m) return '';
  if (m === 'clonedivers' || m === 'clones' || m === 'clone') return 'clonedivers';
  if (m === 'commandos' || m === 'commando' || m === 'delta') return 'commandos';
  if (m === 'empire' || m === 'empiredivers') return 'empire';
  if (m === 'regular' || m === 'vanilla' || m === 'helldivers') return 'regular';
  throw new Error('Invalid mode');
}

function normalizePresenceTheaterPreset(raw: string): '' | 'standard' | 'clone-wars' | 'level12-ultrakill' {
  const t = raw.trim().toLowerCase();
  if (!t) return '';
  if (t === 'standard') return 'standard';
  if (t === 'clone-wars' || t === 'galactic-civil-war') return 'clone-wars';
  if (t === 'level12-ultrakill') return 'level12-ultrakill';
  throw new Error('Invalid theater_preset');
}

export function validatePresence(v: unknown): SquadPresenceInput {
  const obj = checkEnvelope(v, 'presence');
  const rawPlayer = pick(obj, 'player', 'Player', 'nickname', 'Nickname', 'player_name', 'playerName');
  if (typeof rawPlayer !== 'string' || /[\\/]/.test(rawPlayer)) throw new Error('Invalid player');
  const player = reqString(rawPlayer, 40, 'player').replace(/\s+/g, ' ').trim();
  if (!player || redactedMarker.test(player)) throw new Error('Invalid player');

  const rawPresenceId = optString(pick(obj, 'presence_id', 'presenceId', 'PresenceId'), 32, 'presence_id').toLowerCase();
  let presenceId: string;
  if (rawPresenceId) {
    if (!safePresenceId.test(rawPresenceId)) throw new Error('Invalid presence_id');
    presenceId = rawPresenceId;
  } else if (player.toLowerCase() === 'anonymous') {
    throw new Error('Anonymous presence requires presence_id');
  } else {
    presenceId = 'label:' + player.toLowerCase();
  }

  const launcherVersion = reqLauncherVersion(obj);
  const platform = reqString(pick(obj, 'platform', 'Platform', 'os', 'OS'), 16, 'platform').toLowerCase();
  if (!validPlatforms.has(platform)) throw new Error('Invalid platform');

  const mode = normalizePresenceMode(optString(pick(obj, 'mode', 'Mode'), 32, 'mode'));

  const perfTier = optString(pick(obj, 'perf_tier', 'perfTier', 'PerfTier', 'tier', 'Tier'), 32, 'perf_tier');
  if (perfTier && (!safePerfTierToken.test(perfTier) || redactedMarker.test(perfTier))) {
    throw new Error('Invalid perf_tier');
  }

  const matchHashRaw = optString(pick(obj, 'match_hash', 'matchHash', 'MatchHash'), 24, 'match_hash');
  if (matchHashRaw && !safeMatchHash.test(matchHashRaw)) throw new Error('Invalid match_hash');

  const optionalMaskRaw = optString(pick(obj, 'optional_mask', 'optionalMask', 'OptionalMask'), 16, 'optional_mask');
  if (optionalMaskRaw && !safeOptionalMask.test(optionalMaskRaw)) throw new Error('Invalid optional_mask');

  const directorRaw = optString(pick(obj, 'director_mode', 'directorMode', 'DirectorMode'), 32, 'director_mode').toLowerCase();
  const directorMode = directorRaw || 'standard';
  if (!validDirectorModes.has(directorMode)) throw new Error('Invalid director_mode');

  const theaterPreset = normalizePresenceTheaterPreset(
    optString(pick(obj, 'theater_preset', 'theaterPreset', 'TheaterPreset'), 32, 'theater_preset'),
  );

  const enemyMaskRaw = optString(pick(obj, 'enemy_mask', 'enemyMask', 'EnemyMask'), 8, 'enemy_mask').toLowerCase();
  if (enemyMaskRaw && !validEnemyMasks.has(enemyMaskRaw)) throw new Error('Invalid enemy_mask');

  const statusRaw = optString(pick(obj, 'status', 'Status'), 16, 'status').toLowerCase();
  const status = statusRaw || 'lobby';
  if (!validPresenceStatuses.has(status)) throw new Error('Invalid status');

  return {
    presence_id: presenceId,
    player,
    platform: platform as 'windows' | 'linux',
    launcher_version: launcherVersion,
    mode,
    perf_tier: perfTier,
    match_hash: matchHashRaw.toLowerCase(),
    optional_mask: optionalMaskRaw.toLowerCase(),
    director_mode: directorMode as SquadPresenceInput['director_mode'],
    theater_preset: theaterPreset,
    enemy_mask: enemyMaskRaw,
    status: status as 'lobby' | 'playing',
  };
}

export function validate(v: unknown): Chunk {
  if (!object(v) || v.version !== 1 || !ID.test(String(v.deviceId)) || !ID.test(String(v.sessionId)) || !ID.test(String(v.chunkId)) ||
      typeof v.nickname !== 'string' || v.nickname.length > 40 || !Array.isArray(v.records) || !v.records.length || v.records.length > 2000) throw new Error('Invalid chunk');
  const records: RecordRow[] = v.records.map((r: unknown) => {
    if (!object(r) || typeof r.kind !== 'string' || !kinds.has(r.kind) || !date(r.utc) || !object(r.fields) || Object.keys(r.fields).length > 150) throw new Error('Invalid record');
    const fields: RecordRow['fields'] = {};
    for (const [k, value] of Object.entries(r.fields)) {
      if (!key.test(k) || k === '__proto__' || k === 'constructor') throw new Error('Invalid field');
      if (value !== null && typeof value !== 'boolean' && !(typeof value === 'number' && Number.isFinite(value)) && !(typeof value === 'string' && value.length <= 1024)) throw new Error('Invalid value');
      fields[k] = value as string | number | boolean | null;
    }
    return { kind: r.kind, utc: r.utc, fields };
  });
  return { version: 1, deviceId: String(v.deviceId), sessionId: String(v.sessionId), chunkId: String(v.chunkId), nickname: v.nickname, records };
}

export async function boundedBody(request: Request, maxBytes = MAX_BYTES): Promise<Uint8Array> {
  if (Number(request.headers.get('content-length')) > maxBytes) throw new Error('Too large');
  const encoding = request.headers.get('Content-Encoding');
  if (encoding && encoding !== 'gzip') throw new Error('Invalid encoding');
  const reader = (encoding === 'gzip' ? request.body?.pipeThrough(new DecompressionStream('gzip')) : request.body)?.getReader();
  if (!reader) throw new Error('Missing body');
  const chunks: Uint8Array[] = []; let length = 0;
  try {
    for (;;) {
      const next = await reader.read(); if (next.done) break;
      length += next.value.length;
      if (length > maxBytes) { await reader.cancel(); throw new Error('Too large'); }
      chunks.push(next.value);
    }
  } finally { reader.releaseLock(); }
  const result = new Uint8Array(length); let offset = 0;
  for (const chunk of chunks) { result.set(chunk, offset); offset += chunk.length; }
  return result;
}
