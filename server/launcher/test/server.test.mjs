// node --test server/launcher/test   (Rogue Launcher's server: who may fetch what, the sign-in, the check-ins)
import test from 'node:test';
import assert from 'node:assert/strict';
import { mkdtempSync, mkdirSync, writeFileSync, rmSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { deflateSync } from 'node:zlib';
import { request as httpRequest } from 'node:http';
import { makeServer } from '../server.mjs';
import {
    sha256, keyMatches, compareVersions, readChannels, blobSets, blobAccess, summary, channelsReply, latestReply, newsText, checkin,
} from '../lib.mjs';

const h = (s) => sha256(s);

test('versions sort the way the launcher and the game sort them', () => {
    const order = ['0.3.9', '0.3.9a', '0.3.9b', '0.3.9z', '0.3.9aa', '0.3.10', '1.0'];
    for (let i = 0; i + 1 < order.length; i++) {
        assert.equal(compareVersions(order[i], order[i + 1]), -1, `${order[i]} < ${order[i + 1]}`);
        assert.equal(compareVersions(order[i + 1], order[i]), 1);
    }
    assert.equal(compareVersions('0.3.9d-TesterBuild', '0.3.9d'), 0);
    assert.equal(compareVersions('v0.3.9', '0.3.9'), 0);
    assert.equal(compareVersions('nonsense', '0.0.1'), -1);
});

test('the desk key is checked against its SHA-256', () => {
    assert.ok(keyMatches('secret', h('secret')));
    assert.ok(!keyMatches('Secret', h('secret')));
    assert.ok(!keyMatches('', h('')));
    assert.ok(!keyMatches('secret', ''));
    assert.ok(!keyMatches(undefined, h('secret')));
});

test('channels.json is read defensively', () => {
    const c = readChannels({ public: ['0.3.9b', '../x', 5], tester: ['0.3.9d'], launcher: { version: '1.0', h: h('l'), s: 3 }, mods: [{ id: 'a', files: [{ h: 'bad', s: 1 }] }, { id: 'b', files: [{ h: h('b'), s: 1 }] }] });
    assert.deepEqual(c.public, ['0.3.9b']);
    assert.deepEqual(c.tester, ['0.3.9d']);
    assert.equal(c.launcher.version, '1.0');
    assert.deepEqual(c.mods.map((m) => m.id), ['b']);
    assert.equal(readChannels({ launcher: { version: '1.0', h: 'x', s: 1 } }).launcher, null);
    assert.deepEqual(readChannels(null).public, []);
});

test('a blob is public, tester-only or not ours', () => {
    const channels = readChannels({ public: ['1'], tester: ['2'], launcher: { version: '1', h: h('exe'), s: 1 } });
    const manifests = new Map([
        ['1', { files: [{ h: h('a') }, { h: h('shared') }] }],
        ['2', { files: [{ h: h('b') }, { h: h('shared') }, { h: h('pic'), k: 240 }], fanmaps: true }],
    ]);
    const sets = blobSets(channels, manifests);
    assert.equal(blobAccess(h('a'), sets), 'public');
    assert.equal(blobAccess(h('shared'), sets), 'public');
    assert.equal(blobAccess(h('b'), sets), 'tester');
    assert.equal(blobAccess(h('pic'), sets), 'tester');
    assert.equal(blobAccess(h('exe'), sets), 'public');
    assert.equal(blobAccess(h('other'), sets), null);
    assert.equal(blobAccess('../../etc/passwd', sets), null);
});

test('a summary counts each blob once, packed when packed', () => {
    const s = summary({ version: '1', channel: 'public', files: [{ h: h('a'), s: 100, z: 40 }, { h: h('a'), s: 100, z: 40 }, { h: h('b'), s: 7 }], notes: ['x'] });
    assert.equal(s.files, 3);
    assert.equal(s.bytes, 47);
});

test('tester builds are listed only for a tester', () => {
    const channels = readChannels({ public: ['1'], tester: ['2'] });
    const manifests = new Map([['1', { version: '1', files: [] }], ['2', { version: '2', files: [] }]]);
    assert.equal(channelsReply(channels, manifests, null).tester.length, 0);
    assert.equal(channelsReply(channels, manifests, { name: 'p', tester: false }).tester.length, 0);
    assert.equal(channelsReply(channels, manifests, { name: 't', tester: true }).tester.length, 1);
    assert.equal(channelsReply(channels, manifests, null).testerCount, 1);
    assert.deepEqual(latestReply(readChannels({ public: ['0.3.9b', '0.3.9'], tester: ['0.3.9c', '0.3.9d'] })), { public: '0.3.9b', tester: '0.3.9d', launcher: null });
});

test('news loses Discord markup', () => {
    assert.equal(newsText('**0.3.9d** is out <@&123> @everyone\n\n\n\n[Get it](https://x.y)'), '0.3.9d is out\n\nGet it');
    assert.ok(newsText('x'.repeat(900)).length <= 600);
});

test('a check-in keeps only checked fields', () => {
    const c = checkin({ version: '0.3.9d', channel: 'tester', unlocked: true, plugin: 'yes', system: 'wine', evil: 1, launcher: '<b>' }, { name: 'T', tester: true }, 'now');
    assert.deepEqual(c, { name: 'T', tester: true, version: '0.3.9d', channel: 'tester', unlocked: true, plugin: false, fanmaps: false, launcher: '', system: 'wine', at: 'now' });
});

// ---- the server, against a fake Discord ----

function fakeDiscord() {
    const users = {
        tok_tester_0000: { id: '111111', username: 'tess', global_name: 'Tess', app: '42' }, tok_player_0000: { id: '222222', username: 'pat', app: '42' },
        tok_otherapp_00: { id: '111111', username: 'tess', global_name: 'Tess', app: '777' },  // the same tester's token, made for another application
    };
    const members = { 111111: { roles: ['999'] }, 222222: { roles: [] } };
    const d = {
        calls: 0,
        down: false,
        me: async (t) => users[t] || null,
        member: async (_g, id) => { d.calls++; if (d.down) throw new Error('down'); return members[id] || null; },
        messages: async () => [{ id: '5', content: '**Hello** testers', timestamp: '2026-12-17T10:00:00Z' }],
        members,
    };
    return d;
}

async function setup(t) {
    const dir = mkdtempSync(path.join(tmpdir(), 'rl-'));
    t.after(() => rmSync(dir, { recursive: true, force: true }));
    mkdirSync(path.join(dir, 'versions'));
    mkdirSync(path.join(dir, 'blobs'));
    const blob = (text, pack) => {
        const hh = h(text);
        writeFileSync(path.join(dir, 'blobs', hh), pack ? deflateSync(Buffer.from(text)) : text);
        return hh;
    };
    const pubFile = blob('public dll'), testFile = blob('tester dll'), exe = blob('MZ launcher', true);
    blob('stray');
    // Written the way publish.py writes it (indented), so a reply re-serialised by the server would differ from the signed bytes.
    writeFileSync(path.join(dir, 'versions', '0.3.9b.json'), JSON.stringify({ schema: 1, version: '0.3.9b', channel: 'public', files: [{ p: 'dinput8.dll', h: pubFile, s: 10 }] }, null, 1));
    writeFileSync(path.join(dir, 'versions', '0.3.9b.sig'), `${'ab'.repeat(64)}\n`);
    writeFileSync(path.join(dir, 'versions', '0.3.9d.json'), JSON.stringify({ schema: 1, version: '0.3.9d', channel: 'tester', fanmaps: true, files: [{ p: 'dinput8.dll', h: testFile, s: 10 }] }));
    writeFileSync(path.join(dir, 'channels.json'), JSON.stringify({ public: ['0.3.9b'], tester: ['0.3.9d', '0.3.9x'], launcher: { version: '1.0', h: exe, s: 11, z: 1 } }));
    const discord = fakeDiscord();
    let clock = 1_000_000;
    const s = makeServer({
        data: dir, publicUrl: 'https://example.test, https://other.example/', clientId: '42', guild: '7', testerRole: '999', newsChannel: '8',
        deskKeySha: h('desk-key'), discord, now: () => clock, log: () => {},
    });
    const port = await s.start(0);
    t.after(() => s.stop());
    const base = `http://127.0.0.1:${port}`;
    const get = (p, headers = {}) => fetch(base + p, { headers, redirect: 'manual' });
    const post = (p, body, headers = {}) => fetch(base + p, { method: 'POST', headers: { 'Content-Type': 'application/json', ...headers }, body: JSON.stringify(body) });
    async function signIn(accessToken) {
        const nonce = Math.random().toString(16).slice(2).padEnd(32, '0');
        const r = await get(`/login/start?n=${nonce}`);
        assert.equal(r.status, 302);
        const loc = new URL(r.headers.get('location'));
        assert.equal(loc.host, 'discord.com');
        assert.equal(loc.searchParams.get('state'), nonce);
        assert.equal(loc.searchParams.get('redirect_uri'), 'https://example.test/login/done');
        assert.equal(loc.searchParams.get('scope'), 'identify');
        assert.equal((await get(`/api/login/poll?n=${nonce}`)).status, 202);
        const l = await post('/api/login', { access_token: accessToken, state: nonce });
        const lb = await l.json();
        if (!l.ok) return { status: l.status, error: lb.error };
        const p = await get(`/api/login/poll?n=${nonce}`);
        assert.equal(p.status, 200);
        const pb = await p.json();
        assert.equal((await get(`/api/login/poll?n=${nonce}`)).status, 404, 'a token is picked up once');
        return pb;
    }
    // A request as a browser sends it through one of the server's names (fetch cannot set Host).
    const viaHost = (p, host) => new Promise((ok, no) => {
        const r = httpRequest({ host: '127.0.0.1', port, path: p, headers: { Host: host } }, (res) => { res.resume(); ok(res); });
        r.on('error', no);
        r.end();
    });
    return { dir, discord, get, post, signIn, viaHost, pubFile, testFile, exe, s, tick: (ms) => { clock += ms; } };
}

test('without a sign-in: public versions and files only', async (t) => {
    const x = await setup(t);
    const c = await (await x.get('/api/channels')).json();
    assert.deepEqual(c.public.map((v) => v.version), ['0.3.9b']);
    assert.deepEqual(c.tester, []);
    assert.equal(c.testerCount, 1, 'a listed version without its manifest is left out');
    assert.equal(c.you, null);
    assert.equal((await x.get('/api/version/0.3.9b')).status, 200);
    assert.equal((await x.get('/api/version/0.3.9d')).status, 401);
    assert.equal((await x.get('/api/version/9.9.9')).status, 404);
    const b = await x.get(`/blob/${x.pubFile}`);
    assert.equal(b.status, 200);
    assert.equal(await b.text(), 'public dll');
    assert.match(b.headers.get('cache-control'), /immutable/);
    assert.equal((await x.get(`/blob/${x.testFile}`)).status, 401);
    assert.equal((await x.get(`/blob/${h('stray')}`)).status, 404, 'a blob no listed version names is not served');
    assert.equal((await x.get('/blob/..%2f..%2fchannels.json')).status, 404);
    const latest = await (await x.get('/api/latest')).json();
    assert.deepEqual(latest, { public: '0.3.9b', tester: '0.3.9d', launcher: '1.0' });
});

test('the launcher download is unpacked on the way out', async (t) => {
    const x = await setup(t);
    const r = await x.get('/download/RogueLauncher.exe');
    assert.equal(r.status, 200);
    assert.equal(await r.text(), 'MZ launcher');
    assert.match(r.headers.get('content-disposition'), /RogueLauncher\.exe/);
});

test('Discord comes back to the address the browser used, one of the server\'s own', async (t) => {
    const x = await setup(t);
    const at = async (host) => new URL((await x.viaHost(`/login/start?n=${'c'.repeat(32)}`, host)).headers.location).searchParams.get('redirect_uri');
    assert.equal(await at('other.example'), 'https://other.example/login/done');
    assert.equal(await at('OTHER.example'), 'https://other.example/login/done');
    assert.equal(await at('example.test'), 'https://example.test/login/done');
    assert.equal(await at('evil.example'), 'https://example.test/login/done', 'a name not its own gets the first');
});

test('a manifest comes byte for byte as publish.py signed it, with its signature', async (t) => {
    const x = await setup(t);
    const r = await x.get('/api/version/0.3.9b');
    assert.equal(r.status, 200);
    assert.equal(await r.text(), readFileSync(path.join(x.dir, 'versions', '0.3.9b.json'), 'utf8'));
    assert.equal(r.headers.get('x-rl-signature'), 'ab'.repeat(64));
    const me = await x.signIn('tok_tester_0000');
    const u = await x.get('/api/version/0.3.9d', { Authorization: `Bearer ${me.token}` });
    assert.equal(u.status, 200);
    assert.equal(u.headers.get('x-rl-signature'), null, 'no .sig: no signature, and the launcher refuses it');
});

test('a Beta Tester signs in and gets the tester builds', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_tester_0000');
    assert.equal(me.name, 'Tess');
    assert.equal(me.tester, true);
    assert.match(me.token, /^[0-9a-f]{64}$/);
    const auth = { Authorization: `Bearer ${me.token}` };
    const c = await (await x.get('/api/channels', auth)).json();
    assert.deepEqual(c.tester.map((v) => v.version), ['0.3.9d']);
    assert.deepEqual(c.you, { name: 'Tess', tester: true });
    assert.equal((await x.get('/api/version/0.3.9d', auth)).status, 200);
    const b = await x.get(`/blob/${x.testFile}`, auth);
    assert.equal(await b.text(), 'tester dll');
    assert.match(b.headers.get('cache-control'), /no-store/);
});

test('a player who is no tester signs in but gets no tester build', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_player_0000');
    assert.equal(me.name, 'pat');
    assert.equal(me.tester, false);
    const auth = { Authorization: `Bearer ${me.token}` };
    assert.equal((await x.get('/api/version/0.3.9d', auth)).status, 403);
    assert.equal((await x.get(`/blob/${x.testFile}`, auth)).status, 403);
    assert.deepEqual((await (await x.get('/api/channels', auth)).json()).tester, []);
});

test('the role is asked again after ten minutes: a tester taken off loses the builds', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_tester_0000');
    const auth = { Authorization: `Bearer ${me.token}` };
    assert.equal((await x.get('/api/version/0.3.9d', auth)).status, 200);
    const calls = x.discord.calls;
    await x.get('/api/version/0.3.9d', auth);
    assert.equal(x.discord.calls, calls, 'cached');
    x.discord.members[111111].roles = [];
    x.tick(11 * 60 * 1000);
    assert.equal((await x.get('/api/version/0.3.9d', auth)).status, 403);
});

test('Discord down: the last known role holds', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_tester_0000');
    const auth = { Authorization: `Bearer ${me.token}` };
    x.discord.down = true;
    x.tick(11 * 60 * 1000);
    assert.equal((await x.get('/api/version/0.3.9d', auth)).status, 200);
});

test('sign-in refusals', async (t) => {
    const x = await setup(t);
    assert.equal((await x.get('/login/start?n=short')).status, 400);
    assert.equal((await x.post('/api/login', { access_token: 'tok_tester_0000', state: 'f'.repeat(32) })).status, 400, 'a nonce never started');
    const bad = await x.signIn('tok_nobody_0000');
    assert.equal(bad.status, 400);
    assert.equal((await x.signIn('tok_otherapp_00')).status, 400, "a token another Discord application holds is not a sign-in here");
    assert.equal((await x.get('/api/channels', { Authorization: `Bearer ${'0'.repeat(64)}` })).status, 200);
    assert.equal((await (await x.get('/api/channels', { Authorization: `Bearer ${'0'.repeat(64)}` })).json()).you, null);
    const big = await fetch((await x.get('/api/latest')).url.replace('/api/latest', '/api/hello'), { method: 'POST', body: 'x'.repeat(20000) });
    assert.ok(big.status === 401 || big.status === 413);
});

test('a sign-in expires after ten minutes', async (t) => {
    const x = await setup(t);
    const nonce = 'a'.repeat(32);
    await x.get(`/login/start?n=${nonce}`);
    x.tick(11 * 60 * 1000);
    assert.equal((await x.post('/api/login', { access_token: 'tok_tester_0000', state: nonce })).status, 400);
    assert.equal((await x.get(`/api/login/poll?n=${nonce}`)).status, 404);
});

test('check-ins reach the desk, behind its key; sign-out forgets the token', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_tester_0000');
    const auth = { Authorization: `Bearer ${me.token}` };
    const r = await x.post('/api/hello', { version: '0.3.9d', channel: 'tester', unlocked: true, launcher: '1.0', system: 'windows' }, auth);
    assert.equal(r.status, 200);
    assert.equal((await x.get('/api/admin/testers')).status, 403);
    assert.equal((await x.get('/api/admin/testers', { 'x-desk-key': 'wrong' })).status, 403);
    const d = await (await x.get('/api/admin/testers', { 'x-desk-key': 'desk-key' })).json();
    assert.equal(d.testers.length, 1);
    assert.equal(d.testers[0].name, 'Tess');
    assert.equal(d.testers[0].version, '0.3.9d');
    assert.equal(d.testers[0].unlocked, true);
    assert.equal(d.signedIn, 1);
    await x.post('/api/logout', {}, auth);
    assert.equal((await x.post('/api/hello', { version: '0.3.9d' }, auth)).status, 401);
});

test('tokens and check-ins outlive a restart', async (t) => {
    const x = await setup(t);
    const me = await x.signIn('tok_tester_0000');
    await x.post('/api/hello', { version: '0.3.9d' }, { Authorization: `Bearer ${me.token}` });
    await x.s.flush();
    const s2 = makeServer({ data: x.dir, publicUrl: 'https://e.t', clientId: '42', guild: '7', testerRole: '999', deskKeySha: h('k'), discord: fakeDiscord(), now: () => 2_000_000, log: () => {} });
    const port = await s2.start(0);
    t.after(() => s2.stop());
    const c = await (await fetch(`http://127.0.0.1:${port}/api/channels`, { headers: { Authorization: `Bearer ${me.token}` } })).json();
    assert.deepEqual(c.you, { name: 'Tess', tester: true });
    const d = await (await fetch(`http://127.0.0.1:${port}/api/admin/testers`, { headers: { 'x-desk-key': 'k' } })).json();
    assert.equal(d.testers[0].version, '0.3.9d');
});

test('a new channels.json is picked up without a restart', async (t) => {
    const x = await setup(t);
    writeFileSync(path.join(x.dir, 'versions', '0.3.9e.json'), JSON.stringify({ schema: 1, version: '0.3.9e', channel: 'public', files: [] }));
    writeFileSync(path.join(x.dir, 'channels.json'), JSON.stringify({ public: ['0.3.9e', '0.3.9b'], tester: [] }));
    x.tick(3000);
    const latest = await (await x.get('/api/latest')).json();
    assert.equal(latest.public, '0.3.9e');
    assert.equal((await x.get(`/blob/${x.testFile}`)).status, 404, 'a version taken off the lists takes its files with it');
});

test('the news comes from #announcements', async (t) => {
    const x = await setup(t);
    await x.s.refreshNews();
    const c = await (await x.get('/api/channels')).json();
    assert.equal(c.news[0].text, 'Hello testers');
    assert.match(c.news[0].url, /discord\.com\/channels\/7\/8\/5/);
});

test('one address cannot fill the sign-in list', async (t) => {
    const x = await setup(t);
    for (let i = 0; i < 10; i++) assert.equal((await x.get(`/login/start?n=${String(i).padStart(32, 'c')}`)).status, 302);
    assert.equal((await x.get(`/login/start?n=${'d'.repeat(32)}`)).status, 429);
    // Behind Caddy, each player's own address counts, not Caddy's.
    assert.equal((await x.get(`/login/start?n=${'e'.repeat(32)}`, { 'x-forwarded-for': '203.0.113.9' })).status, 302);
    x.tick(11 * 60 * 1000);
    assert.equal((await x.get(`/login/start?n=${'d'.repeat(32)}`)).status, 302, 'the old ones expire');
});

test('a listed blob that is gone is a 404 and the server goes on', async (t) => {
    const x = await setup(t);
    const listed = JSON.parse(readFileSync(path.join(x.dir, 'versions', '0.3.9b.json'), 'utf8')).files[0].h;
    rmSync(path.join(x.dir, 'blobs', listed));
    assert.equal((await x.get(`/blob/${listed}`)).status, 404);
    assert.equal((await x.get('/api/latest')).status, 200);
});
