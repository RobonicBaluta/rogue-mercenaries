// Rogue Launcher's server, the parts with no network or disk of their own (server.mjs wires them up; test/lib.test.mjs
// checks them). Roadmap a-mod-launcher, the user's answers on the "A mod launcher" workshop, 2026-12-17: versions live on
// the Oracle VM that runs the Discord bot, a launcher fetches only the files that changed, Beta Testers sign in with Discord
// for the tester builds, the desk sees which tester runs what.
//
// The data folder (RL_DATA, /srv/rm-launcher):
//   channels.json        {"schema":1, "public":[versions, newest first], "tester":[...], "launcher":{version,h,s,z,sig},
//                         "mods":[{id,name,author,url,folder,files:[{p,h,s,z}],sig}]}   (tools/launcher/publish.py writes it)
//   versions/<v>.json    a version's manifest (rm/launcher.h ParseManifest reads it), sent byte for byte
//   versions/<v>.sig     publish.py's Ed25519 signature of those bytes, sent as X-RL-Signature (rm/launcher_sign.h checks
//                        it and each `sig` above; the server holds no key and checks nothing)
//   blobs/<sha256>       a file, zlib-packed when its entry has "z"
//   state/tokens.json    {sha256(token): {id, name, created, seen}}    (sign-ins)
//   state/checkins.json  {discord id: {name, version, channel, ..., at}} (the desk's "who runs what")

import { createHash, timingSafeEqual } from 'node:crypto';

export const SHA = /^[0-9a-f]{64}$/;
export const VERSION = /^\d+(\.\d+){0,5}[a-z]{0,3}$/;

export const sha256 = (text) => createHash('sha256').update(text).digest('hex');

/** Constant-time check of a presented key against the SHA-256 the server keeps. */
export function keyMatches(presented, wantSha) {
    if (typeof presented !== 'string' || !presented || !SHA.test(wantSha || '')) return false;
    const a = Buffer.from(sha256(presented), 'hex'), b = Buffer.from(wantSha, 'hex');
    return a.length === b.length && timingSafeEqual(a, b);
}

/** Versions in the launcher's order (rm/launcher.h CompareVersions): numbers, then letters, "" < "a" < "z" < "aa". */
export function compareVersions(a, b) {
    const parse = (v) => {
        const m = /^v?(\d+(?:\.\d+)*)([a-z]*)(?:-.*)?$/.exec(String(v));
        return m ? { n: m[1].split('.').map(Number), l: m[2] } : null;
    };
    const x = parse(a), y = parse(b);
    if (!x || !y) return x ? 1 : (y ? -1 : 0);
    for (let i = 0; i < Math.max(x.n.length, y.n.length); i++) {
        const p = x.n[i] || 0, q = y.n[i] || 0;
        if (p !== q) return p < q ? -1 : 1;
    }
    if (x.l.length !== y.l.length) return x.l.length < y.l.length ? -1 : 1;
    return x.l < y.l ? -1 : (x.l > y.l ? 1 : 0);
}

/** channels.json read defensively: only well-formed versions and fingerprints get through. */
export function readChannels(raw) {
    const c = raw && typeof raw === 'object' ? raw : {};
    const list = (l) => (Array.isArray(l) ? l.filter((v) => typeof v === 'string' && VERSION.test(v)) : []);
    const file = (f) => f && typeof f.h === 'string' && SHA.test(f.h) && Number.isInteger(f.s) && f.s >= 0;
    const launcher = c.launcher && VERSION.test(String(c.launcher.version)) && file(c.launcher) ? c.launcher : null;
    const mods = Array.isArray(c.mods)
        ? c.mods.filter((m) => m && typeof m.id === 'string' && /^[a-z0-9-]{1,40}$/.test(m.id) && Array.isArray(m.files) && m.files.every(file))
        : [];
    return { schema: 1, public: list(c.public), tester: list(c.tester), launcher, mods };
}

/** The blobs anyone may fetch, and the ones only a tester may: from the listed versions' manifests. */
export function blobSets(channels, manifests) {
    const pub = new Set(), tester = new Set();
    const add = (set, m) => {
        for (const f of Array.isArray(m?.files) ? m.files : []) if (f && SHA.test(f.h)) set.add(f.h);
    };
    for (const v of channels.public) add(pub, manifests.get(v));
    for (const v of channels.tester) add(tester, manifests.get(v));
    if (channels.launcher) pub.add(channels.launcher.h);
    for (const m of channels.mods) for (const f of m.files) pub.add(f.h);
    return { pub, tester };
}

/** Who may fetch a blob: 'public', 'tester', or null (not one of ours). */
export function blobAccess(h, sets) {
    if (!SHA.test(h)) return null;
    if (sets.pub.has(h)) return 'public';
    if (sets.tester.has(h)) return 'tester';
    return null;
}

/** A version's line in the lists: what the launcher shows before it opens the manifest. */
export function summary(m) {
    if (!m) return null;
    const files = Array.isArray(m.files) ? m.files : [];
    const blobs = new Map();
    for (const f of files) blobs.set(f.h, f.z || f.s || 0);
    let bytes = 0;
    for (const b of blobs.values()) bytes += b;
    return {
        version: m.version, channel: m.channel, date: m.date || '', dll: m.dll || '',
        notes: Array.isArray(m.notes) ? m.notes.filter((n) => typeof n === 'string').slice(0, 30) : [],
        files: files.length, bytes,
    };
}

/** The answer to GET /api/channels: tester builds only for a tester. */
export function channelsReply(channels, manifests, who, news) {
    const sum = (v) => summary(manifests.get(v));
    const tester = !!(who && who.tester);
    return {
        schema: 1,
        launcher: channels.launcher,
        public: channels.public.map(sum).filter(Boolean),
        tester: tester ? channels.tester.map(sum).filter(Boolean) : [],
        testerCount: channels.tester.length,
        mods: channels.mods,
        you: who ? { name: who.name, tester } : null,
        news: news || null,
    };
}

/** The newest version of each list, for the game's "a new version is out" card and the bot. */
export function latestReply(channels) {
    const newest = (l) => l.slice().sort((a, b) => compareVersions(b, a))[0] || null;
    return { public: newest(channels.public), tester: newest(channels.tester), launcher: channels.launcher?.version || null };
}

/** An #announcements message as plain text for the launcher's news column. */
export function newsText(content) {
    let t = String(content || '');
    t = t.replace(/<@&?\d+>/g, '').replace(/<#\d+>/g, '').replace(/<a?:(\w+):\d+>/g, '')
        .replace(/@(everyone|here)/g, '')
        .replace(/\*\*|__|~~|`+/g, '').replace(/^#{1,3}\s+/gm, '').replace(/^>\s?/gm, '')
        .replace(/\[([^\]]+)\]\((https?:[^)]+)\)/g, '$1')
        .replace(/[ \t]+\n/g, '\n').replace(/\n{3,}/g, '\n\n').trim();
    if (t.length > 600) t = t.slice(0, 597).replace(/\s+\S*$/, '') + '…';
    return t;
}

/** A Discord member's roles say tester. */
export const hasRole = (member, roleId) => !!member && Array.isArray(member.roles) && member.roles.includes(String(roleId));

/** A launcher's check-in, only the fields the desk shows, each checked. */
export function checkin(body, who, now) {
    const b = body && typeof body === 'object' ? body : {};
    const str = (v, re) => (typeof v === 'string' && re.test(v) ? v : '');
    return {
        name: who.name,
        tester: !!who.tester,
        version: str(b.version, VERSION),
        channel: str(b.channel, /^(public|tester)$/),
        unlocked: b.unlocked === true, plugin: b.plugin === true, fanmaps: b.fanmaps === true,
        launcher: str(b.launcher, VERSION),
        system: str(b.system, /^(windows|wine)$/),
        at: now,
    };
}
