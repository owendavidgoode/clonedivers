import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { DatabaseSync, type SQLInputValue } from 'node:sqlite';
import worker, { type Secrets } from '../src/index.ts';
import { sanitizeText, validateCrash, validateLauncherEvent, validateSession } from '../src/schema.ts';

const crash = { player: 'PrivatePlayer', launcherVersion: '2.6.0.1', crashClass: 'UnexpectedCrash', summary: 'Lost device' };

test('upload masks preserve native symbols, punctuation, comments and local archive names', () => {
  const symbols = 'Fatal: std::bad_alloc in stingray::RenderDevice::create_resource';
  for (const [input, expected] of [
    ['203.0.113.7. .198.51.100.2:443, 1.2.3.4.5', '<ip>. .<ip>:443, 1.2.3.4.5'],
    ['Foo::deadbeef ::bad_alloc 04:41:01 [::1]:90 error:2001:db8::1', 'Foo::deadbeef ::bad_alloc 04:41:01 [<ip>]:90 error:<ip>'],
    ['renderer::d3d::add() 玩家::飛行', 'renderer::d3d::add() 玩家::飛行'],
    ['[fe80::1a2b:3c4d:5e6f:7890%14]:60 fe80::1%wlan0 fe80::2%eth_0', '[<ip>]:60 <ip> <ip>'],
    ['file:///C:/Users/Canary User/AppData/log C://Users/Canary User/Game', '<url-redacted> C://Users/<user>/Game'],
    ['C:/Games/Helldivers 2/data//9ba626afa44a3aa3.patch_0 // shader //comment //cdn.example.org/private?token=x',
      'C:/Games/Helldivers 2/data//9ba626afa44a3aa3.patch_0 // shader //comment <url-redacted>'],
    ["cannot open //JONES-NAS/Backups/AlexJones/pack.zip or //fileserver:8443/private/Owen.zip?sig=Abc_123 or '/media/O'Connor Family/SteamLibrary/pack.zip'",
      "cannot open <url-redacted> or <url-redacted> or '/media/<user>/SteamLibrary/pack.zip'"],
    ['\\\\CanaryHost\\Users\\Canary User\\game /run/media/Canary Disk/game jane@example.org 12345678901234567',
      '<host>\\Users\\<user>\\game /run/media/<user>/game <email> <steam-id>'],
    ['x' + '\\'.repeat(30_000), 'x' + '\\'.repeat(30_000)],
  ]) assert.equal(sanitizeText(symbols + ' ' + input), symbols + ' ' + expected);
  const session = validateSession({ ...crash, player: 'Shadow::Wolf', hostLabel: 'Server::Alpha' });
  assert.equal(session.player, 'Shadow::Wolf');
  assert.equal(session.host_label, 'Server::Alpha');
});

test('crash ingestion masks diagnostic identifiers and keeps only the final 2048 characters', () => {
  const summary = '04:41:01 error 203.0.113.4:27015 [2001:db8::1] jane@example.org /run/media/My PrivateMount/Game';
  const input = validateCrash({ ...crash, summary, logTail: 'x'.repeat(17000) + '\n' + summary +
    '\n\\\\PrivateHost\\share /media/PrivateDisk/Game /home/PrivateUser/Game C:\\Users\\Private Windows\\game 12345678901234567 https://example.org/PrivatePath' });
  assert.equal(input.launcher_version, '2.6.0.1');
  assert.equal(input.summary, '04:41:01 error <ip>:27015 [<ip>] <email> /run/media/<user>/Game');
  assert.equal(input.log_tail.length, 2048);
  assert.doesNotMatch(input.log_tail, /Private|example.org|203\.0\.113|2001:db8|12345678901234567/);
  assert.ok(input.log_tail.endsWith('<url-redacted>'));
});

function fixture() {
  const db = new DatabaseSync(':memory:');
  db.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0002_squad_and_crashes.sql')), 'utf8'));
  db.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0003_launcher_events.sql')), 'utf8'));
  db.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0004_squad_presence.sql')), 'utf8'));
  db.exec(readFileSync(fileURLToPath(import.meta.resolve('../migrations/0005_after_action_reports.sql')), 'utf8'));
  const env = {
    DB: {
      prepare(sql: string) {
        const stmt = db.prepare(sql);
        return { bind: (...args: SQLInputValue[]) => ({
          run: () => ({ meta: stmt.run(...args) }),
          first: () => stmt.get(...args),
        }) };
      },
    },
    INGEST_LIMIT: { limit: () => ({ success: true }) },
    GITHUB_TOKEN: 'fixture',
    DISCORD_WEBHOOK_URL: 'https://discord.invalid/fixture',
  } as unknown as Env & Secrets;
  const post = (path: string, data: object) => worker.fetch(new Request('https://telemetry.test/' + path,
    { method: 'POST', body: JSON.stringify(data) }), env);
  return { db, post };
}

test('Discord encloses free text in code and public issues omit player, tail and free-text title', async t => {
  const { db, post } = fixture();
  t.after(() => db.close());
  const issues: Array<{ title: string; body: string }> = [];
  const embeds: Array<{ title: string; description: string; fields: Array<{ name: string; value: string }> }> = [];
  t.mock.method(globalThis, 'fetch', async (input: RequestInfo | URL, init?: RequestInit) => {
    const body = JSON.parse(String(init?.body ?? '{}'));
    if (String(input).includes('api.github.com')) {
      issues.push(body);
      return Response.json({ html_url: 'https://github.com/owendavidgoode/clonedivers/issues/1' });
    }
    embeds.push(body.embeds[0]);
    return new Response(null, { status: 204 });
  });
  const text = "sentinel`[link](target)`";
  const fields = { ...crash, player: crash.player + text, mode: text, perfTier: text, gpu: text, matchHash: text };
  assert.equal((await post('session', { ...fields, hostLabel: text, statusSummary: text })).status, 200);
  assert.equal((await post('crash', { ...fields, summary: text, logTail: "PrivateTail```" })).status, 200);
  assert.equal((await post('launcher', { ...fields, platform: 'windows', operation: 'pack_apply', outcome: 'failed', errorClass: 'DiskSpace', summary: text })).status, 200);
  const le = validateLauncherEvent({ player: 'Rex', platform: 'Linux', launcherVersion: '2.6.1', operation: 'setup_install', outcome: 'failed', errorClass: 'IOException', summary: 'failed at /media/O\'Connor Family/Steam and //JONES-NAS/pack.zip password="CanarySecret" {"token":"CanaryJson"} {\'token\':\'CanarySingle\',\'privateKey\':\'CanaryKey\'} launcher.production.account.refreshToken=CanaryDeep steamLoginSecure="CanarySteam" password="CanaryLine1\npassword="CanaryLine2" passwd="CanaryTruncated' });
  assert.equal(le.summary, 'failed at /media/<user>/Steam and <url-redacted> password=<redacted> {"token":<redacted>} {\'token\':<redacted>,\'privateKey\':<redacted>} launcher.production.account.refreshToken=<redacted> steamLoginSecure=<redacted> password=<redacted> password=<redacted> passwd=<redacted>');
  assert.doesNotMatch(le.summary, /Canary/);
  const leEdge = validateLauncherEvent({ player: 'Rex', platform: 'linux', launcherVersion: '2.6.1', operation: 'setup_install', outcome: 'failed', errorClass: 'IOException', summary: '{"token":\n  "CanaryNextLineJson"} {\\"token\\":\\"pre\\\\\\"CanaryEmbeddedQuote\\"} privateKey="-----BEGIN PRIVATE KEY-----\nCanaryClosedPem\n-----END PRIVATE KEY-----" failed to load' });
  assert.doesNotMatch(leEdge.summary, /Canary/);
  assert.match(leEdge.summary, /failed to load/);
  const multilineCrash = validateCrash({ ...crash, logTail: '{"privateKey":"-----BEGIN-----\\nCanaryPemLine\\n-----END-----"}\n{\\"privateKey\\":\\"header\nCanaryMultiline\\"}\n{"token":\n  "CanaryPrettyJson"}\n{\\"secret\\":\\"a\\\\\\"CanaryInnerQuote\\"}\nprivateKey="-----BEGIN RSA PRIVATE KEY-----\nCanaryPemFollowed\n-----END RSA PRIVATE KEY-----" parse failed\nprivateKey="-----BEGIN RSA PRIVATE KEY-----\nProc-Type: 4,ENCRYPTED\nDEK-Info: AES-128-CBC,0123456789ABCDEF\n\nCanaryEncryptedTruncatedPem1\nCanaryEncryptedTruncatedPem2\n04:41:01 failed loading "pack.zip"\npassword="CanaryUnclosedPlain\n04:41:01 retrying "pack.zip"\npassword="CanaryUnclosed\npassword="CanaryNextLine"\ntoken="CanaryUnclosed2\ntoken="\nCanaryMultilineNext"\n04:41:02 fatal: device hung' });
  assert.doesNotMatch(multilineCrash.log_tail, /Canary/);
  assert.match(multilineCrash.log_tail, /parse failed/);
  assert.match(multilineCrash.log_tail, /04:41:01 failed loading "pack\.zip"/);
  assert.match(multilineCrash.log_tail, /04:41:01 retrying "pack\.zip"/);
  assert.match(multilineCrash.log_tail, /04:41:02 fatal: device hung/);
  assert.throws(() => validateLauncherEvent({ player: 'Rex', platform: 'linux', launcherVersion: '76561198012345678', operation: 'setup_install', outcome: 'ok' }));
  assert.throws(() => validateLauncherEvent({ player: 'Rex', platform: 'linux', launcherVersion: 'ghp_1234567890abcdef123456', operation: 'setup_install', outcome: 'ok' }));
  assert.throws(() => validateLauncherEvent({ player: 'Rex', platform: 'linux', launcherVersion: '2.6.1', operation: 'arbitrary_op', outcome: 'ok' }));
  assert.equal(issues[0].title, '[Crash] UnexpectedCrash (2.6.0.1)');
  assert.doesNotMatch(issues[0].body, /PrivatePlayer|PrivateTail|Log Tail|\*\*Player\*\*/);
  assert.match(issues[0].body, /Summary\n```text\nsentinel'\[link\]\(target\)'/);
  assert.equal(embeds.length, 3);
  for (const embed of embeds) {
    assert.doesNotMatch(embed.title, /sentinel/);
    assert.match(embed.description, /^`sentinel'\[link\]\(target\)'`/);
    for (const field of embed.fields.filter(f => /Player|Host|Tier|GPU|Match/.test(f.name)))
      assert.match(field.value, /^`[^`]*sentinel[^`]*`$/);
  }
  assert.match(embeds[1].description, /PrivateTail'''\n```$/);
  assert.match(String(db.prepare('SELECT log_tail FROM crash_reports').get()?.log_tail), /PrivateTail/);
});

test('global issue and ingestion budgets apply before outbound calls', async t => {
  const { db, post } = fixture();
  t.after(() => db.close());
  const calls = t.mock.method(globalThis, 'fetch', async () => new Response(null, { status: 204 }));
  const earlier = new Date(Date.now() - 2 * 3600_000).toISOString();
  const seed = db.prepare("INSERT INTO crash_reports(id,received_utc,player,launcher_version,exit_code,crash_class,summary,github_issue_url) VALUES(?,?,'p',?,1,'UnexpectedCrash','s',?)");
  for (let i = 0; i < 5; i++) seed.run(String(i), earlier, 'old' + i, 'pending:' + i);
  assert.equal((await post('crash', crash)).status, 200);
  assert.equal(calls.mock.callCount(), 1); // Only Discord, even for a fresh launcher version.
  const session = db.prepare("INSERT INTO squad_sessions(id,received_utc,player,launcher_version,exit_code) VALUES(?,?,'p','2.6.0',0)");
  for (let i = 0; i < 118; i++) session.run(String(i), new Date().toISOString());
  // 119 alerts already used (1 crash + 118 sessions) -> 1 blocked launcher event takes slot 120, then alerting endpoints 429 while quiet ok/recovered still 200 without webhooks
  assert.equal((await post('launcher', { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'launch', outcome: 'blocked', errorClass: 'SteamNotReady', summary: 'Not signed in' })).status, 200);
  assert.equal(calls.mock.callCount(), 2);
  assert.equal((await post('launcher', { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'pack_apply', outcome: 'failed', errorClass: 'DiskSpace', summary: 'Full' })).status, 429);
  assert.equal((await post('crash', crash)).status, 429);
  assert.equal((await post('session', crash)).status, 429);
  assert.equal((await post('launcher', { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'setup_install', outcome: 'ok' })).status, 200);
  assert.equal((await post('launcher', { player: 'Rex', platform: 'windows', launcherVersion: '2.6.1', operation: 'pack_apply', outcome: 'recovered' })).status, 200);
  assert.equal(calls.mock.callCount(), 2);
  db.prepare('UPDATE squad_sessions SET received_utc = ?').run(earlier);
  db.prepare('UPDATE launcher_events SET received_utc = ?').run(earlier);
  for (let i = 118; i < 1000; i++) session.run(String(i), earlier);
  assert.equal((await post('session', crash)).status, 429);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM squad_sessions').get()?.n, 1000);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM crash_reports').get()?.n, 6);
  for (let i = 5; i < 999; i++) seed.run(String(i), earlier, 'old' + i, null);
  assert.equal((await post('crash', crash)).status, 429);
  assert.equal(db.prepare('SELECT COUNT(*) AS n FROM crash_reports').get()?.n, 1000);
  assert.equal(calls.mock.callCount(), 2);
});
