import { timingSafeEqual } from 'node:crypto';
import { boundedBody, type CrashReportInput, ID, type LauncherEventInput, MAX_SQUAD_BYTES, type SquadSessionInput, validate, validateCrash, validateLauncherEvent, validatePresence, validateSession } from './schema.ts';
import { dashboard } from './ui.ts';

export type Secrets = {
  ADMIN_TOKEN: string;
  ENROLLMENT_TOKEN: string;
  DISCORD_WEBHOOK_URL?: string;
  GITHUB_TOKEN?: string;
};
type Device = { id: string; token_hash: string; revoked: number };

const GITHUB_ISSUES_URL = 'https://api.github.com/repos/owendavidgoode/clonedivers/issues';
const GITHUB_ISSUE_URL_RE = /^https:\/\/github\.com\/owendavidgoode\/clonedivers\/issues\/\d+$/;
const DAILY_ISSUE_LIMIT = 5;
const DAILY_REPORT_LIMIT = 1000; // Per table, across all senders.
const HOURLY_DISCORD_LIMIT = 120;
// Each accepted session or crash reserves at most one webhook. Check the combined
// count inside the INSERT so concurrent requests cannot spend the same slot.
const DISCORD_BUDGET = `(? = 0 OR
  (SELECT COUNT(*) FROM squad_sessions WHERE received_utc >= ?) +
  (SELECT COUNT(*) FROM crash_reports WHERE received_utc >= ?) +
  (SELECT COUNT(*) FROM launcher_events WHERE received_utc >= ? AND outcome IN ('failed', 'blocked')) < ?)`;
const AUTO_ISSUE_CRASH_CLASSES = new Set(['OutOfVram', 'UnexpectedCrash']);
const ISSUE_RESERVATION_PREFIX = 'pending:';

const json = (v: unknown, status = 200): Response => Response.json(v, { status, headers: { 'Cache-Control': 'no-store', 'X-Content-Type-Options': 'nosniff' } });

async function hash(value: string | Uint8Array): Promise<string> {
  const bytes = typeof value === 'string' ? new TextEncoder().encode(value) : value;
  return [...new Uint8Array(await crypto.subtle.digest('SHA-256', bytes))].map(b => b.toString(16).padStart(2, '0')).join('');
}

async function matches(a: string, b: string | undefined): Promise<boolean> {
  if (!b || b.length < 32 || a.length > 256) return false;
  const x = new TextEncoder().encode(await hash(a)); const y = new TextEncoder().encode(await hash(b));
  return typeof crypto.subtle.timingSafeEqual === 'function' ? crypto.subtle.timingSafeEqual(x, y) : timingSafeEqual(x, y);
}

export function neutralizeGitHubIssueText(s: string): string {
  return s
    .replace(/@([a-zA-Z0-9_-]+)/g, '@\u200b$1')
    .replace(/\b(close[sd]?|fix(?:e[sd])?|resolve[sd]?)(?=\s*:?\s*(?:[a-zA-Z0-9_.-]+\/[a-zA-Z0-9_.-]+)?#\d+|\s*:?\s*https?:\/\/github\.com\/)/gi, '$1\u200b')
    .replace(/#(\d+)/g, '#\u200b$1');
}

export function formatSafeCodeCell(raw: string): string {
  const cleaned = neutralizeGitHubIssueText(raw)
    .replace(/[\r\n]+/g, ' ')
    .replace(/`+/g, "'")
    .replace(/\|/g, '/')
    .replace(/!\[/g, '! [')
    .trim();
  return cleaned ? `\`${cleaned}\`` : '—';
}

export function formatSafeCodeBlock(raw: string, maxChars = 4000): string {
  return neutralizeGitHubIssueText(raw)
    .replaceAll('`', "'")
    .replace(/~{3,}/g, '---')
    .slice(0, maxChars);
}

function fmtFpsPair(avg: number | null, low1: number | null): string {
  if (avg === null && low1 === null) return '—';
  return `${avg !== null ? avg.toFixed(1) : '—'} / ${low1 !== null ? low1.toFixed(1) : '—'} FPS`;
}

async function postDiscordWebhook(webhookUrl: string | undefined, embed: Record<string, unknown>): Promise<void> {
  if (!webhookUrl || !webhookUrl.startsWith('https://')) return;
  try {
    await fetch(webhookUrl, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ embeds: [embed], allowed_mentions: { parse: [] } }),
      signal: AbortSignal.timeout(4000),
    });
  } catch {
    console.warn(JSON.stringify({ event: 'discord-webhook-failed' }));
  }
}

async function createCrashGitHubIssue(githubToken: string, c: CrashReportInput, reportId: string, receivedUtc: string): Promise<string | null> {
  const modeTier = [c.mode, c.perf_tier].filter(Boolean).join(' · ');
  const gpuRam = [c.gpu, c.ram_gb !== null ? `${c.ram_gb} GB` : ''].filter(Boolean).join(' · ');
  const safeSummary = formatSafeCodeBlock(c.summary, 500);
  const bodyLines = [
    `### Automated Squad Crash Report (${formatSafeCodeCell(c.crash_class)})`,
    '',
    '| Field | Value |',
    '| --- | --- |',
    `| **Report ID** | \`${reportId}\` |`,
    `| **Received (UTC)** | \`${receivedUtc}\` |`,
    `| **Launcher Version** | ${formatSafeCodeCell(c.launcher_version)} |`,
    `| **Crash Class** | ${formatSafeCodeCell(c.crash_class)} |`,
    `| **Exit Code** | \`${c.exit_code}\` |`,
    `| **Match Hash** | ${c.match_hash ? formatSafeCodeCell(c.match_hash) : '—'} |`,
    '',
    '#### Environment',
    '```text',
    formatSafeCodeBlock(`Mode / Tier: ${modeTier || '—'}\nGPU / RAM: ${gpuRam || '—'}`),
    '```',
    '',
    '#### Summary',
    '```text',
    safeSummary,
    '```',
  ];
  bodyLines.push('', '_Deduplicated per `(crash_class, launcher_version)` over a 24h window by `clonedivers-telemetry`._');

  try {
    const resp = await fetch(GITHUB_ISSUES_URL, {
      method: 'POST',
      headers: {
        Authorization: `Bearer ${githubToken}`,
        Accept: 'application/vnd.github+json',
        'X-GitHub-Api-Version': '2022-11-28',
        'User-Agent': 'Clonedivers-Telemetry-Worker/1.0',
        'Content-Type': 'application/json',
      },
      body: JSON.stringify({
        title: `[Crash] ${c.crash_class} (${c.launcher_version})`,
        body: bodyLines.join('\n'),
        labels: ['crash-report'],
      }),
      signal: AbortSignal.timeout(4500),
    });
    if (!resp.ok) {
      console.warn(JSON.stringify({ event: 'github-issue-failed', status: resp.status }));
      return null;
    }
    const created: unknown = await resp.json();
    if (created && typeof created === 'object' && 'html_url' in created && typeof created.html_url === 'string' && GITHUB_ISSUE_URL_RE.test(created.html_url)) {
      return created.html_url;
    }
  } catch {
    console.warn(JSON.stringify({ event: 'github-issue-error' }));
  }
  return null;
}

function fmtDirectorLabel(dir: SquadSessionInput['director_mode']): string {
  switch (dir) {
    case 'campaign-arc': return 'Campaign Arc';
    case 'adaptive-frontline': return 'Adaptive Frontline';
    case 'behind-enemy-lines': return 'Behind Enemy Lines';
    default: return 'Standard';
  }
}

function resolveSessionTheme(s: SquadSessionInput): { title: string; color: number } {
  const m = s.mode.trim().toLowerCase();
  const hasOpMetrics = s.missions_started !== null || s.missions_completed !== null || s.squad_size !== null || s.director_mode !== 'standard';
  if (m === 'empire' || m === 'empiredivers') {
    return {
      title: `Imperial After-Action Report · ${s.launcher_version}`,
      color: s.exit_code === 0 ? 0xdc2626 : 0xf39c12,
    };
  }
  if (m === 'clonedivers' || m === 'clones' || m === 'clone' || m === 'commandos' || m === 'commando' || m === 'delta') {
    return {
      title: `Republic After-Action Report · ${s.launcher_version}`,
      color: s.exit_code === 0 ? 0x38bdf8 : 0xf39c12,
    };
  }
  if (hasOpMetrics && (m === 'regular' || m === 'vanilla' || m === 'helldivers')) {
    return {
      title: `SEAF After-Action Report · ${s.launcher_version}`,
      color: s.exit_code === 0 ? 0x2ecc71 : 0xf39c12,
    };
  }
  return {
    title: `Squad Session · ${s.launcher_version}`,
    color: s.exit_code === 0 ? 0x2ecc71 : 0xf39c12,
  };
}

function buildSessionEmbed(s: SquadSessionInput, receivedUtc: string): Record<string, unknown> {
  const fields = [
    { name: 'Player', value: formatSafeCodeCell(s.player), inline: true },
    { name: 'Mode / Tier', value: formatSafeCodeCell([s.mode, s.perf_tier].filter(Boolean).join(' · ')), inline: true },
    { name: 'Match Hash', value: formatSafeCodeCell(s.match_hash.slice(0, 12)), inline: true },
    { name: 'Avg / 1% Low', value: fmtFpsPair(s.avg_fps, s.low1_fps), inline: true },
    { name: 'Exit / Duration', value: `Exit ${s.exit_code}` + (s.duration_sec !== null ? ` (${Math.round(s.duration_sec / 60)}m)` : ''), inline: true },
    { name: 'GPU / RAM', value: formatSafeCodeCell([s.gpu, s.ram_gb !== null ? `${s.ram_gb} GB` : ''].filter(Boolean).join(' · ')), inline: true },
  ];
  if (s.director_mode !== 'standard' || s.missions_started !== null || s.squad_size !== null) {
    fields.push({ name: 'Battle Director', value: `\`${fmtDirectorLabel(s.director_mode)}\``, inline: true });
  }
  if (s.missions_started !== null || s.missions_completed !== null || s.squad_size !== null) {
    const opParts: string[] = [];
    if (s.missions_started !== null || s.missions_completed !== null) {
      opParts.push(`${s.missions_completed ?? 0}/${s.missions_started ?? s.missions_completed ?? 0} missions`);
    }
    if (s.squad_size !== null) {
      opParts.push(s.squad_size > 1 ? `${s.squad_size}-trooper squad` : 'solo');
    }
    fields.push({ name: 'Operation Tally', value: `\`${opParts.join(' · ')}\``, inline: true });
  }
  if (s.host_label) fields.push({ name: 'Host', value: formatSafeCodeCell(s.host_label), inline: true });
  if (s.flight_recorder_tag) fields.push({ name: 'Flight Recorder', value: formatSafeCodeCell(s.flight_recorder_tag), inline: false });
  const theme = resolveSessionTheme(s);
  return {
    title: theme.title,
    description: s.status_summary ? formatSafeCodeCell(s.status_summary) : undefined,
    color: theme.color,
    fields,
    timestamp: receivedUtc,
  };
}

function buildCrashEmbed(c: CrashReportInput, receivedUtc: string, issueUrl: string | null): Record<string, unknown> {
  const fields = [
    { name: 'Player', value: formatSafeCodeCell(c.player), inline: true },
    { name: 'Crash Class', value: `\`${c.crash_class}\` (exit ${c.exit_code})`, inline: true },
    { name: 'Mode / Tier', value: formatSafeCodeCell([c.mode, c.perf_tier].filter(Boolean).join(' · ')), inline: true },
    { name: 'Match Hash', value: formatSafeCodeCell(c.match_hash.slice(0, 12)), inline: true },
    { name: 'GPU / RAM', value: formatSafeCodeCell([c.gpu, c.ram_gb !== null ? `${c.ram_gb} GB` : ''].filter(Boolean).join(' · ')), inline: true },
  ];
  if (issueUrl) fields.push({ name: 'GitHub Issue', value: issueUrl, inline: true });
  const tailSnippet = c.log_tail ? `\n\`\`\`text\n${formatSafeCodeBlock(c.log_tail.slice(-600))}\n\`\`\`` : '';
  return {
    title: `Crash Report · ${c.crash_class} (${c.launcher_version})`,
    url: issueUrl || undefined,
    description: formatSafeCodeCell(c.summary) + tailSnippet,
    color: 0xe74c3c,
    fields,
    timestamp: receivedUtc,
  };
}

function buildLauncherEventEmbed(e: LauncherEventInput, receivedUtc: string): Record<string, unknown> {
  const fields = [
    { name: 'Player', value: formatSafeCodeCell(e.player), inline: true },
    { name: 'Platform', value: `\`${e.platform}\``, inline: true },
    { name: 'Operation', value: `\`${e.operation}\` · \`${e.outcome}\``, inline: true },
  ];
  if (e.error_class) fields.push({ name: 'Error Class', value: formatSafeCodeCell(e.error_class), inline: true });
  if (e.mode || e.perf_tier) fields.push({ name: 'Mode / Tier', value: formatSafeCodeCell([e.mode, e.perf_tier].filter(Boolean).join(' · ')), inline: true });
  if (e.duration_sec !== null) fields.push({ name: 'Duration', value: `${e.duration_sec}s`, inline: true });
  if (e.gpu || e.ram_gb !== null) fields.push({ name: 'GPU / RAM', value: formatSafeCodeCell([e.gpu, e.ram_gb !== null ? `${e.ram_gb} GB` : ''].filter(Boolean).join(' · ')), inline: true });
  return {
    title: `Launcher ${e.outcome === 'blocked' ? 'Blocked' : 'Error'} · ${e.operation} (${e.launcher_version})`,
    description: e.summary ? formatSafeCodeCell(e.summary) : undefined,
    color: e.outcome === 'blocked' ? 0xf39c12 : 0xe74c3c,
    fields,
    timestamp: receivedUtc,
  };
}

export default {
  async fetch(request, env): Promise<Response> {
    const path = new URL(request.url).pathname;
    const token = request.headers.get('Authorization')?.replace(/^Bearer /, '') ?? '';
    try {
      if ((request.method === 'POST' && !path.startsWith('/admin/')) || (request.method === 'GET' && path === '/squad/lobby')) {
        const identity = path === '/chunks' ? request.headers.get('X-Device-Id') ?? 'unknown' : request.headers.get('CF-Connecting-IP') ?? 'unknown';
        if (!(await env.INGEST_LIMIT.limit({ key: request.method + ':' + path + ':' + identity })).success) return json({ error: 'Try later' }, 429);
      }
      if (request.method === 'GET' && path === '/') return new Response(dashboard, { headers: {
        'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store',
        'Content-Security-Policy': "default-src 'none'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'",
        'X-Content-Type-Options': 'nosniff', 'Referrer-Policy': 'no-referrer'
      }});
      if (request.method === 'GET' && path === '/health') return json({ service: 'clonedivers-telemetry', version: 2 });
      if (request.method === 'GET' && path === '/squad/lobby') {
        const cutoff2h = new Date(Date.now() - 2 * 3600_000).toISOString();
        const squad = (await env.DB.prepare(`
          SELECT presence_id, player, mode, match_hash, optional_mask, director_mode,
                 theater_preset, enemy_mask, launcher_version, status, updated_utc
          FROM squad_presence
          WHERE updated_utc >= ?
          ORDER BY CASE WHEN status = 'playing' THEN 0 ELSE 1 END, updated_utc DESC
          LIMIT 32
        `).bind(cutoff2h).all()).results;
        return json({ squad });
      }
      if (path.startsWith('/admin/')) {
        if (!await matches(token, env.ADMIN_TOKEN)) return json({ error: 'Unauthorized' }, 401);
        if (request.method === 'GET' && path === '/admin/squad') {
          const nowMs = Date.now();
          const cutoff2h = new Date(nowMs - 2 * 3600_000).toISOString();
          const cutoff30d = new Date(nowMs - 30 * 86400_000).toISOString();
          const lobby = (await env.DB.prepare(`
            SELECT presence_id, player, platform, launcher_version, mode, perf_tier, match_hash,
                   optional_mask, director_mode, theater_preset, enemy_mask, status, updated_utc
            FROM squad_presence
            WHERE updated_utc >= ?
            ORDER BY CASE WHEN status = 'playing' THEN 0 ELSE 1 END, updated_utc DESC
            LIMIT 32
          `).bind(cutoff2h).all()).results;
          const pacing_cohorts = (await env.DB.prepare(`
            WITH cohorts AS (
              SELECT
                CASE WHEN TRIM(s.mode) = '' THEN 'unknown' ELSE LOWER(TRIM(s.mode)) END AS mode,
                CASE WHEN TRIM(s.perf_tier) = '' THEN 'unknown' ELSE LOWER(TRIM(s.perf_tier)) END AS perf_tier,
                CASE WHEN TRIM(s.director_mode) = '' THEN 'standard' ELSE LOWER(TRIM(s.director_mode)) END AS director_mode,
                COUNT(*) AS session_count,
                ROUND(AVG(s.avg_fps), 1) AS avg_fps_mean,
                ROUND(AVG(s.low1_fps), 1) AS low1_fps_mean,
                SUM(CASE WHEN s.low1_fps IS NOT NULL AND s.avg_fps IS NOT NULL AND s.avg_fps > 0
                          AND s.low1_fps < 22.0 AND (s.low1_fps / s.avg_fps) < 0.40 THEN 1 ELSE 0 END) AS severe_stutter_count
              FROM squad_sessions s
              WHERE s.received_utc >= ?
                AND s.duration_sec IS NOT NULL
                AND s.duration_sec >= 120
              GROUP BY
                CASE WHEN TRIM(s.mode) = '' THEN 'unknown' ELSE LOWER(TRIM(s.mode)) END,
                CASE WHEN TRIM(s.perf_tier) = '' THEN 'unknown' ELSE LOWER(TRIM(s.perf_tier)) END,
                CASE WHEN TRIM(s.director_mode) = '' THEN 'standard' ELSE LOWER(TRIM(s.director_mode)) END
            ),
            vram_raw AS (
              SELECT
                CASE WHEN TRIM(cr.mode) = '' THEN 'unknown' ELSE LOWER(TRIM(cr.mode)) END AS mode,
                CASE WHEN TRIM(cr.perf_tier) = '' THEN 'unknown' ELSE LOWER(TRIM(cr.perf_tier)) END AS perf_tier,
                LOWER(TRIM(cr.player)) AS player_norm,
                cr.received_utc AS received_utc
              FROM crash_reports cr
              WHERE cr.received_utc >= ?
                AND cr.crash_class = 'OutOfVram'
            ),
            vram_attributed AS (
              SELECT
                vr.mode,
                vr.perf_tier,
                COALESCE(
                  (SELECT CASE WHEN TRIM(s2.director_mode) = '' THEN 'standard' ELSE LOWER(TRIM(s2.director_mode)) END
                   FROM squad_sessions s2
                   WHERE LOWER(TRIM(s2.player)) = vr.player_norm
                     AND (CASE WHEN TRIM(s2.mode) = '' THEN 'unknown' ELSE LOWER(TRIM(s2.mode)) END) = vr.mode
                     AND (CASE WHEN TRIM(s2.perf_tier) = '' THEN 'unknown' ELSE LOWER(TRIM(s2.perf_tier)) END) = vr.perf_tier
                     AND s2.received_utc <= vr.received_utc
                   ORDER BY s2.received_utc DESC, s2.id DESC
                   LIMIT 1),
                  (SELECT CASE WHEN TRIM(p2.director_mode) = '' THEN 'standard' ELSE LOWER(TRIM(p2.director_mode)) END
                   FROM squad_presence p2
                   WHERE LOWER(TRIM(p2.player)) = vr.player_norm
                     AND (CASE WHEN TRIM(p2.mode) = '' THEN 'unknown' ELSE LOWER(TRIM(p2.mode)) END) = vr.mode
                     AND (CASE WHEN TRIM(p2.perf_tier) = '' THEN 'unknown' ELSE LOWER(TRIM(p2.perf_tier)) END) = vr.perf_tier
                     AND p2.updated_utc <= vr.received_utc
                   ORDER BY p2.updated_utc DESC, p2.presence_id DESC
                   LIMIT 1),
                  (SELECT c2.director_mode
                   FROM cohorts c2
                   WHERE c2.mode = vr.mode
                     AND c2.perf_tier = vr.perf_tier
                   ORDER BY c2.session_count DESC, c2.director_mode ASC
                   LIMIT 1),
                  'standard'
                ) AS director_mode
              FROM vram_raw vr
            ),
            combined_cohorts AS (
              SELECT
                c.mode,
                c.perf_tier,
                c.director_mode,
                c.session_count,
                c.avg_fps_mean,
                c.low1_fps_mean,
                c.severe_stutter_count,
                (SELECT COUNT(*) FROM vram_attributed va
                 WHERE va.mode = c.mode AND va.perf_tier = c.perf_tier AND va.director_mode = c.director_mode) AS vram_crash_count
              FROM cohorts c
              UNION ALL
              SELECT
                va.mode,
                va.perf_tier,
                va.director_mode,
                0 AS session_count,
                NULL AS avg_fps_mean,
                NULL AS low1_fps_mean,
                0 AS severe_stutter_count,
                COUNT(*) AS vram_crash_count
              FROM vram_attributed va
              WHERE NOT EXISTS (
                SELECT 1 FROM cohorts c0
                WHERE c0.mode = va.mode AND c0.perf_tier = va.perf_tier AND c0.director_mode = va.director_mode
              )
              GROUP BY va.mode, va.perf_tier, va.director_mode
            ),
            ranked_cohorts AS (
              SELECT
                mode,
                perf_tier,
                director_mode,
                session_count,
                avg_fps_mean,
                low1_fps_mean,
                severe_stutter_count,
                vram_crash_count,
                ROW_NUMBER() OVER (
                  ORDER BY
                    CASE WHEN vram_crash_count > 0 THEN 0 ELSE 1 END ASC,
                    session_count DESC,
                    vram_crash_count DESC,
                    mode ASC,
                    perf_tier ASC,
                    director_mode ASC
                ) AS rn
              FROM combined_cohorts
            ),
            overflow_check AS (
              SELECT COUNT(*) AS has_crash_overflow
              FROM ranked_cohorts
              WHERE rn > 50 AND vram_crash_count > 0
            ),
            paged_cohorts AS (
              SELECT
                rc.mode,
                rc.perf_tier,
                rc.director_mode,
                rc.session_count,
                rc.avg_fps_mean,
                rc.low1_fps_mean,
                rc.severe_stutter_count,
                rc.vram_crash_count,
                0 AS is_overflow
              FROM ranked_cohorts rc, overflow_check oc
              WHERE rc.rn <= (CASE WHEN oc.has_crash_overflow > 0 THEN 49 ELSE 50 END)
              UNION ALL
              SELECT
                'other' AS mode,
                'other' AS perf_tier,
                'other' AS director_mode,
                SUM(rc.session_count) AS session_count,
                NULL AS avg_fps_mean,
                NULL AS low1_fps_mean,
                SUM(rc.severe_stutter_count) AS severe_stutter_count,
                SUM(rc.vram_crash_count) AS vram_crash_count,
                1 AS is_overflow
              FROM ranked_cohorts rc, overflow_check oc
              WHERE oc.has_crash_overflow > 0
                AND rc.rn > 49
              HAVING COUNT(*) > 0
            )
            SELECT
              mode,
              perf_tier,
              director_mode,
              session_count,
              avg_fps_mean,
              low1_fps_mean,
              severe_stutter_count,
              vram_crash_count
            FROM paged_cohorts
            ORDER BY is_overflow ASC, session_count DESC, vram_crash_count DESC, mode ASC, perf_tier ASC, director_mode ASC
          `).bind(cutoff30d, cutoff30d).all()).results;
          const sessions = (await env.DB.prepare(`
            SELECT id, received_utc, player, host_label, launcher_version, match_hash,
                   mode, perf_tier, gpu, ram_gb, duration_sec, exit_code, avg_fps, low1_fps, status_summary,
                   director_mode, missions_started, missions_completed, squad_size, flight_recorder_tag
            FROM (
              SELECT *, ROW_NUMBER() OVER (PARTITION BY player ORDER BY received_utc DESC, id DESC) AS rn
              FROM squad_sessions
            )
            WHERE rn = 1
            ORDER BY received_utc DESC
            LIMIT 100
          `).all()).results;
          const recent_abnormal_sessions = (await env.DB.prepare(`
            SELECT id, received_utc, player, host_label, launcher_version, match_hash,
                   mode, perf_tier, gpu, ram_gb, duration_sec, exit_code, avg_fps, low1_fps, status_summary,
                   director_mode, missions_started, missions_completed, squad_size, flight_recorder_tag
            FROM squad_sessions
            WHERE flight_recorder_tag != '' OR exit_code != 0
            ORDER BY received_utc DESC, id DESC
            LIMIT 40
          `).all()).results;
          const crashes = (await env.DB.prepare(`
            SELECT id, received_utc, player, launcher_version, match_hash, mode, perf_tier,
                   gpu, ram_gb, exit_code, crash_class, summary, log_tail,
                   CASE WHEN github_issue_url LIKE 'https://%' THEN github_issue_url ELSE NULL END AS github_issue_url
            FROM crash_reports
            ORDER BY received_utc DESC, id DESC
            LIMIT 25
          `).all()).results;
          const launcher_events = (await env.DB.prepare(`
            SELECT id, received_utc, player, platform, launcher_version, operation, outcome,
                   error_class, summary, match_hash, mode, perf_tier, gpu, ram_gb, duration_sec
            FROM launcher_events
            ORDER BY received_utc DESC, id DESC
            LIMIT 50
          `).all()).results;
          return json({ lobby, pacing_cohorts, sessions, recent_abnormal_sessions, crashes, launcher_events });
        }
        if (request.method === 'GET' && path === '/admin/sessions') return json((await env.DB.prepare(`SELECT c.device_id,d.nickname,c.session_id,MIN(c.first_utc) AS start,MAX(c.last_utc) AS end,SUM(c.records) AS records,SUM(c.bytes) AS bytes,COUNT(*) AS chunks FROM chunks c JOIN devices d ON c.device_id=d.id GROUP BY c.device_id,c.session_id ORDER BY start DESC LIMIT 100`).all()).results);
        if (request.method === 'GET' && path.startsWith('/admin/session/')) {
          const session = path.slice('/admin/session/'.length); if (!ID.test(session)) return json({ error: 'Invalid session' }, 400);
          return json((await env.DB.prepare('SELECT id,first_utc,last_utc,records,bytes FROM chunks WHERE session_id=? ORDER BY first_utc LIMIT 5000').bind(session).all()).results);
        }
        if (request.method === 'GET' && path.startsWith('/admin/chunk/')) {
          const id = path.slice('/admin/chunk/'.length); if (!ID.test(id)) return json({ error: 'Invalid chunk' }, 400);
          const row = await env.DB.prepare('SELECT object_key FROM chunks WHERE id=?').bind(id).first<{object_key: string}>();
          const obj = row ? await env.REPORTS.get(row.object_key) : null;
          return obj ? new Response(obj.body, { encodeBody: 'manual', headers: { 'Content-Type': 'application/json', 'Content-Encoding': 'gzip', 'Cache-Control': 'no-store' } }) : json({ error: 'Not found' }, 404);
        }
        if (request.method === 'POST' && path.startsWith('/admin/revoke/')) {
          const id = path.slice('/admin/revoke/'.length); if (!ID.test(id)) return json({ error: 'Invalid device' }, 400);
          await env.DB.prepare('UPDATE devices SET revoked=1 WHERE id=?').bind(id).run(); return json({ ok: true });
        }
        return json({ error: 'Not found' }, 404);
      }
      if (request.method === 'POST' && path === '/presence') {
        const p = validatePresence(JSON.parse(new TextDecoder().decode(await boundedBody(request, MAX_SQUAD_BYTES))));
        const now = Date.now();
        const updatedUtc = new Date(now).toISOString();
        const cutoff24h = new Date(now - 24 * 3600_000).toISOString();
        const upserted = await env.DB.prepare(`
          INSERT INTO squad_presence(
            presence_id, player, updated_utc, platform, launcher_version, mode, perf_tier,
            match_hash, optional_mask, director_mode, theater_preset, enemy_mask, status
          )
          SELECT ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?
          WHERE EXISTS (SELECT 1 FROM squad_presence WHERE presence_id = ?)
             OR (SELECT COUNT(*) FROM squad_presence WHERE updated_utc >= ?) < ?
          ON CONFLICT(presence_id) DO UPDATE SET
            player = excluded.player,
            updated_utc = excluded.updated_utc,
            platform = excluded.platform,
            launcher_version = excluded.launcher_version,
            mode = excluded.mode,
            perf_tier = excluded.perf_tier,
            match_hash = excluded.match_hash,
            optional_mask = excluded.optional_mask,
            director_mode = excluded.director_mode,
            theater_preset = excluded.theater_preset,
            enemy_mask = excluded.enemy_mask,
            status = excluded.status
        `).bind(
          p.presence_id, p.player, updatedUtc, p.platform, p.launcher_version, p.mode, p.perf_tier,
          p.match_hash, p.optional_mask, p.director_mode, p.theater_preset, p.enemy_mask, p.status,
          p.presence_id, cutoff24h, DAILY_REPORT_LIMIT
        ).run();
        if (!upserted.meta.changes) return json({ error: 'Try later' }, 429);
        return json({ ok: true, updated_utc: updatedUtc });
      }
      if (request.method === 'POST' && path === '/session') {
        const s = validateSession(JSON.parse(new TextDecoder().decode(await boundedBody(request, MAX_SQUAD_BYTES))));
        const id = crypto.randomUUID().replaceAll('-', '');
        const now = Date.now();
        const receivedUtc = new Date(now).toISOString();
        const cutoff24h = new Date(now - 24 * 3600_000).toISOString();
        const cutoff1h = new Date(now - 3600_000).toISOString();
        const inserted = await env.DB.prepare(`
          INSERT INTO squad_sessions(
            id,received_utc,player,host_label,launcher_version,match_hash,mode,perf_tier,gpu,ram_gb,
            duration_sec,exit_code,avg_fps,low1_fps,status_summary,
            director_mode,missions_started,missions_completed,squad_size,flight_recorder_tag
          )
          SELECT ?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?
          WHERE (SELECT COUNT(*) FROM squad_sessions WHERE received_utc >= ?) < ? AND ${DISCORD_BUDGET}
        `).bind(
          id, receivedUtc, s.player, s.host_label, s.launcher_version, s.match_hash,
          s.mode, s.perf_tier, s.gpu, s.ram_gb, s.duration_sec, s.exit_code, s.avg_fps, s.low1_fps, s.status_summary,
          s.director_mode, s.missions_started, s.missions_completed, s.squad_size, s.flight_recorder_tag,
          cutoff24h, DAILY_REPORT_LIMIT, env.DISCORD_WEBHOOK_URL ? 1 : 0, cutoff1h, cutoff1h, cutoff1h, HOURLY_DISCORD_LIMIT
        ).run();
        if (!inserted.meta.changes) return json({ error: 'Try later' }, 429);
        await postDiscordWebhook(env.DISCORD_WEBHOOK_URL, buildSessionEmbed(s, receivedUtc));
        return json({ ok: true, id });
      }
      if (request.method === 'POST' && path === '/launcher') {
        const ev = validateLauncherEvent(JSON.parse(new TextDecoder().decode(await boundedBody(request, MAX_SQUAD_BYTES))));
        const id = crypto.randomUUID().replaceAll('-', '');
        const now = Date.now();
        const receivedUtc = new Date(now).toISOString();
        const cutoff24h = new Date(now - 24 * 3600_000).toISOString();
        const cutoff1h = new Date(now - 3600_000).toISOString();
        const notifyDiscord = Boolean(env.DISCORD_WEBHOOK_URL) && (ev.outcome === 'failed' || ev.outcome === 'blocked');
        const inserted = await env.DB.prepare(`
          INSERT INTO launcher_events(id,received_utc,player,platform,launcher_version,operation,outcome,error_class,summary,match_hash,mode,perf_tier,gpu,ram_gb,duration_sec)
          SELECT ?,?,?,?,?,?,?,?,?,?,?,?,?,?,?
          WHERE (SELECT COUNT(*) FROM launcher_events WHERE received_utc >= ?) < ? AND ${DISCORD_BUDGET}
        `).bind(
          id, receivedUtc, ev.player, ev.platform, ev.launcher_version, ev.operation, ev.outcome,
          ev.error_class, ev.summary, ev.match_hash, ev.mode, ev.perf_tier, ev.gpu, ev.ram_gb, ev.duration_sec,
          cutoff24h, DAILY_REPORT_LIMIT, notifyDiscord ? 1 : 0, cutoff1h, cutoff1h, cutoff1h, HOURLY_DISCORD_LIMIT
        ).run();
        if (!inserted.meta.changes) return json({ error: 'Try later' }, 429);
        if (notifyDiscord) await postDiscordWebhook(env.DISCORD_WEBHOOK_URL, buildLauncherEventEmbed(ev, receivedUtc));
        return json({ ok: true, id });
      }
      if (request.method === 'POST' && path === '/crash') {
        const c = validateCrash(JSON.parse(new TextDecoder().decode(await boundedBody(request, MAX_SQUAD_BYTES))));
        const id = crypto.randomUUID().replaceAll('-', '');
        const now = Date.now();
        const receivedUtc = new Date(now).toISOString();
        const cutoff24h = new Date(now - 24 * 3600_000).toISOString();
        const cutoff1h = new Date(now - 3600_000).toISOString();
        const githubToken = env.GITHUB_TOKEN?.trim() ?? '';
        const eligibleForIssue = Boolean(githubToken) && AUTO_ISSUE_CRASH_CLASSES.has(c.crash_class);
        const reservationToken = `${ISSUE_RESERVATION_PREFIX}${id}`;

        // Reserve against the global rolling daily limit as well as suppressing duplicates.
        const inserted = await env.DB.prepare(`
          INSERT INTO crash_reports(
            id, received_utc, player, launcher_version, match_hash, mode, perf_tier,
            gpu, ram_gb, exit_code, crash_class, summary, log_tail, github_issue_url
          )
          SELECT
            ?, ?, ?, ?, ?, ?, ?,
            ?, ?, ?, ?, ?, ?,
            CASE
              WHEN ? = 1
                AND NOT EXISTS (
                  SELECT 1 FROM crash_reports
                  WHERE crash_class = ?
                    AND launcher_version = ?
                    AND received_utc >= ?
                    AND github_issue_url IS NOT NULL
                )
                AND (
                  SELECT COUNT(DISTINCT github_issue_url) FROM crash_reports
                  WHERE received_utc >= ?
                    AND github_issue_url IS NOT NULL
                ) < ?
              THEN ?
              ELSE (
                SELECT github_issue_url FROM crash_reports
                WHERE crash_class = ?
                  AND launcher_version = ?
                  AND received_utc >= ?
                  AND github_issue_url LIKE 'https://%'
                ORDER BY received_utc DESC
                LIMIT 1
              )
            END
          WHERE (SELECT COUNT(*) FROM crash_reports WHERE received_utc >= ?) < ? AND ${DISCORD_BUDGET}
        `).bind(
          id, receivedUtc, c.player, c.launcher_version, c.match_hash, c.mode, c.perf_tier,
          c.gpu, c.ram_gb, c.exit_code, c.crash_class, c.summary, c.log_tail,
          eligibleForIssue ? 1 : 0,
          c.crash_class, c.launcher_version, cutoff24h,
          cutoff24h, DAILY_ISSUE_LIMIT,
          reservationToken,
          c.crash_class, c.launcher_version, cutoff24h,
          cutoff24h, DAILY_REPORT_LIMIT, env.DISCORD_WEBHOOK_URL ? 1 : 0, cutoff1h, cutoff1h, cutoff1h, HOURLY_DISCORD_LIMIT
        ).run();
        if (!inserted.meta.changes) return json({ error: 'Try later' }, 429);

        const state = await env.DB.prepare(`
          SELECT
            github_issue_url,
            EXISTS (
              SELECT 1 FROM crash_reports
              WHERE crash_class = ?
                AND launcher_version = ?
                AND received_utc >= ?
                AND id <> ?
                AND (
                  received_utc < ?
                  OR (received_utc = ? AND rowid < (SELECT rowid FROM crash_reports WHERE id = ?))
                )
            ) AS had_prior
          FROM crash_reports
          WHERE id = ?
        `).bind(
          c.crash_class, c.launcher_version, cutoff24h, id,
          receivedUtc, receivedUtc, id,
          id
        ).first<{ github_issue_url: string | null; had_prior: number }>();

        const deduplicated = Boolean(state?.had_prior);
        let githubIssueUrl: string | null = null;

        if (state?.github_issue_url === reservationToken) {
          try {
            githubIssueUrl = await createCrashGitHubIssue(githubToken, c, id, receivedUtc);
          } finally {
            if (githubIssueUrl) {
              await env.DB.prepare(
                'UPDATE crash_reports SET github_issue_url = ? WHERE id = ? OR (crash_class = ? AND launcher_version = ? AND received_utc >= ? AND github_issue_url IS NULL)'
              ).bind(githubIssueUrl, id, c.crash_class, c.launcher_version, cutoff24h).run();
            } else {
              await env.DB.prepare(
                'UPDATE crash_reports SET github_issue_url = NULL WHERE id = ?'
              ).bind(id).run();
            }
          }
        } else if (state?.github_issue_url && GITHUB_ISSUE_URL_RE.test(state.github_issue_url)) {
          githubIssueUrl = state.github_issue_url;
        }

        await postDiscordWebhook(env.DISCORD_WEBHOOK_URL, buildCrashEmbed(c, receivedUtc, githubIssueUrl));
        return json({ ok: true, id, githubIssueUrl, deduplicated });
      }
      if (request.method === 'POST' && path === '/enroll') {
        if (!await matches(token, env.ENROLLMENT_TOKEN)) return json({ error: 'Invalid invitation' }, 401);
        const v: unknown = JSON.parse(new TextDecoder().decode(await boundedBody(request)));
        if (!v || typeof v !== 'object' || !('nickname' in v) || typeof v.nickname !== 'string' || !v.nickname.trim() || v.nickname.length > 40) return json({ error: 'Nickname required' }, 400);
        const id = crypto.randomUUID().replaceAll('-', ''); const key = crypto.randomUUID().replaceAll('-', '') + crypto.randomUUID().replaceAll('-', '');
        const result = await env.DB.prepare('INSERT INTO devices(id,token_hash,nickname,created_utc) SELECT ?,?,?,? WHERE (SELECT COUNT(*) FROM devices)<100').bind(id, await hash(key), v.nickname.trim(), new Date().toISOString()).run();
        if (!result.meta.changes) return json({ error: 'Enrollment limit reached' }, 429);
        return json({ deviceId: id, token: key });
      }
      if (request.method === 'POST' && path === '/chunks') {
        const id = request.headers.get('X-Device-Id') ?? '';
        if (!ID.test(id)) return json({ error: 'Unauthorized' }, 401);
        const device = await env.DB.prepare('SELECT id,token_hash,revoked FROM devices WHERE id=?').bind(id).first<Device>();
        if (!device || device.revoked || !await matches(await hash(token), device.token_hash)) return json({ error: 'Unauthorized' }, 401);
        const bytes = await boundedBody(request);
        const chunk = validate(JSON.parse(new TextDecoder().decode(bytes)));
        if (chunk.deviceId !== id) return json({ error: 'Wrong device' }, 403);
        const canonical = JSON.stringify(chunk); const digest = await hash(canonical);
        const prior = await env.DB.prepare('SELECT device_id,sha256 FROM chunks WHERE id=?').bind(chunk.chunkId).first<{device_id:string;sha256:string}>();
        if (prior) return prior.device_id === id && prior.sha256 === digest ? json({ ok: true, id: chunk.chunkId }) : json({ error: 'Conflicting chunk' }, 409);
        const today = new Date().toISOString().slice(0, 10);
        const quota = await env.DB.prepare(`UPDATE devices SET quota_bytes=CASE WHEN quota_day=? THEN quota_bytes+? ELSE ? END,quota_day=?,nickname=? WHERE id=? AND (quota_day<>? OR quota_bytes+?<=4294967296)`).bind(today, bytes.length, bytes.length, today, chunk.nickname, id, today, bytes.length).run();
        if (!quota.meta.changes) return json({ error: 'Daily upload quota' }, 429);
        // Content-addressed suffix prevents concurrent conflicting retries from replacing an acknowledged object.
        const objectKey = `${id}/${chunk.sessionId}/${chunk.chunkId}-${digest}.json.gz`;
        const compressed = new Blob([canonical]).stream().pipeThrough(new CompressionStream('gzip'));
        await env.REPORTS.put(objectKey, await new Response(compressed).arrayBuffer(), { httpMetadata: { contentType: 'application/json', contentEncoding: 'gzip' } });
        const times = chunk.records.map(r => r.utc).sort();
        await env.DB.prepare('INSERT OR IGNORE INTO chunks VALUES(?,?,?,?,?,?,?,?,?,?)').bind(chunk.chunkId, id, chunk.sessionId, new Date().toISOString(), times[0], times.at(-1), chunk.records.length, bytes.length, digest, objectKey).run();
        const saved = await env.DB.prepare('SELECT sha256 FROM chunks WHERE id=?').bind(chunk.chunkId).first<{sha256:string}>();
        return saved?.sha256 === digest ? json({ ok: true, id: chunk.chunkId }) : json({ error: 'Conflicting chunk' }, 409);
      }
      return json({ error: 'Not found' }, 404);
    } catch (e) {
      if (e instanceof SyntaxError || (e instanceof Error && /Invalid|Too large|Missing body/.test(e.message))) return json({ error: 'Invalid or oversized report' }, 400);
      console.error(JSON.stringify({ event: 'request-failed', path: ['/chunks', '/enroll', '/session', '/crash', '/launcher', '/presence', '/squad/lobby'].includes(path) ? path : 'other' }));
      return json({ error: 'Service unavailable' }, 503);
    }
  },
  async scheduled(_controller, env): Promise<void> {
    const cutoff = new Date(Date.now() - 90 * 86400000).toISOString();
    for (let batch = 0; batch < 5; batch++) {
      const rows = (await env.DB.prepare('SELECT id,object_key FROM chunks WHERE received_utc<? ORDER BY received_utc LIMIT 500').bind(cutoff).all<{id:string;object_key:string}>()).results;
      if (!rows.length) break;
      await env.REPORTS.delete(rows.map(r => r.object_key));
      // Delete only the selected rows after object deletion; never remove a concurrent fresh upload.
      await env.DB.prepare('DELETE FROM chunks WHERE id IN (SELECT value FROM json_each(?))').bind(JSON.stringify(rows.map(r => r.id))).run();
    }
    await env.DB.prepare('DELETE FROM squad_sessions WHERE received_utc<?').bind(cutoff).run();
    await env.DB.prepare('DELETE FROM crash_reports WHERE received_utc<?').bind(cutoff).run();
    await env.DB.prepare('DELETE FROM launcher_events WHERE received_utc<?').bind(cutoff).run();
    await env.DB.prepare('DELETE FROM squad_presence WHERE updated_utc<?').bind(cutoff).run();
  }
} satisfies ExportedHandler<Env & Secrets>;
