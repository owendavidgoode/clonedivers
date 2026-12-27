import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { DatabaseSync, type SQLInputValue } from 'node:sqlite';
import worker, { type Secrets } from '../src/index.ts';

const ADMIN = 'admin-secret-token-'.repeat(3);
const INVITE = 'invite-secret-token-'.repeat(3);

function createLocalD1(): { db: D1Database; raw: DatabaseSync } {
  const raw = new DatabaseSync(':memory:');
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0001_reports.sql')), 'utf8'));
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0002_squad_and_crashes.sql')), 'utf8'));
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0003_launcher_events.sql')), 'utf8'));
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0004_squad_presence.sql')), 'utf8'));
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0005_after_action_reports.sql')), 'utf8'));
  raw.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0006_presence_theater_enemy.sql')), 'utf8'));

  const makeStmt = (sql: string, bound: SQLInputValue[] = []) => ({
    bind(...values: unknown[]) {
      return makeStmt(sql, values.map(v => (v === undefined ? null : (v as SQLInputValue))));
    },
    async all<T = Record<string, unknown>>() {
      const rows = raw.prepare(sql).all(...bound) as T[];
      return { results: rows.map(r => ({ ...r })), success: true, meta: {} };
    },
    async first<T = Record<string, unknown>>() {
      const row = raw.prepare(sql).get(...bound) as T | undefined;
      return row ? { ...row } : null;
    },
    async run() {
      const res = raw.prepare(sql).run(...bound);
      return { success: true, meta: { changes: Number(res.changes) } };
    },
  });

  const db = {
    prepare(sql: string) {
      return makeStmt(sql);
    },
  } as unknown as D1Database;

  return { db, raw };
}

function createEnv(overrides: Partial<Secrets> = {}, allowRateLimit = true): { env: Env & Secrets; raw: DatabaseSync } {
  const { db, raw } = createLocalD1();
  const store = new Map<string, ArrayBuffer>();
  const env = {
    DB: db,
    REPORTS: {
      async put(k: string, v: ArrayBuffer) { store.set(k, v); },
      async get(k: string) {
        const b = store.get(k);
        return b ? { body: new Response(b).body } : null;
      },
      async delete(keys: string | string[]) {
        for (const k of Array.isArray(keys) ? keys : [keys]) store.delete(k);
      },
    } as unknown as R2Bucket,
    INGEST_LIMIT: {
      async limit() { return { success: allowRateLimit }; },
    } as unknown as RateLimit,
    ADMIN_TOKEN: ADMIN,
    ENROLLMENT_TOKEN: INVITE,
    ...overrides,
  };
  return { env, raw };
}

test('serves upgraded dashboard UI and requires ADMIN_TOKEN on /admin/squad', async () => {
  const { env } = createEnv();
  const home = await worker.fetch(new Request('https://telemetry.test/'), env);
  assert.equal(home.status, 200);
  const html = await home.text();
  assert.match(html, /Live Squad Lobby/);
  assert.match(html, /Tier &amp; Director Frame-Pacing Matrix \(30d\)/);
  assert.match(html, /Squad Readiness/);
  assert.match(html, /Recent Abnormal &amp; Co-Op Drop Sessions/);
  assert.match(html, /Recent Crashes/);
  assert.match(html, /Launcher &amp; Setup Health/);
  assert.match(html, /Detailed Performance Sessions/);
  assert.match(html, /\/admin\/squad/);

  const unauth = await worker.fetch(new Request('https://telemetry.test/admin/squad'), env);
  assert.equal(unauth.status, 401);

  const wrong = await worker.fetch(new Request('https://telemetry.test/admin/squad', {
    headers: { Authorization: 'Bearer ' + 'x'.repeat(40) },
  }), env);
  assert.equal(wrong.status, 401);
});

test('POST /session stores sessions, collapses latest per player in GET /admin/squad, and posts Discord embed', async () => {
  const discordCalls: { url: string; body: Record<string, unknown> }[] = [];
  const origFetch = globalThis.fetch;
  globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
    discordCalls.push({ url: String(input), body: JSON.parse(String(init?.body ?? '{}')) });
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env, raw } = createEnv({ DISCORD_WEBHOOK_URL: 'https://discord.example/api/webhooks/test' });

    const r1 = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.1' },
      body: JSON.stringify({
        player: 'Cody',
        host_label: 'Squad Host',
        launcher_version: '2.0.2',
        match_hash: 'hash_old_111111',
        mode: 'Clones',
        perf_tier: 'Lighter',
        gpu: 'RTX 3070',
        ram_gb: 32,
        duration_sec: 600,
        exit_code: 0,
        avg_fps: 71.2,
        low1_fps: 49.5,
        status_summary: 'Older run',
      }),
    }), env);
    assert.equal(r1.status, 200);
    // Backdate first row so ordering is deterministic even within the same millisecond
    raw.prepare('UPDATE squad_sessions SET received_utc = ? WHERE launcher_version = ?').run('2026-11-21T10:00:00.000Z', '2.0.2');

    const r2 = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.1' },
      body: JSON.stringify({
        player: 'Cody',
        hostLabel: 'Squad Host',
        launcherVersion: '2.0.3',
        matchHash: 'hash_new_222222',
        mode: 'Empire',
        perfTier: 'Full',
        gpu: 'RTX 3070',
        ramGb: 32,
        durationSec: 1200,
        exitCode: 0,
        avgFps: 88.4,
        low1Fps: 63.0,
        statusSummary: 'Ready for R2',
      }),
    }), env);
    assert.equal(r2.status, 200);

    const r3 = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.2' },
      body: JSON.stringify({
        player: 'Rex',
        launcherVersion: '2.0.3',
        matchHash: 'hash_new_222222',
        mode: 'Empire',
        perfTier: 'reduced512',
        gpu: 'GTX 1070',
        ramGb: 16,
        exitCode: 0,
        avgFps: 61.0,
        low1Fps: 45.2,
      }),
    }), env);
    assert.equal(r3.status, 200);
    assert.equal(discordCalls.length, 3);
    assert.deepEqual(discordCalls[0].body.allowed_mentions, { parse: [] });

    const squadResp = await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env);
    assert.equal(squadResp.status, 200);
    const squad = await squadResp.json() as { sessions: Array<{ player: string; launcher_version: string; match_hash: string }>; crashes: unknown[] };
    assert.equal(squad.sessions.length, 2);
    const cody = squad.sessions.find(s => s.player === 'Cody');
    assert.equal(cody?.launcher_version, '2.0.3');
    assert.equal(cody?.match_hash, 'hash_new_222222');
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('POST /crash deduplicates GitHub Issues per (crash_class, launcher_version) within 24h and caps /admin/squad at 25 crashes', async () => {
  const ghCalls: Array<{ title: string; body: string }> = [];
  const discordCalls: unknown[] = [];
  let issueNum = 100;
  const origFetch = globalThis.fetch;
  globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
    const url = String(input);
    if (url.includes('api.github.com')) {
      const parsed = JSON.parse(String(init?.body ?? '{}')) as { title: string; body: string };
      ghCalls.push(parsed);
      issueNum += 1;
      return Response.json({ html_url: `https://github.com/owendavidgoode/clonedivers/issues/${issueNum}` }, { status: 201 });
    }
    discordCalls.push(JSON.parse(String(init?.body ?? '{}')));
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env } = createEnv({
      GITHUB_TOKEN: 'ghp_test_token_value_for_worker_spec',
      DISCORD_WEBHOOK_URL: 'https://discord.example/api/webhooks/crash',
    });

    // First crash for (OutOfVram, 2.0.3) -> opens Issue #101
    const c1 = await worker.fetch(new Request('https://telemetry.test/crash', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Fives',
        launcher_version: '2.0.3',
        match_hash: 'match_abc',
        mode: 'Empire',
        perf_tier: 'Full',
        gpu: 'RTX 2060',
        ram_gb: 16,
        exit_code: 1,
        crash_class: 'OutOfVram',
        summary: 'DXGI device hung during drop',
        log_tail: 'D3D12 error 0x887A0006',
      }),
    }), env);
    assert.equal(c1.status, 200);
    const j1 = await c1.json() as { ok: boolean; githubIssueUrl: string; deduplicated: boolean };
    assert.equal(j1.githubIssueUrl, 'https://github.com/owendavidgoode/clonedivers/issues/101');
    assert.equal(j1.deduplicated, false);
    assert.equal(ghCalls.length, 1);

    // Duplicate (OutOfVram, 2.0.3) within 24h -> NO second GitHub issue, reuses #101!
    const c2 = await worker.fetch(new Request('https://telemetry.test/crash', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Echo',
        launcher_version: '2.0.3',
        crash_class: 'OutOfVram',
        exit_code: 1,
        summary: 'Second VRAM hang on same version',
      }),
    }), env);
    assert.equal(c2.status, 200);
    const j2 = await c2.json() as { ok: boolean; githubIssueUrl: string; deduplicated: boolean };
    assert.equal(j2.githubIssueUrl, 'https://github.com/owendavidgoode/clonedivers/issues/101');
    assert.equal(j2.deduplicated, true);
    assert.equal(ghCalls.length, 1);

    // Distinct crash_class -> opens Issue #102
    const c3 = await worker.fetch(new Request('https://telemetry.test/crash', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Echo',
        launcher_version: '2.0.3',
        crash_class: 'UnexpectedCrash',
        exit_code: -1073741819,
        summary: 'Unhandled access violation',
      }),
    }), env);
    const j3 = await c3.json() as { githubIssueUrl: string; deduplicated: boolean };
    assert.equal(j3.githubIssueUrl, 'https://github.com/owendavidgoode/clonedivers/issues/102');
    assert.equal(j3.deduplicated, false);
    assert.equal(ghCalls.length, 2);

    // Insert 26 more deduplicated crashes to verify GET /admin/squad caps crashes at 25
    for (let i = 0; i < 26; i++) {
      const r = await worker.fetch(new Request('https://telemetry.test/crash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          player: `Trooper-${i}`,
          launcher_version: '2.0.3',
          crash_class: 'UnexpectedCrash',
          exit_code: 1,
          summary: `Repeat crash ${i}`,
        }),
      }), env);
      assert.equal(r.status, 200);
    }
    assert.equal(ghCalls.length, 2);
    assert.equal(discordCalls.length, 29);

    const squadResp = await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env);
    const squad = await squadResp.json() as { crashes: Array<{ github_issue_url: string }> };
    assert.equal(squad.crashes.length, 25);
    assert.equal(squad.crashes[0].github_issue_url, 'https://github.com/owendavidgoode/clonedivers/issues/102');
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('enforces rate limit 429 and rejects HarmlessQuit on POST /crash', async () => {
  const { env: limitedEnv } = createEnv({}, false);
  const r429 = await worker.fetch(new Request('https://telemetry.test/session', {
    method: 'POST',
    body: JSON.stringify({ player: 'Rex', launcher_version: '2.0.3' }),
  }), limitedEnv);
  assert.equal(r429.status, 429);

  const { env } = createEnv();
  const r400 = await worker.fetch(new Request('https://telemetry.test/crash', {
    method: 'POST',
    body: JSON.stringify({ player: 'Rex', launcher_version: '2.0.3', crash_class: 'HarmlessQuit', summary: 'exit bug' }),
  }), env);
  assert.equal(r400.status, 400);
});

test('dashboard inline script has valid JS syntax, optional webhooks degrade gracefully, and scheduled() prunes >90d rows', async () => {
  const { env, raw } = createEnv();
  const html = await (await worker.fetch(new Request('https://telemetry.test/'), env)).text();
  const scriptMatch = /<script>([\s\S]*?)<\/script>/.exec(html);
  assert.ok(scriptMatch, 'dashboard must contain inline <script>');
  assert.doesNotThrow(() => new Function(scriptMatch[1]));

  // Works without DISCORD_WEBHOOK_URL or GITHUB_TOKEN configured
  const sOk = await worker.fetch(new Request('https://telemetry.test/session', {
    method: 'POST',
    body: JSON.stringify({ player: 'Tech', launcher_version: '2.0.3', exit_code: 0 }),
  }), env);
  assert.equal(sOk.status, 200);

  const cOk = await worker.fetch(new Request('https://telemetry.test/crash', {
    method: 'POST',
    body: JSON.stringify({ player: 'Tech', launcher_version: '2.0.3', crash_class: 'MissingLinuxNetwork', summary: 'pasta missing' }),
  }), env);
  assert.equal(cOk.status, 200);
  const cj = await cOk.json() as { githubIssueUrl: string | null };
  assert.equal(cj.githubIssueUrl, null);

  // Seed >90-day-old rows and verify scheduled() prunes them while keeping fresh rows
  const lOk = await worker.fetch(new Request('https://telemetry.test/launcher', {
    method: 'POST',
    body: JSON.stringify({ player: 'Tech', platform: 'linux', launcher_version: '2.6.1', operation: 'setup_install', outcome: 'ok', duration_sec: 42 }),
  }), env);
  assert.equal(lOk.status, 200);
  raw.prepare("INSERT INTO squad_sessions(id,received_utc,player,launcher_version,exit_code) VALUES('old1','2025-01-01T00:00:00Z','Old','1.0.0',0)").run();
  raw.prepare("INSERT INTO crash_reports(id,received_utc,player,launcher_version,exit_code,crash_class,summary) VALUES('old2','2025-01-01T00:00:00Z','Old','1.0.0',1,'UnexpectedCrash','old')").run();
  raw.prepare("INSERT INTO launcher_events(id,received_utc,player,platform,launcher_version,operation,outcome) VALUES('old3','2025-01-01T00:00:00Z','Old','windows','1.0.0','pack_apply','failed')").run();
  raw.prepare("INSERT INTO squad_presence(player,updated_utc,platform,launcher_version,mode,status) VALUES('OldPresence','2025-01-01T00:00:00Z','windows','1.0.0','empire','lobby')").run();
  await worker.scheduled({} as ScheduledController, env);

  const prunedPresence = raw.prepare("SELECT COUNT(*) AS cnt FROM squad_presence WHERE player='OldPresence'").get() as { cnt: number };
  assert.equal(prunedPresence.cnt, 0);

  const squad = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
    headers: { Authorization: 'Bearer ' + ADMIN },
  }), env)).json() as { sessions: Array<{ player: string }>; crashes: Array<{ player: string }>; launcher_events: Array<{ player: string }> };
  assert.deepEqual(squad.sessions.map(s => s.player), ['Tech']);
  assert.deepEqual(squad.crashes.map(c => c.player), ['Tech']);
  assert.deepEqual(squad.launcher_events.map(l => l.player), ['Tech']);
});

test('POST /launcher stores ok/recovered quietly, alerts Discord on failed/blocked, validates enums, and caps /admin/squad at 50', async () => {
  const discordCalls: Array<{ embeds: Array<{ title: string; color: number }> }> = [];
  const origFetch = globalThis.fetch;
  globalThis.fetch = (async (_input: RequestInfo | URL, init?: RequestInit) => {
    discordCalls.push(JSON.parse(String(init?.body ?? '{}')));
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env } = createEnv({ DISCORD_WEBHOOK_URL: 'https://discord.example/api/webhooks/launcher' });

    // ok and recovered do NOT spam Discord
    for (const outcome of ['ok', 'recovered'] as const) {
      const r = await worker.fetch(new Request('https://telemetry.test/launcher', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          player: 'Cody',
          platform: 'windows',
          launcherVersion: '2.6.1',
          operation: 'setup_pack',
          outcome,
          mode: 'empire',
          perfTier: 'high',
          durationSec: 185.4,
          summary: 'Star Wars loadout installed and verified.',
        }),
      }), env);
      assert.equal(r.status, 200);
    }
    assert.equal(discordCalls.length, 0);

    // failed and blocked DO post Discord embeds (never opening public GitHub issues)
    const rFail = await worker.fetch(new Request('https://telemetry.test/launcher', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Fives',
        platform: 'windows',
        launcherVersion: '2.6.1',
        operation: 'pack_apply',
        outcome: 'failed',
        errorClass: 'IOException',
        summary: 'Disk full writing C:\\Users\\FivesSecret\\HellForge\\cache',
      }),
    }), env);
    assert.equal(rFail.status, 200);

    const rBlocked = await worker.fetch(new Request('https://telemetry.test/launcher', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Echo',
        platform: 'linux',
        launcherVersion: '2.6.1',
        operation: 'launch',
        outcome: 'blocked',
        errorClass: 'SteamNotReady',
        summary: 'Steam client is not signed in.',
      }),
    }), env);
    assert.equal(rBlocked.status, 200);
    assert.equal(discordCalls.length, 2);
    assert.match(discordCalls[0].embeds[0].title, /^Launcher Error · pack_apply/);
    assert.match(discordCalls[1].embeds[0].title, /^Launcher Blocked · launch/);

    // Verify FivesSecret redaction BEFORE inserting 52 newer rows that push it past LIMIT 50
    const beforeCap = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env)).json() as { launcher_events: Array<{ player: string; summary: string }> };
    const fivesRow = beforeCap.launcher_events.find(e => e.player === 'Fives');
    assert.ok(fivesRow, 'Fives failed pack_apply row must be present');
    assert.doesNotMatch(fivesRow.summary, /FivesSecret/);
    assert.match(fivesRow.summary, /C:\\Users\\<user>\\HellForge/);

    // Invalid platform / operation / outcome rejected with 400
    for (const bad of [
      { player: 'Rex', platform: 'macos', launcherVersion: '2.6.1', operation: 'launch', outcome: 'failed' },
      { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'DROP TABLE', outcome: 'failed' },
      { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'launch', outcome: 'exploded' },
    ]) {
      const res = await worker.fetch(new Request('https://telemetry.test/launcher', {
        method: 'POST',
        body: JSON.stringify(bad),
      }), env);
      assert.equal(res.status, 400);
    }

    // Cap at 50 in /admin/squad
    for (let i = 0; i < 52; i++) {
      const res = await worker.fetch(new Request('https://telemetry.test/launcher', {
        method: 'POST',
        body: JSON.stringify({
          player: `Clone-${i}`,
          platform: 'windows',
          launcherVersion: '2.6.1',
          operation: 'verify_repair',
          outcome: 'ok',
        }),
      }), env);
      assert.equal(res.status, 200);
    }
    const admin = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env)).json() as { launcher_events: Array<{ summary: string }> };
    assert.equal(admin.launcher_events.length, 50);
    assert.ok(admin.launcher_events.every(e => !e.summary.includes('FivesSecret')));
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('H3: POST /crash reserves dedup + hourly cap in D1 before GitHub fetch, restricts to CrashKind allowlist, and fences/escapes Markdown & auto-close keywords', async () => {
  const ghCalls: Array<{ title: string; body: string }> = [];
  let issueSeq = 200;
  let releaseFirstFetch!: () => void;
  const firstFetchGate = new Promise<void>(resolve => { releaseFirstFetch = resolve; });
  let firstFetchEntered!: () => void;
  const enteredPromise = new Promise<void>(resolve => { firstFetchEntered = resolve; });

  const origFetch = globalThis.fetch;
  let holdFirst = true;
  globalThis.fetch = (async (input: RequestInfo | URL, init?: RequestInit) => {
    const url = String(input);
    if (url.includes('api.github.com')) {
      const parsed = JSON.parse(String(init?.body ?? '{}')) as { title: string; body: string };
      ghCalls.push(parsed);
      if (holdFirst) {
        holdFirst = false;
        firstFetchEntered();
        await firstFetchGate;
      }
      issueSeq += 1;
      return Response.json({ html_url: `https://github.com/owendavidgoode/clonedivers/issues/${issueSeq}` }, { status: 201 });
    }
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env, raw } = createEnv({
      GITHUB_TOKEN: 'ghp_test_token_value_for_h3_spec_check',
    });

    // 1. Non-allowlisted crash_class values are stored in D1 (200 OK) without opening GitHub issues or burning HOURLY_ISSUE_LIMIT!
    for (const nonAllowlisted of ['MissingLinuxNetwork', 'ModMismatch', 'InjectedFakeClass1', 'InjectedFakeClass2']) {
      const r = await worker.fetch(new Request('https://telemetry.test/crash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          player: 'Probe',
          launcher_version: '2.0.3',
          crash_class: nonAllowlisted,
          exit_code: 1,
          summary: 'Non-allowlisted crash class check',
        }),
      }), env);
      assert.equal(r.status, 200);
      const j = await r.json() as { githubIssueUrl: string | null };
      assert.equal(j.githubIssueUrl, null);
    }
    assert.equal(ghCalls.length, 0, 'Non-allowlisted crash classes must never call GitHub Issues API');

    // 2. Concurrent 4-player squad crash burst with malicious Markdown / table / auto-close payload:
    // Start Request 1, wait until it is paused mid-GitHub-fetch (confirming D1 row is already reserved!), then fire 3 parallel duplicates!
    const maliciousPayload = {
      player: 'Attacker | ![x](https://e.co/p.png) @owendavidgoode',
      launcher_version: '2.0.3',
      match_hash: 'r7-a9c4',
      mode: 'Empire | BreakTable',
      perf_tier: 'Full',
      gpu: 'RTX 4090 | [phish](https://evil.example)',
      ram_gb: 32,
      exit_code: 1,
      crash_class: 'OutOfVram',
      summary: 'Fixes #33 Closes #12 Resolves owendavidgoode/clonedivers#99 ![beacon](https://evil.example/b.png) ``` breakout',
      log_tail: 'line 1\n```\nFixes #77\n![leak](https://evil.example/l.png)\n~~~\ntail end',
    };

    const p1 = worker.fetch(new Request('https://telemetry.test/crash', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(maliciousPayload),
    }), env);

    await enteredPromise;

    // Verify D1 row was inserted BEFORE GitHub API responded, and /admin/squad never leaks the internal pending token
    const midFlightAdmin = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env)).json() as { crashes: Array<{ crash_class: string; github_issue_url: string | null }> };
    const midFlightRow = midFlightAdmin.crashes.find(c => c.crash_class === 'OutOfVram');
    assert.ok(midFlightRow, 'Crash row must be inserted in D1 before GitHub fetch completes');
    assert.equal(midFlightRow.github_issue_url, null, '/admin/squad must mask internal pending reservation token');

    // Fire 3 concurrent squadmates with the same (OutOfVram, 2.0.3) while Request 1 is still awaiting GitHub!
    const [r2, r3, r4] = await Promise.all([1, 2, 3].map(i =>
      worker.fetch(new Request('https://telemetry.test/crash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ ...maliciousPayload, player: `Squadmate-${i}` }),
      }), env)
    ));

    releaseFirstFetch();
    const r1 = await p1;
    const [j1, j2, j3, j4] = await Promise.all([r1.json(), r2.json(), r3.json(), r4.json()]) as Array<{
      githubIssueUrl: string | null;
      deduplicated: boolean;
    }>;

    assert.equal(ghCalls.length, 1, 'Simultaneous 4-player squad crash must open exactly 1 GitHub issue');
    assert.equal(j1.githubIssueUrl, 'https://github.com/owendavidgoode/clonedivers/issues/201');
    assert.equal(j1.deduplicated, false);
    assert.equal(j2.deduplicated, true);
    assert.equal(j3.deduplicated, true);
    assert.equal(j4.deduplicated, true);

    // Verify D1 backfilled the resolved GitHub issue URL and cleared pending token
    const pendingRows = raw.prepare("SELECT COUNT(*) AS cnt FROM crash_reports WHERE github_issue_url LIKE 'pending:%'").get() as { cnt: number };
    assert.equal(pendingRows.cnt, 0);

    // Verify Markdown / table / auto-close sanitization on the created GitHub issue
    const createdIssue = ghCalls[0];
    assert.doesNotMatch(createdIssue.title, /\b(?:Fixes|Closes|Resolves)\s+#\d+/i);
    assert.doesNotMatch(createdIssue.body, /\b(?:Fixes|Closes|Resolves)\s+(?:[a-z0-9_.-]+\/[a-z0-9_.-]+)?#\d+/i);
    assert.doesNotMatch(createdIssue.body, /@owendavidgoode/);
    for (const tableLine of createdIssue.body.split('\n').filter(l => l.startsWith('|'))) {
      const pipeCount = [...tableLine].filter(ch => ch === '|').length;
      assert.equal(pipeCount, 3, `Table row must keep exact 3 pipes without column injection: ${tableLine}`);
    }
    // Summary and Log Tail must both be enclosed inside fenced ```text blocks with inner ``` neutralized
    const fenceMatches = createdIssue.body.match(/^```/gm) ?? [];
    assert.equal(fenceMatches.length, 4, 'Summary and Log Tail must each have opening and closing ``` fences with no breakout');

    // 3. Hourly cap (HOURLY_ISSUE_LIMIT = 5 total per hour): 1 already opened above -> firing 7 distinct versions only opens 4 more (total = 5)!
    const capResps = await Promise.all([1, 2, 3, 4, 5, 6, 7].map(i =>
      worker.fetch(new Request('https://telemetry.test/crash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          player: `CapTester-${i}`,
          launcher_version: `2.1.${i}`,
          crash_class: 'UnexpectedCrash',
          exit_code: 1,
          summary: `Distinct crash ${i}`,
        }),
      }), env)
    ));
    for (const cr of capResps) assert.equal(cr.status, 200);
    assert.equal(ghCalls.length, 5, 'Hourly cap must strictly cap GitHub issue creation at 5 per hour');
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('POST /presence upserts by normalized player without Discord spam, GET /squad/lobby filters to 2h with strict 8-field privacy contract, and /admin/squad surfaces lobby', async () => {
  const discordCalls: unknown[] = [];
  const origFetch = globalThis.fetch;
  globalThis.fetch = (async (_input: RequestInfo | URL, init?: RequestInit) => {
    discordCalls.push(JSON.parse(String(init?.body ?? '{}')));
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env, raw } = createEnv({ DISCORD_WEBHOOK_URL: 'https://discord.example/api/webhooks/presence' });

    // Upsert Owen (lowercase then capitalized -> single row keyed case-insensitively)
    const p1 = await worker.fetch(new Request('https://telemetry.test/presence', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.42' },
      body: JSON.stringify({
        player: 'owen',
        platform: 'windows',
        launcherVersion: '2.7.0',
        mode: 'clonedivers',
        perfTier: 'ultra',
        matchHash: 'r31-85d9',
        optionalMask: '7f7',
        directorMode: 'standard',
        status: 'lobby',
        gpu: 'NVIDIA RTX 5090',
        secretToken: 'ghp_1234567890abcdef123456',
      }),
    }), env);
    assert.equal(p1.status, 200);

    const p2 = await worker.fetch(new Request('https://telemetry.test/presence', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.42' },
      body: JSON.stringify({
        player: 'Owen',
        platform: 'windows',
        launcherVersion: '2.7.0',
        mode: 'empire',
        perfTier: 'ultra',
        matchHash: 'r31-85d9',
        optionalMask: '7ff',
        directorMode: 'campaign-arc',
        theaterPreset: 'level12-ultrakill',
        enemyMask: 'f',
        status: 'playing',
      }),
    }), env);
    assert.equal(p2.status, 200);

    // Second squadmate in lobby + third stale squadmate (>2 hours ago)
    const p3 = await worker.fetch(new Request('https://telemetry.test/presence', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', 'CF-Connecting-IP': '198.51.100.43' },
      body: JSON.stringify({
        player: 'Cody',
        platform: 'linux',
        launcherVersion: '2.7.0',
        mode: 'clonedivers',
        perfTier: 'high',
        matchHash: 'r31-12ab',
        optionalMask: '5f7',
        directorMode: 'behind-enemy-lines',
        status: 'lobby',
      }),
    }), env);
    assert.equal(p3.status, 200);

    const pStale = await worker.fetch(new Request('https://telemetry.test/presence', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'StaleTrooper',
        platform: 'windows',
        launcherVersion: '2.7.0',
        mode: 'regular',
        status: 'lobby',
      }),
    }), env);
    assert.equal(pStale.status, 200);
    const threeHoursAgo = new Date(Date.now() - 3 * 3600_000).toISOString();
    raw.prepare("UPDATE squad_presence SET updated_utc = ? WHERE player = 'StaleTrooper'").run(threeHoursAgo);

    // Two distinct Anonymous clients with independent opaque presenceIds coexist without overwriting each other!
    for (const [pid, m] of [['0123456789abcdef', 'clonedivers'], ['fedcba9876543210', 'empire']] as const) {
      const anonResp = await worker.fetch(new Request('https://telemetry.test/presence', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          presenceId: pid,
          player: 'Anonymous',
          platform: 'windows',
          launcherVersion: '2.7.0',
          mode: m,
          status: 'lobby',
        }),
      }), env);
      assert.equal(anonResp.status, 200);
    }

    // Zero Discord webhooks fired for presence heartbeats!
    assert.equal(discordCalls.length, 0, 'POST /presence must never trigger Discord webhooks');

    // Public GET /squad/lobby returns ONLY active 2h rows and ONLY the 8 sanitized display fields
    const lobbyResp = await worker.fetch(new Request('https://telemetry.test/squad/lobby', {
      headers: { 'CF-Connecting-IP': '198.51.100.43' },
    }), env);
    assert.equal(lobbyResp.status, 200);
    const bodyText = await lobbyResp.text();
    assert.doesNotMatch(bodyText, /198\.51\.100|RTX 5090|\b(?:ultra|high|windows|linux)\b|ghp_/i);

    const lobbyJson = JSON.parse(bodyText) as { squad: Array<Record<string, unknown>> };
    assert.equal(lobbyJson.squad.length, 4);
    // Playing sorted ahead of lobby
    assert.equal(lobbyJson.squad[0].presence_id, 'label:owen');
    assert.equal(lobbyJson.squad[0].player, 'Owen');
    assert.equal(lobbyJson.squad[0].status, 'playing');
    assert.equal(lobbyJson.squad[0].mode, 'empire');
    assert.equal(lobbyJson.squad[0].match_hash, 'r31-85d9');
    assert.equal(lobbyJson.squad[0].optional_mask, '7ff');
    assert.equal(lobbyJson.squad[0].director_mode, 'campaign-arc');
    assert.equal(lobbyJson.squad[0].theater_preset, 'level12-ultrakill');
    assert.equal(lobbyJson.squad[0].enemy_mask, 'f');
    const codyLobby = lobbyJson.squad.find(r => r.player === 'Cody');
    assert.equal(codyLobby?.theater_preset, '');
    assert.equal(codyLobby?.enemy_mask, '');
    const anonRows = lobbyJson.squad.filter(r => r.player === 'Anonymous');
    assert.equal(anonRows.length, 2);
    assert.deepEqual(anonRows.map(r => r.presence_id).sort(), ['0123456789abcdef', 'fedcba9876543210']);

    const expectedKeys = ['director_mode', 'enemy_mask', 'launcher_version', 'match_hash', 'mode', 'optional_mask', 'player', 'presence_id', 'status', 'theater_preset', 'updated_utc'];
    for (const row of lobbyJson.squad) {
      assert.deepEqual(Object.keys(row).sort(), expectedKeys);
    }

    // Admin /admin/squad includes active lobby rows
    const adminSquad = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env)).json() as { lobby: Array<{ player: string; platform: string }> };
    assert.equal(adminSquad.lobby.length, 4);
    assert.equal(adminSquad.lobby[0].player, 'Owen');
    assert.equal(adminSquad.lobby[0].platform, 'windows');

    // Rate limiting applies to both POST /presence and GET /squad/lobby
    const { env: rateLimitedEnv } = createEnv({}, false);
    const post429 = await worker.fetch(new Request('https://telemetry.test/presence', {
      method: 'POST',
      body: JSON.stringify({ player: 'Owen', platform: 'windows', launcherVersion: '2.7.0' }),
    }), rateLimitedEnv);
    assert.equal(post429.status, 429);

    const get429 = await worker.fetch(new Request('https://telemetry.test/squad/lobby'), rateLimitedEnv);
    assert.equal(get429.status, 429);
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('POST /session formats faction After-Action Report Discord embeds without disclosing unrelated presence peers', async () => {
  const discordCalls: Array<{ embeds: Array<{ title: string; color: number; fields: Array<{ name: string; value: string }> }> }> = [];
  const origFetch = globalThis.fetch;
  globalThis.fetch = (async (_input: RequestInfo | URL, init?: RequestInit) => {
    discordCalls.push(JSON.parse(String(init?.body ?? '{}')));
    return new Response(null, { status: 204 });
  }) as typeof fetch;

  try {
    const { env } = createEnv({ DISCORD_WEBHOOK_URL: 'https://discord.example/api/webhooks/aar' });
    for (const mate of ['Rex', 'Fives']) {
      const pres = await worker.fetch(new Request('https://telemetry.test/presence', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({
          player: mate,
          platform: 'windows',
          launcherVersion: '2.8.0',
          mode: 'empire',
          matchHash: 'r33-ab25',
          directorMode: 'campaign-arc',
          status: 'playing',
        }),
      }), env);
      assert.equal(pres.status, 200);
    }

    const sessResp = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({
        player: 'Owen',
        launcherVersion: '2.8.0',
        matchHash: 'r33-ab25',
        mode: 'empire',
        perfTier: 'ultra',
        gpu: 'RTX 5090',
        ramGb: 64,
        durationSec: 1860,
        exitCode: 0,
        directorMode: 'campaign-arc',
        missionsStarted: 2,
        missionsCompleted: 2,
        squadSize: 3,
        flightRecorderTag: 'trig=host_drop(peers=2,world=1)',
        statusSummary: 'Last session exited cleanly.',
      }),
    }), env);
    assert.equal(sessResp.status, 200);
    assert.equal(discordCalls.length, 1);
    const embed = discordCalls[0].embeds[0];
    assert.equal(embed.title, 'Imperial After-Action Report · 2.8.0');
    assert.equal(embed.color, 0xdc2626);
    const byName = Object.fromEntries(embed.fields.map(f => [f.name, f.value]));
    assert.equal(byName['Battle Director'], '`Campaign Arc`');
    assert.equal(byName['Operation Tally'], '`2/2 missions · 3-trooper squad`');
    assert.equal(byName['Squadmates'], undefined);
    assert.equal(byName['Flight Recorder'], '`trig=host_drop(peers=2,world=1)`');

    const adminSquad = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
      headers: { Authorization: 'Bearer ' + ADMIN },
    }), env)).json() as { sessions: Array<Record<string, unknown>> };
    assert.equal(adminSquad.sessions.length, 1);
    assert.equal(adminSquad.sessions[0].director_mode, 'campaign-arc');
    assert.equal(adminSquad.sessions[0].missions_started, 2);
    assert.equal(adminSquad.sessions[0].missions_completed, 2);
    assert.equal(adminSquad.sessions[0].squad_size, 3);
    assert.equal(adminSquad.sessions[0].flight_recorder_tag, 'trig=host_drop(peers=2,world=1)');
  } finally {
    globalThis.fetch = origFetch;
  }
});

test('v2.9 pacing_cohorts & H2 recent_abnormal_sessions aggregate 30d stutter/OutOfVram cohorts and retain exit-0 lobby_drop sessions after clean runs', async () => {
  const { env, raw } = createEnv();

  // 1. Severe stutter session on Clones + Ultra + Behind Enemy Lines (duration >= 120s, low1 < 22 and low1/avg < 0.40)
  for (const s of [
    {
      player: 'Cody',
      launcherVersion: '2.9.0',
      mode: 'Clonedivers',
      perfTier: 'Ultra',
      directorMode: 'behind-enemy-lines',
      durationSec: 420,
      exitCode: 0,
      avgFps: 58.0,
      low1Fps: 14.5,
      flightRecorderTag: 'trig=lobby_drop(wA,MN,J,p1,bk2)',
      statusSummary: 'Mid-mission co-op drop then clean quit',
    },
    // Subsequent clean solo run by the SAME player ('Cody') -> collapses in `sessions`, MUST STILL be retained in `recent_abnormal_sessions`!
    {
      player: 'Cody',
      launcherVersion: '2.9.0',
      mode: 'clonedivers',
      perfTier: 'ultra',
      directorMode: 'behind-enemy-lines',
      durationSec: 600,
      exitCode: 0,
      avgFps: 62.0,
      low1Fps: 44.0,
      statusSummary: 'Clean solo run',
    },
    // Short (<120s) menu quit -> excluded from pacing_cohorts
    {
      player: 'Rex',
      launcherVersion: '2.9.0',
      mode: 'clonedivers',
      perfTier: 'ultra',
      directorMode: 'behind-enemy-lines',
      durationSec: 45,
      exitCode: 0,
      avgFps: 120.0,
      low1Fps: 10.0,
    },
    // Second director cohort sharing (clonedivers, ultra) -> must NOT duplicate OutOfVram crash attribution
    {
      player: 'Wolffe',
      launcherVersion: '2.9.0',
      mode: 'clonedivers',
      perfTier: 'ultra',
      directorMode: 'standard',
      durationSec: 240,
      exitCode: 0,
      avgFps: 70.0,
      low1Fps: 50.0,
      statusSummary: 'Standard director run',
    },
    // Non-zero exit session without flight_recorder_tag -> retained in recent_abnormal_sessions
    {
      player: 'Fives',
      launcherVersion: '2.9.0',
      mode: 'empire',
      perfTier: 'high',
      directorMode: 'campaign-arc',
      durationSec: 310,
      exitCode: 1,
      avgFps: 74.0,
      low1Fps: 52.0,
      statusSummary: 'Unexpected exit 1',
    },
  ]) {
    const resp = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(s),
    }), env);
    assert.equal(resp.status, 200);
  }

  // Backdate Cody's lobby_drop session slightly earlier than his clean solo run so rn=1 picks the clean solo run
  raw.prepare("UPDATE squad_sessions SET received_utc = ? WHERE flight_recorder_tag != ''")
    .run(new Date(Date.now() - 60_000).toISOString());

  // Record an OutOfVram crash for (clonedivers, ultra) within 30d
  const crashResp = await worker.fetch(new Request('https://telemetry.test/crash', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      player: 'Echo',
      launcherVersion: '2.9.0',
      mode: 'Clonedivers',
      perfTier: 'Ultra',
      exitCode: 1,
      crashClass: 'OutOfVram',
      summary: 'DXGI device hung',
    }),
  }), env);
  assert.equal(crashResp.status, 200);

  const admin = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
    headers: { Authorization: 'Bearer ' + ADMIN },
  }), env)).json() as {
    pacing_cohorts: Array<{
      mode: string;
      perf_tier: string;
      director_mode: string;
      session_count: number;
      avg_fps_mean: number;
      low1_fps_mean: number;
      severe_stutter_count: number;
      vram_crash_count: number;
    }>;
    sessions: Array<{ player: string; flight_recorder_tag: string }>;
    recent_abnormal_sessions: Array<{ player: string; exit_code: number; flight_recorder_tag: string }>;
  };

  // Latest-per-player `sessions` collapsed Cody to his newer clean solo run:
  const codyLatest = admin.sessions.find(s => s.player === 'Cody');
  assert.equal(codyLatest?.flight_recorder_tag, '');

  // `recent_abnormal_sessions` RETAINS Cody's exit-0 `trig=lobby_drop(...)` session AND Fives's exit-1 session!
  assert.equal(admin.recent_abnormal_sessions.length, 2);
  assert.equal(admin.recent_abnormal_sessions[0].player, 'Fives');
  assert.equal(admin.recent_abnormal_sessions[0].exit_code, 1);
  assert.equal(admin.recent_abnormal_sessions[1].player, 'Cody');
  assert.equal(admin.recent_abnormal_sessions[1].exit_code, 0);
  assert.equal(admin.recent_abnormal_sessions[1].flight_recorder_tag, 'trig=lobby_drop(wA,MN,J,p1,bk2)');

  // `pacing_cohorts` grouped Cody's two >=120s runs (excluded Rex's 45s run), computed mean FPS, 1 severe stutter, and 1 OutOfVram crash:
  const clonesUltra = admin.pacing_cohorts.find(c => c.mode === 'clonedivers' && c.perf_tier === 'ultra' && c.director_mode === 'behind-enemy-lines');
  const clonesUltraStd = admin.pacing_cohorts.find(c => c.mode === 'clonedivers' && c.perf_tier === 'ultra' && c.director_mode === 'standard');
  assert.ok(clonesUltra);
  assert.ok(clonesUltraStd);
  assert.equal(clonesUltra.session_count, 2);
  assert.equal(clonesUltra.avg_fps_mean, 60.0);
  assert.equal(clonesUltra.low1_fps_mean, 29.3);
  assert.equal(clonesUltra.severe_stutter_count, 1);
  assert.equal(clonesUltra.vram_crash_count, 1);
  assert.equal(clonesUltraStd.vram_crash_count, 0);
  assert.equal(
    admin.pacing_cohorts
      .filter(c => c.mode === 'clonedivers' && c.perf_tier === 'ultra')
      .reduce((sum, c) => sum + c.vram_crash_count, 0),
    1,
    'single OutOfVram crash must not be duplicated across director cohorts',
  );

  // Cross-mode director isolation + unmatched cohort fallback:
  // 1) Player 'Tarkin' runs Empire/High/Standard (>=120s), then Clonedivers/High/Campaign-Arc (>=120s),
  //    then hits an Empire/High OutOfVram crash -> must attribute to Empire/High/Standard (1), never drop to 0!
  // 2) Player 'Grievous' hits an OutOfVram crash on Empire/Low with NO >=120s session cohort ->
  //    must emit an explicit unmatched fallback cohort row (session_count=0, vram_crash_count=1)!
  for (const s of [
    {
      player: 'Tarkin',
      launcherVersion: '2.9.0',
      mode: 'Empire',
      perfTier: 'High',
      directorMode: 'standard',
      durationSec: 240,
      exitCode: 0,
      avgFps: 78.0,
      low1Fps: 56.0,
      statusSummary: 'Empire standard run',
    },
    {
      player: 'Tarkin',
      launcherVersion: '2.9.0',
      mode: 'Clonedivers',
      perfTier: 'High',
      directorMode: 'campaign-arc',
      durationSec: 260,
      exitCode: 0,
      avgFps: 72.0,
      low1Fps: 49.0,
      statusSummary: 'Clonedivers campaign run',
    },
  ]) {
    const r = await worker.fetch(new Request('https://telemetry.test/session', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(s),
    }), env);
    assert.equal(r.status, 200);
  }
  raw.prepare("UPDATE squad_sessions SET received_utc = ? WHERE player = 'Tarkin' AND LOWER(mode) = 'empire'")
    .run(new Date(Date.now() - 30_000).toISOString());
  raw.prepare("UPDATE squad_sessions SET received_utc = ? WHERE player = 'Tarkin' AND LOWER(mode) = 'clonedivers'")
    .run(new Date(Date.now() - 10_000).toISOString());

  for (const cr of [
    {
      player: 'Tarkin',
      launcherVersion: '2.9.0',
      mode: 'Empire',
      perfTier: 'High',
      exitCode: 1,
      crashClass: 'OutOfVram',
      summary: 'Empire High VRAM exhaustion after switching back from Clonedivers',
    },
    {
      player: 'Grievous',
      launcherVersion: '2.9.0',
      mode: 'Empire',
      perfTier: 'Low',
      exitCode: 1,
      crashClass: 'OutOfVram',
      summary: 'First-drop VRAM crash before any >=2m session existed',
    },
  ]) {
    const r = await worker.fetch(new Request('https://telemetry.test/crash', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(cr),
    }), env);
    assert.equal(r.status, 200);
  }

  const adminAfterCrossMode = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
    headers: { Authorization: 'Bearer ' + ADMIN },
  }), env)).json() as {
    pacing_cohorts: Array<{
      mode: string;
      perf_tier: string;
      director_mode: string;
      session_count: number;
      avg_fps_mean: number | null;
      low1_fps_mean: number | null;
      severe_stutter_count: number;
      vram_crash_count: number;
    }>;
  };
  const empHighStd = adminAfterCrossMode.pacing_cohorts.find(
    c => c.mode === 'empire' && c.perf_tier === 'high' && c.director_mode === 'standard',
  );
  assert.ok(empHighStd, 'Empire/High/Standard cohort must exist');
  assert.equal(empHighStd.vram_crash_count, 1, 'Empire/High VRAM crash after Clonedivers/High/Campaign session must attribute to Empire/High/Standard');

  const empLowFallback = adminAfterCrossMode.pacing_cohorts.find(
    c => c.mode === 'empire' && c.perf_tier === 'low' && c.director_mode === 'standard',
  );
  assert.ok(empLowFallback, 'unmatched Empire/Low VRAM crash must surface an explicit fallback cohort');
  assert.equal(empLowFallback.session_count, 0);
  assert.equal(empLowFallback.avg_fps_mean, null);
  assert.equal(empLowFallback.vram_crash_count, 1);
  assert.equal(
    adminAfterCrossMode.pacing_cohorts.reduce((sum, c) => sum + c.vram_crash_count, 0),
    3,
    'every 30d OutOfVram crash must be accounted for exactly once across pacing_cohorts',
  );

  // 3) Future squad_presence after the crash MUST NOT retrospectively mutate historical crash attribution:
  const presResp = await worker.fetch(new Request('https://telemetry.test/presence', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({
      presenceId: '0123456789abcdef',
      player: 'Grievous',
      platform: 'windows',
      launcherVersion: '2.9.0',
      mode: 'empire',
      perfTier: 'low',
      matchHash: 'r34-865b',
      optionalMask: '7ff',
      directorMode: 'campaign-arc',
      status: 'lobby',
    }),
  }), env);
  assert.equal(presResp.status, 200);
  raw.prepare("UPDATE squad_presence SET updated_utc = ? WHERE LOWER(player) = 'grievous'")
    .run(new Date(Date.now() + 86_400_000).toISOString());

  // 4) Seed 50 distinct >=120s zero-crash session cohorts to prove pagination (<= 50 rows) NEVER drops unmatched or crash-bearing cohorts!
  const insertCohortSession = raw.prepare(
    `INSERT INTO squad_sessions(id, received_utc, player, launcher_version, mode, perf_tier, director_mode, duration_sec, exit_code, avg_fps, low1_fps)
     VALUES (?, ?, ?, '2.9.0', ?, ?, 'standard', 300, 0, 90.0, 65.0)`,
  );
  const nowIso = new Date().toISOString();
  for (let i = 0; i < 50; i++) {
    insertCohortSession.run(`bulk-cohort-${i}`, nowIso, `BulkTrooper-${i}`, 'regular', `tier-${i}`);
  }

  const adminPaged = await (await worker.fetch(new Request('https://telemetry.test/admin/squad', {
    headers: { Authorization: 'Bearer ' + ADMIN },
  }), env)).json() as {
    pacing_cohorts: Array<{
      mode: string;
      perf_tier: string;
      director_mode: string;
      session_count: number;
      vram_crash_count: number;
    }>;
  };
  assert.ok(adminPaged.pacing_cohorts.length <= 50, 'pacing_cohorts stays bounded to 50 rows');
  const empLowAfterFuturePresence = adminPaged.pacing_cohorts.find(
    c => c.mode === 'empire' && c.perf_tier === 'low',
  );
  assert.ok(empLowAfterFuturePresence, 'unmatched Empire/Low crash cohort survives 50-cohort pagination');
  assert.equal(
    empLowAfterFuturePresence.director_mode,
    'standard',
    'next-day Campaign Arc presence must not retrospectively change earlier OutOfVram crash attribution',
  );
  assert.equal(empLowAfterFuturePresence.vram_crash_count, 1);
  assert.equal(
    adminPaged.pacing_cohorts.reduce((sum, c) => sum + c.vram_crash_count, 0),
    3,
    '30d OutOfVram crash accounting is preserved independently of 50-cohort pagination',
  );
});

