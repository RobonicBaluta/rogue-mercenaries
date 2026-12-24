// Rogue Launcher's server (roadmap a-mod-launcher). Runs on the Oracle VM beside the Discord bot, behind Caddy (Caddyfile),
// as the rm-launcher service (rm-launcher.service). No dependencies: Node 18+ only.
//
//   GET  /api/channels            the versions a launcher may install (tester builds only for a signed-in Beta Tester),
//                                 the launcher's own newest version, the weapon packs, the news from #announcements
//   GET  /api/version/<v>         a version's manifest (a tester build's only for a tester)
//   GET  /blob/<sha256>           a file of a listed version, launcher or pack (a tester build's only for a tester)
//   GET  /api/latest              the newest public and tester versions: the game's "a new version is out" card
//   GET  /download/RogueLauncher.exe   the launcher itself, for a link on Nexus and Discord
//   GET  /login/start?n=<nonce>   sends the browser to Discord's sign-in (scope identify, nothing else)
//   GET  /login/done              Discord comes back here; the page hands the sign-in to POST /api/login
//   POST /api/login               {access_token, state}: checks who it is and their Beta Tester role, keeps a launcher token
//   GET  /api/login/poll?n=       the launcher picks its token up, once
//   POST /api/hello               a signed-in launcher says what it runs (the desk's "who runs what")
//   POST /api/logout              forgets the launcher's token
//   GET  /api/admin/testers       the check-ins, for Rogue Desk (x-desk-key)
//   GET  /boards?tab=&period=&length=   the game's leaderboards on a web page (boards.mjs; the Online leaderboards workshop)
//
// The environment (/etc/rm-bot.env gives DISCORD_TOKEN; /etc/rm-launcher.env the rest):
//   RL_DATA (/srv/rm-launcher), RL_PORT (8790), RL_PUBLIC_URL (https://152.70.9.24,https://152-70-9-24.nip.io: the
//   addresses it answers at; Discord comes back to the one the browser used, the first if none), RL_CLIENT_ID (the Discord
//   application's id), RL_GUILD, RL_TESTER_ROLE, RL_NEWS_CHANNEL, RL_DESK_KEY_SHA (SHA-256 of the desk's key).

import { createServer as httpServer } from 'node:http';
import { randomBytes, createHash } from 'node:crypto';
import { promises as fsp, statSync, readFileSync } from 'node:fs';
import { pipeline } from 'node:stream';
import { createInflate } from 'node:zlib';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import {
    SHA, VERSION, sha256, keyMatches, readChannels, blobSets, blobAccess, channelsReply, latestReply, newsText, hasRole, checkin,
} from './lib.mjs';
import { makeBoards } from './boards.mjs';

const NONCE = /^[0-9a-f]{32,64}$/;
const TOKEN = /^[0-9a-f]{64}$/;
const ROLE_TTL = 10 * 60 * 1000;
const LOGIN_TTL = 10 * 60 * 1000;
const TOKEN_IDLE = 180 * 24 * 3600 * 1000;
const NEWS_EVERY = 10 * 60 * 1000;

/** Discord's REST, as the server uses it; tests pass their own. */
export function discordApi(botToken, base = 'https://discord.com/api/v10') {
    const call = async (url, auth) => {
        const r = await fetch(base + url, { headers: { Authorization: auth, 'User-Agent': 'RogueLauncher (server, 1)' } });
        if (r.status === 404) return null;
        if (!r.ok) throw new Error(`discord ${r.status}`);
        return r.json();
    };
    return {
        // The token's own application with its user: a token made for another Discord application is refused.
        me: async (accessToken) => {
            const r = await call('/oauth2/@me', `Bearer ${accessToken}`);
            return r && r.user ? { ...r.user, app: String(r.application?.id || '') } : null;
        },
        member: (guild, id) => call(`/guilds/${guild}/members/${id}`, `Bot ${botToken}`),
        messages: (channel) => call(`/channels/${channel}/messages?limit=5`, `Bot ${botToken}`),
    };
}

export function makeServer(opt) {
    const data = opt.data;
    // The addresses it answers on (RL_PUBLIC_URL, comma-separated: the IP first, then a name). Discord's sign-in comes back
    // to the one the browser used, so each needs its redirect in Discord's Developer Portal.
    const pubs = String(opt.publicUrl || '').split(',').map((u) => u.trim().replace(/\/+$/, '')).filter(Boolean);
    const pubFor = (req) => pubs.find((u) => u.replace(/^https?:\/\//, '') === String(req.headers.host || '').toLowerCase()) || pubs[0] || '';
    const discord = opt.discord;
    const now = opt.now || (() => Date.now());

    // ---- the catalogue: channels.json and its manifests, read again when publish.py replaces it ----
    let cat = { channels: readChannels({}), manifests: new Map(), raw: new Map(), sets: { pub: new Set(), tester: new Set() }, mtime: -1, checked: 0 };
    function catalogue() {
        if (now() - cat.checked < 2000) return cat;
        cat.checked = now();
        let mtime = 0;
        try { mtime = statSync(path.join(data, 'channels.json')).mtimeMs; } catch { /* none yet */ }
        if (mtime === cat.mtime) return cat;
        let lists = {};
        try { lists = JSON.parse(readFileSync(path.join(data, 'channels.json'), 'utf8')); } catch { /* keep empty */ }
        const channels = readChannels(lists);
        const manifests = new Map();
        const raw = new Map();  // each manifest's bytes as publish.py wrote and signed them, and its signature
        for (const v of new Set([...channels.public, ...channels.tester])) {
            try {
                const text = readFileSync(path.join(data, 'versions', `${v}.json`), 'utf8');
                const m = JSON.parse(text);
                if (!m || m.version !== v) continue;
                manifests.set(v, m);
                let sig = '';
                try { sig = readFileSync(path.join(data, 'versions', `${v}.sig`), 'utf8').trim(); } catch { /* unsigned: launchers refuse it */ }
                raw.set(v, { text, sig: /^[0-9a-f]{128}$/.test(sig) ? sig : '' });
            } catch { /* a listed version with no manifest is left out */ }
        }
        // A version listed on both lists is public: its manifest says which channel it was sent on.
        channels.tester = channels.tester.filter((v) => manifests.has(v) && !channels.public.includes(v));
        channels.public = channels.public.filter((v) => manifests.has(v));
        cat = { channels, manifests, raw, sets: blobSets(channels, manifests), mtime, checked: now() };
        return cat;
    }

    // ---- state: launcher tokens and check-ins, kept on disk ----
    const stateDir = path.join(data, 'state');
    const load = (name) => { try { return JSON.parse(readFileSync(path.join(stateDir, name), 'utf8')) || {}; } catch { return {}; } };
    const tokens = load('tokens.json');
    const checkins = load('checkins.json');
    const dirty = new Set();
    let flushTimer = null;
    let flushing = Promise.resolve();
    async function writeDirty() {
        await fsp.mkdir(stateDir, { recursive: true });
        for (const name of [...dirty]) {
            dirty.delete(name);
            const obj = name === 'tokens.json' ? tokens : checkins;
            const tmp = path.join(stateDir, `${name}.tmp`);
            try {
                await fsp.writeFile(tmp, JSON.stringify(obj));
                await fsp.rename(tmp, path.join(stateDir, name));
            } catch (e) { dirty.add(name); throw e; }  // kept for the next save
        }
    }
    // One write at a time: the timer's and stop()'s (or a test's) never share the .tmp file.
    function flush() {
        if (flushTimer) { clearTimeout(flushTimer); flushTimer = null; }
        flushing = flushing.then(writeDirty, writeDirty);
        return flushing;
    }
    const save = (name) => { dirty.add(name); if (!flushTimer) flushTimer = setTimeout(() => flush().catch((e) => log('state', e.message)), 500); };
    const log = opt.log || ((...a) => console.log(new Date().toISOString(), ...a));

    // ---- who is asking ----
    const roles = new Map();  // discord id -> {tester, at}
    async function isTester(id) {
        const c = roles.get(id);
        if (c && now() - c.at < ROLE_TTL) return c.tester;
        try {
            const m = await discord.member(opt.guild, id);
            const tester = hasRole(m, opt.testerRole);
            roles.set(id, { tester, at: now() });
            return tester;
        } catch (e) {
            log('role check', id, e.message);
            return c ? c.tester : false;  // Discord down: what we knew last
        }
    }
    async function whoIs(req) {
        const m = /^Bearer ([0-9a-f]{64})$/.exec(req.headers.authorization || '');
        if (!m) return null;
        const key = sha256(m[1]);
        const t = tokens[key];
        if (!t) return null;
        if (now() - (t.seen || t.created) > TOKEN_IDLE) { delete tokens[key]; save('tokens.json'); return null; }
        if (now() - (t.seen || 0) > 3600 * 1000) { t.seen = now(); save('tokens.json'); }
        return { id: t.id, name: t.name, key, tester: await isTester(t.id) };
    }

    // ---- sign-in ----
    const logins = new Map();  // nonce -> {at, done?: {token, name, tester}}
    function sweepLogins() {
        for (const [n, l] of logins) if (now() - l.at > LOGIN_TTL) logins.delete(n);
    }

    // ---- news from #announcements ----
    let news = [];
    async function refreshNews() {
        if (!opt.newsChannel) return;
        try {
            const list = await discord.messages(opt.newsChannel);
            if (!Array.isArray(list)) return;
            news = list
                .map((m) => ({ text: newsText(m.content || (m.embeds?.[0] ? [m.embeds[0].title, m.embeds[0].description].filter(Boolean).join('\n') : '')), at: m.timestamp, url: `https://discord.com/channels/${opt.guild}/${opt.newsChannel}/${m.id}` }))
                .filter((n) => n.text)
                .slice(0, 4);
        } catch (e) { log('news', e.message); }
    }

    // ---- replies ----
    const HEAD = { 'X-Content-Type-Options': 'nosniff', 'Referrer-Policy': 'no-referrer' };
    function json(res, code, body, extra = {}) {
        const text = JSON.stringify(body);
        res.writeHead(code, { ...HEAD, 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store', 'Content-Length': Buffer.byteLength(text), ...extra });
        res.end(text);
    }
    const fail = (res, code, error) => json(res, code, { error });
    async function body(req, limit = 8192) {
        let size = 0;
        const parts = [];
        for await (const chunk of req) {
            size += chunk.length;
            if (size > limit) throw Object.assign(new Error('too big'), { code: 413 });
            parts.push(chunk);
        }
        try { return JSON.parse(Buffer.concat(parts).toString('utf8') || '{}'); } catch { throw Object.assign(new Error('not json'), { code: 400 }); }
    }
    // Opened first: a blob publish.py deletes meanwhile is still read whole (or a 404 when it went before). A stream that
    // fails (a broken file, a download stopped half way) ends that response only, never the server.
    async function openFile(file) {
        try { return await fsp.open(file, 'r'); } catch { return null; }
    }
    const streamed = (what) => (err) => { if (err && err.code !== 'ERR_STREAM_PREMATURE_CLOSE') log('stream', what, err.code || err.message); };
    async function sendFile(res, file, type, cache, extra = {}) {
        const fh = await openFile(file);
        if (!fh) return fail(res, 404, 'missing');
        let st;
        try { st = await fh.stat(); } catch { await fh.close(); return fail(res, 404, 'missing'); }
        res.writeHead(200, { ...HEAD, 'Content-Type': type, 'Content-Length': st.size, 'Cache-Control': cache, ...extra });
        pipeline(fh.createReadStream(), res, streamed(path.basename(file)));
    }
    function page(res, code, html) {
        res.writeHead(code, {
            ...HEAD, 'Content-Type': 'text/html; charset=utf-8', 'Cache-Control': 'no-store',
            'Content-Security-Policy': "default-src 'none'; script-src 'self'; connect-src 'self'; style-src 'unsafe-inline'; img-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'",
        });
        res.end(html);
    }

    const boards = opt.boards || makeBoards({ log });

    function clientIp(req) {
        const remote = req.socket.remoteAddress || '';
        if (remote !== '127.0.0.1' && remote !== '::1' && remote !== '::ffff:127.0.0.1') return remote;
        const fwd = String(req.headers['x-forwarded-for'] || '').split(',').pop().trim();
        return fwd || remote;
    }

    async function handle(req, res) {
        const url = new URL(req.url, 'http://x');
        const p = url.pathname;
        const c = catalogue();

        if (req.method === 'GET' && p === '/api/channels') {
            const who = await whoIs(req);
            return json(res, 200, channelsReply(c.channels, c.manifests, who, news));
        }
        if (req.method === 'GET' && p === '/api/latest') {
            return json(res, 200, latestReply(c.channels), { 'Cache-Control': 'public, max-age=300', 'Access-Control-Allow-Origin': '*' });
        }
        let m;
        if (req.method === 'GET' && (m = /^\/api\/version\/([0-9a-z.]{1,24})$/.exec(p))) {
            const v = m[1];
            if (!VERSION.test(v) || !c.manifests.has(v)) return fail(res, 404, 'no such version');
            if (!c.channels.public.includes(v)) {
                const who = await whoIs(req);
                if (!who) return fail(res, 401, 'sign in');
                if (!who.tester) return fail(res, 403, 'tester builds are for Beta Testers');
            }
            // The bytes publish.py signed, as they are, with the signature the launcher checks them against.
            const r = c.raw.get(v);
            res.writeHead(200, { ...HEAD, 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store',
                'Content-Length': Buffer.byteLength(r.text), ...(r.sig ? { 'X-RL-Signature': r.sig } : {}) });
            return res.end(r.text);
        }
        if ((req.method === 'GET' || req.method === 'HEAD') && (m = /^\/blob\/([0-9a-f]{64})$/.exec(p))) {
            const access = blobAccess(m[1], c.sets);
            if (!access) return fail(res, 404, 'not ours');
            if (access === 'tester') {
                const who = await whoIs(req);
                if (!who) return fail(res, 401, 'sign in');
                if (!who.tester) return fail(res, 403, 'tester builds are for Beta Testers');
            }
            const cache = access === 'public' ? 'public, max-age=31536000, immutable' : 'private, no-store';
            return sendFile(res, path.join(data, 'blobs', m[1]), 'application/octet-stream', cache);
        }
        if (req.method === 'GET' && p === '/download/RogueLauncher.exe') {
            const l = c.channels.launcher;
            if (!l) return fail(res, 404, 'no launcher yet');
            const fh = await openFile(path.join(data, 'blobs', l.h));
            if (!fh) return fail(res, 404, 'missing');
            res.writeHead(200, {
                ...HEAD, 'Content-Type': 'application/vnd.microsoft.portable-executable', 'Cache-Control': 'no-cache',
                'Content-Disposition': 'attachment; filename="RogueLauncher.exe"', ...(l.z ? {} : { 'Content-Length': l.s }),
            });
            if (l.z) pipeline(fh.createReadStream(), createInflate(), res, streamed('RogueLauncher.exe'));
            else pipeline(fh.createReadStream(), res, streamed('RogueLauncher.exe'));
            return;
        }

        if (req.method === 'GET' && p === '/login/start') {
            const n = url.searchParams.get('n') || '';
            if (!NONCE.test(n)) return page(res, 400, loginPage('This sign-in link is broken. Start again from Rogue Launcher.'));
            sweepLogins();
            // At most a few waiting sign-ins from one address (Caddy's X-Forwarded-For when it is the one asking), so no one
            // can fill the list and keep everyone else out.
            const ip = clientIp(req);
            let fromHere = 0;
            for (const l of logins.values()) if (l.ip === ip && !l.done) fromHere++;
            if (fromHere >= 10 || logins.size > 5000) return page(res, 429, loginPage('Too many sign-ins at once. Try again in a few minutes.'));
            if (!logins.has(n)) logins.set(n, { at: now(), ip });
            const q = new URLSearchParams({ client_id: opt.clientId, response_type: 'token', scope: 'identify', redirect_uri: `${pubFor(req)}/login/done`, state: n });
            res.writeHead(302, { ...HEAD, Location: `https://discord.com/oauth2/authorize?${q}`, 'Cache-Control': 'no-store' });
            return res.end();
        }
        if (req.method === 'GET' && p === '/login/done') return page(res, 200, loginPage(null));
        if (req.method === 'GET' && p === '/login/done.js') {
            res.writeHead(200, { ...HEAD, 'Content-Type': 'text/javascript; charset=utf-8', 'Cache-Control': 'no-cache' });
            return res.end(LOGIN_JS);
        }
        if (req.method === 'POST' && p === '/api/login') {
            const b = await body(req);
            const n = typeof b.state === 'string' ? b.state : '';
            const at = typeof b.access_token === 'string' ? b.access_token : '';
            sweepLogins();
            const l = logins.get(n);
            if (!NONCE.test(n) || !l) return fail(res, 400, 'This sign-in has expired. Start again from Rogue Launcher.');
            if (l.done) return json(res, 200, { name: l.done.name, tester: l.done.tester });
            if (!/^[A-Za-z0-9._~-]{10,200}$/.test(at)) return fail(res, 400, 'Discord did not sign you in.');
            let me;
            try { me = await discord.me(at); } catch (e) { log('login', e.message); return fail(res, 502, 'Discord could not be reached. Try again.'); }
            if (!me || !/^\d{5,25}$/.test(String(me.id)) || String(me.app) !== String(opt.clientId)) return fail(res, 400, 'Discord did not sign you in.');
            const name = String(me.global_name || me.username || 'Player').replace(/[\u0000-\u001f]/g, '').slice(0, 40);
            roles.delete(me.id);
            const tester = await isTester(me.id);
            const token = randomBytes(32).toString('hex');
            tokens[sha256(token)] = { id: String(me.id), name, created: now(), seen: now() };
            save('tokens.json');
            l.done = { token, name, tester };
            log('sign-in', name, tester ? 'tester' : 'player');
            return json(res, 200, { name, tester });
        }
        if (req.method === 'GET' && p === '/api/login/poll') {
            const n = url.searchParams.get('n') || '';
            sweepLogins();
            const l = logins.get(n);
            if (!NONCE.test(n) || !l) return fail(res, 404, 'expired');
            if (!l.done) return json(res, 202, { waiting: true });
            logins.delete(n);
            return json(res, 200, l.done);
        }
        if (req.method === 'POST' && p === '/api/hello') {
            const who = await whoIs(req);
            if (!who) return fail(res, 401, 'sign in');
            checkins[who.id] = checkin(await body(req), who, new Date(now()).toISOString());
            save('checkins.json');
            return json(res, 200, { ok: true, name: who.name, tester: who.tester });
        }
        if (req.method === 'POST' && p === '/api/logout') {
            const who = await whoIs(req);
            if (who) { delete tokens[who.key]; save('tokens.json'); }
            return json(res, 200, { ok: true });
        }
        if (req.method === 'GET' && p === '/api/admin/testers') {
            if (!keyMatches(req.headers['x-desk-key'], opt.deskKeySha)) return fail(res, 403, 'no');
            const list = Object.entries(checkins).map(([id, v]) => ({ id, ...v })).sort((a, b) => String(b.at).localeCompare(String(a.at)));
            return json(res, 200, { testers: list, latest: latestReply(c.channels), signedIn: Object.keys(tokens).length });
        }
        if (req.method === 'GET' && (p === '/' || p === '/index.html')) return page(res, 200, homePage(c.channels));
        if (req.method === 'GET' && (p === '/boards' || p === '/boards/')) return page(res, 200, await boards.page(url.searchParams));
        return fail(res, 404, 'not here');
    }

    const server = httpServer((req, res) => {
        handle(req, res).catch((e) => {
            if (!res.headersSent) fail(res, e.code >= 400 && e.code < 500 ? e.code : 500, e.code >= 400 && e.code < 500 ? e.message : 'server error');
            else res.destroy();
            if (!(e.code >= 400 && e.code < 500)) log('error', req.method, req.url.split('?')[0], e.stack || e.message);
        });
    });
    server.requestTimeout = 120000;
    server.headersTimeout = 20000;
    let newsTimer = null;
    return {
        server,
        start(port, host = '127.0.0.1') {
            refreshNews();
            newsTimer = setInterval(refreshNews, NEWS_EVERY);
            newsTimer.unref?.();
            return new Promise((ok) => server.listen(port, host, () => ok(server.address().port)));
        },
        async stop() {
            clearInterval(newsTimer);
            await flush().catch((e) => log('state', e.message));
            await new Promise((ok) => server.close(ok));
        },
        flush,
        refreshNews,
    };
}

const STYLE = `body{margin:0;background:#120d0a;color:#efe6da;font:16px/1.45 "Segoe UI",system-ui,sans-serif;display:grid;place-items:center;min-height:100vh}
main{max-width:520px;padding:32px;border:1px solid #3a2a1c;background:#1b1410;border-radius:6px;box-shadow:0 10px 40px #000a}
h1{font:700 28px/1.1 Impact,"Arial Narrow",sans-serif;letter-spacing:.04em;color:#f08a24;margin:0 0 12px;text-transform:uppercase}
p{margin:.5em 0;color:#cdbfae}.ok{color:#a9c26a}.bad{color:#e2412c}
a.btn{display:inline-block;margin-top:14px;padding:10px 18px;background:#f08a24;color:#120d0a;font-weight:700;text-decoration:none;border-radius:4px}`;

function loginPage(error) {
    const msg = error ? `<p class="bad">${error.replace(/[<>&]/g, '')}</p>` : '<p id="msg">Signing you in…</p>';
    return `<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Rogue Launcher sign-in</title><style>${STYLE}</style></head>
<body><main><h1>Rogue Launcher</h1>${msg}</main>${error ? '' : '<script src="/login/done.js"></script>'}</body></html>`;
}

const LOGIN_JS = `(function(){
var msg=document.getElementById('msg');
var h=new URLSearchParams(location.hash.slice(1)), q=new URLSearchParams(location.search);
history.replaceState(null,'',location.pathname);
function say(t,cls){msg.textContent=t;msg.className=cls||''}
if(q.get('error')||h.get('error')){say('Discord sign-in was cancelled. Start again from Rogue Launcher when you want.','bad');return}
var at=h.get('access_token'), st=h.get('state');
if(!at||!st){say('Discord did not send a sign-in back. Start again from Rogue Launcher.','bad');return}
fetch('/api/login',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({access_token:at,state:st})})
.then(function(r){return r.json().then(function(b){return {ok:r.ok,b:b}})})
.then(function(x){
 if(!x.ok){say(x.b.error||'The sign-in did not work.','bad');return}
 say('Signed in as '+x.b.name+(x.b.tester?' (Beta Tester: the test builds are open to you).':'.')+' You can close this tab and go back to Rogue Launcher.','ok');
}).catch(function(){say('The server could not be reached. Try again.','bad')});
})();`;

function homePage(channels) {
    const l = channels.launcher;
    const pub = channels.public[0] || '';
    return `<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Rogue Launcher</title><style>${STYLE}</style></head>
<body><main><h1>Rogue Launcher</h1><p>Installs and updates Rogue Mercenaries, the Resident Evil 5 mod, and switches between its versions.</p>
${pub ? `<p>Newest version: <b>${pub}</b></p>` : ''}
${l ? `<a class="btn" href="/download/RogueLauncher.exe">Download Rogue Launcher ${l.version}</a>` : '<p>The launcher is not up yet.</p>'}
<p style="margin-top:18px"><a style="color:#f08a24;font-weight:700" href="/boards">The leaderboards</a>: every board, online runs included.</p>
<p style="margin-top:18px;font-size:14px">Also on <a style="color:#f08a24" href="https://www.nexusmods.com/residentevil5goldedition/mods/1274">Nexus Mods</a>.</p></main></body></html>`;
}

// ---- run as a service ----
if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
    const env = process.env;
    const need = ['DISCORD_TOKEN', 'RL_CLIENT_ID', 'RL_GUILD', 'RL_TESTER_ROLE', 'RL_PUBLIC_URL'];
    const missing = need.filter((k) => !env[k]);
    if (missing.length) { console.error('missing', missing.join(', ')); process.exit(2); }
    const s = makeServer({
        data: env.RL_DATA || '/srv/rm-launcher', publicUrl: env.RL_PUBLIC_URL, clientId: env.RL_CLIENT_ID, guild: env.RL_GUILD,
        testerRole: env.RL_TESTER_ROLE, newsChannel: env.RL_NEWS_CHANNEL || '', deskKeySha: env.RL_DESK_KEY_SHA || '',
        discord: discordApi(env.DISCORD_TOKEN),
    });
    const port = await s.start(Number(env.RL_PORT || 8790), env.RL_HOST || '127.0.0.1');
    console.log(`rogue launcher server on ${port}, ${env.RL_PUBLIC_URL}`);
    const quit = () => s.stop().then(() => process.exit(0));
    process.on('SIGTERM', quit);
    process.on('SIGINT', quit);
}
