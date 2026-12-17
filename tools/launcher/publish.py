#!/usr/bin/env python3
"""Rogue Launcher's publisher (roadmap a-mod-launcher; the user's answers on the "A mod launcher" workshop, 2026-12-17).

Puts a packaged version on the launcher's server (the Oracle VM beside the Discord bot), where Rogue Launcher installs it:

  python tools/launcher/publish.py version 0.3.9d --channel tester     a tester build (Beta Testers only; #beta-builds told)
  python tools/launcher/publish.py version 0.3.9b --channel public     a release (everyone)
  python tools/launcher/publish.py drop 0.3.9c --channel tester        a version off its list
  python tools/launcher/publish.py launcher [--exe PATH]               RogueLauncher.exe itself (its version from version.h)
  python tools/launcher/publish.py mods [--from MODS_DIR]              the weapon packs whose makers said yes
  python tools/launcher/publish.py status                              what the server lists

A version is read out of its six zips in dist/ (package_release.ps1's: normal, -plugin, -unlocked, -unlocked-plugin; the
installer zips are the same files): each file once, named by its SHA-256, with the switch combinations that have it (bit
KindOf: 1 unlocked, 2 plugin, 4 fan maps; rm/launcher.h). The fan-made maps combinations are the package's files with
economy.json's fan_maps.enabled turned, the mods folder's notes as scripts/mod_folders.py writes them for that, and the maps'
pictures (configs/fan_maps) - what package_release.ps1 -FanMaps would have made. Each list keeps the newest five versions;
a file no listed version, launcher or pack names any more is deleted from the server.

--local DIR publishes into a folder instead of the server (the tests; a look before sending). --dry-run says what it would
send and sends nothing. The server: ubuntu@152.70.9.24 with G:/Projects/re5modbot/oracle_ssh_key (RL_HOST, RL_KEY).
"""
import argparse
import datetime
import functools
import hashlib
import io
import json
import os
import re
import shlex
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import time
import zipfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def _secrets():
    # G:/Projects/re5modbot, beside the repo (or beside the main checkout when this runs from a worktree inside it).
    d = ROOT
    while os.path.dirname(d) != d:
        d = os.path.dirname(d)
        if os.path.isdir(os.path.join(d, 're5modbot')):
            return os.path.join(d, 're5modbot')
    return os.path.join(os.path.dirname(ROOT), 're5modbot')


SECRETS = _secrets()
# The main checkout (dist/ lives there, not in a worktree under .claude/worktrees).
MAIN = ROOT.split(os.sep + '.claude' + os.sep)[0]
DATA = '/srv/rm-launcher'
HOST = os.environ.get('RL_HOST', 'ubuntu@152.70.9.24')
KEY = os.environ.get('RL_KEY', os.path.join(SECRETS, 'oracle_ssh_key'))
PUBLIC_URL = os.environ.get('RL_PUBLIC_URL', 'https://152.70.9.24')
BETA_BUILDS = '1574002677241872454'  # #beta-builds (re5-mod-server/state.json channels.betaBuilds)
KEEP = 5
ECON = 'RogueMercenaries/configs/economy.json'
SUMS = 'RogueMercenaries/SHA256SUMS.txt'
README = 'RogueMercenaries/README.txt'
FAN_PICS = 'RogueMercenaries/configs/fan_maps/'
MODS = 'RogueMercenaries/mods/'
KINDS = {0: '', 1: '-unlocked', 2: '-plugin', 3: '-unlocked-plugin'}
# package_release.ps1's pattern for the value that holds the fan-made maps back.
FAN_RE = re.compile(r'("fan_maps": \{\s+"_comment": "(?:[^"\\]|\\.)*",\s+"enabled": )(true|false)')
VERSION_RE = re.compile(r'^\d+(\.\d+){0,5}[a-z]{0,3}$')
# The weapon packs the launcher may hand out: their makers said yes (desk ship-gun-packs, CREDITS, 2026-12-13).
PACKS_ALLOWED = {'196', '572', '1206', '320', '109', '772'}


class PublishError(Exception):
    pass


def sha(data):
    return hashlib.sha256(data).hexdigest()


# ---- versions, in the launcher's order (rm/launcher.h CompareVersions) ----

def version_key(v):
    m = re.match(r'^v?(\d+(?:\.\d+)*)([a-z]*)(?:-.*)?$', str(v))
    if not m:
        return (0, (), 0, '')
    nums = [int(x) for x in m.group(1).split('.')]
    while nums and nums[-1] == 0:
        nums.pop()
    return (1, tuple(nums), len(m.group(2)), m.group(2))


def newest_first(versions):
    return sorted(set(versions), key=version_key, reverse=True)


# ---- paths: the same rule as rm/launcher.h SafePath ----

RESERVED = {'con', 'prn', 'aux', 'nul'} | {f'com{i}' for i in range(1, 10)} | {f'lpt{i}' for i in range(1, 10)}


def safe_path(p):
    if not p or len(p) > 240:
        return False
    if not (p in ('dinput8.dll', 'modinfo.ini') or p.startswith('plugins/') or p.startswith('RogueMercenaries/')):
        return False
    for part in p.split('/'):
        if part in ('', '.', '..') or part[-1] in '. ' or part[0] == ' ':
            return False
        if any(ord(c) < 0x20 or c in '\\:*?"<>|' for c in part):
            return False
        if part.split('.')[0].lower() in RESERVED:
            return False
    return True


# ---- reading a version's packages ----

def zip_name(version, tester, kind):
    return f"RogueMercenaries-{version}{'-TesterBuild' if tester else ''}{KINDS[kind]}.zip"


def read_zip(path):
    files = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            if info.is_dir():
                continue
            name = info.filename.replace('\\', '/')
            if not safe_path(name):
                raise PublishError(f'{os.path.basename(path)}: {name} is not a place the launcher may write')
            files[name] = z.read(info)
    return files


def fan_state(data):
    found = FAN_RE.findall(data.decode('utf-8-sig'))
    return None if len(found) != 1 else found[0][1] == 'true'


def set_fan(data, on):
    bom = data.startswith(b'\xef\xbb\xbf')
    text = data.decode('utf-8-sig')
    text = FAN_RE.sub(lambda m: m.group(1) + ('true' if on else 'false'), text, count=1)
    return (b'\xef\xbb\xbf' if bom else b'') + text.encode('utf-8')


@functools.lru_cache(maxsize=8)
def mod_notes(economy):
    """The mods folder's notes as scripts/mod_folders.py writes them for this economy.json, keyed like the zips."""
    with tempfile.TemporaryDirectory() as tmp:
        econ = os.path.join(tmp, 'economy.json')
        with open(econ, 'wb') as f:
            f.write(economy)
        out = os.path.join(tmp, 'mods')
        subprocess.run([sys.executable, os.path.join(ROOT, 'scripts', 'mod_folders.py'), out, econ], check=True,
                       stdout=subprocess.DEVNULL)
        notes = {}
        for d, _, names in os.walk(out):
            for n in names:
                full = os.path.join(d, n)
                with open(full, 'rb') as f:
                    notes[MODS + os.path.relpath(full, out).replace(os.sep, '/')] = f.read()
        return notes


def fan_pictures():
    folder = os.path.join(ROOT, 'configs', 'fan_maps')
    pics = {}
    if os.path.isdir(folder):
        for n in sorted(os.listdir(folder)):
            if n.lower().endswith('.jpg'):
                with open(os.path.join(folder, n), 'rb') as f:
                    pics[FAN_PICS + n] = f.read()
    return pics


def update_sums(text, old, new):
    """SHA256SUMS.txt for a derived file set: changed files get their new hash, new ones a line in order, gone ones none."""
    out = []
    listed = set()
    for line in text.decode('ascii').splitlines():
        if '  ' not in line:
            continue
        name = line.split('  ', 1)[1]
        p = name.replace('\\', '/')
        listed.add(p)
        if p in new:
            out.append(f'{sha(new[p]).upper()}  {name}')
        elif p not in old:
            out.append(line)
    for p in sorted(new, key=str.lower):
        if p == SUMS or p in listed:
            continue
        name = p.replace('/', '\\')
        # Into the list's order (package_release.ps1 sorts by path, case aside).
        at = next((i for i, l in enumerate(out) if l.split('  ', 1)[1].lower() > name.lower()), len(out))
        out.insert(at, f'{sha(new[p]).upper()}  {name}')
    return ('\r\n'.join(out) + '\r\n').encode('ascii', 'replace')


def derive_fan(base, on):
    """A package's files with the fan-made maps turned on (or off): what package_release.ps1 -FanMaps would have made."""
    files = dict(base)
    econ_new = set_fan(base[ECON], on)
    files[ECON] = econ_new
    before, after = mod_notes(base[ECON]), mod_notes(econ_new)
    for p in set(before) | set(after):
        if p in after and before.get(p) != after[p]:
            files[p] = after[p]
        elif p not in after and p in files:
            del files[p]
    if on:
        for p, data in fan_pictures().items():
            files.setdefault(p, data)
    else:
        for p in [p for p in files if p.startswith(FAN_PICS)]:
            del files[p]
    if SUMS in base:
        files[SUMS] = update_sums(base[SUMS], base, files)
    return files


def combinations(packages):
    """kind (0-3) -> files  =>  combination (0-7) -> files, and whether the version has fan-made maps to switch."""
    combos, fan = {}, False
    for kind, base in packages.items():
        state = fan_state(base[ECON]) if ECON in base else None
        if state is None:
            combos[kind] = combos[kind | 4] = base
            continue
        fan = True
        combos[kind | (4 if state else 0)] = base
        combos[kind | (0 if state else 4)] = derive_fan(base, not state)
    return combos, fan


def notes_of(readme, version):
    """The README's "New in <version>:" paragraphs, one line each."""
    text = readme.decode('utf-8', 'replace').replace('\r\n', '\n')
    out, cur = [], None
    for line in text.split('\n'):
        m = re.match(r'^\s*- New in ' + re.escape(version) + r':\s*(.*)$', line)
        if m:
            cur = [m.group(1).strip()]
            out.append(cur)
        elif cur is not None and line.startswith('      ') and line.strip():
            cur.append(line.strip())
        else:
            cur = None
    return [' '.join(p) for p in out][:30]


# ---- blobs ----

class Blobs:
    """Each file once, as the server keeps it: zlib-packed when that saves a tenth, kept in build/launcher/blobs."""

    def __init__(self, cache):
        self.cache = cache
        os.makedirs(cache, exist_ok=True)
        self.packed = {}

    def add(self, data):
        h = sha(data)
        if h not in self.packed:
            path = os.path.join(self.cache, h)
            z = zlib.compress(data, 9)
            pack = len(data) > 512 and len(z) < len(data) * 0.9
            body = z if pack else data
            if not os.path.exists(path) or os.path.getsize(path) != len(body):
                with open(path + '.tmp', 'wb') as f:
                    f.write(body)
                os.replace(path + '.tmp', path)
            self.packed[h] = len(z) if pack else 0
        return h, self.packed[h]

    def path(self, h):
        return os.path.join(self.cache, h)


def entry(p, data, blobs):
    h, z = blobs.add(data)
    e = {'p': p, 'h': h, 's': len(data)}
    if z:
        e['z'] = z
    return e


def manifest_for(version, channel, combos, fan, blobs, notes, when=None):
    entries = {}
    for combo, files in combos.items():
        for p, data in files.items():
            e = entries.get((p, sha(data)))
            if e is None:
                e = entries[(p, sha(data))] = entry(p, data, blobs)
                e['k'] = 0
            e['k'] |= 1 << combo
    out = []
    for e in sorted(entries.values(), key=lambda e: (e['p'].lower(), e['k'])):
        if e['k'] == 0xFF:
            del e['k']
        out.append(e)
    dll = combos[0].get('dinput8.dll')
    return {
        'schema': 1, 'version': version, 'channel': channel,
        # When the package was made (its normal zip's time), else now: the launcher shows it on the version.
        'date': datetime.datetime.fromtimestamp(when or time.time(), datetime.timezone.utc).isoformat(timespec='seconds'),
        'dll': sha(dll) if dll else '', 'fanmaps': fan, 'notes': notes, 'files': out,
    }


def manifest_blobs(m):
    return {f['h'] for f in m.get('files', [])}


# ---- where it goes ----

class LocalRemote:
    def __init__(self, folder):
        self.folder = folder
        os.makedirs(os.path.join(folder, 'blobs'), exist_ok=True)
        os.makedirs(os.path.join(folder, 'versions'), exist_ok=True)

    def blobs(self):
        return set(os.listdir(os.path.join(self.folder, 'blobs')))

    def read(self, rel):
        try:
            with open(os.path.join(self.folder, rel), 'rb') as f:
                return f.read()
        except FileNotFoundError:
            return None

    def write(self, rel, data):
        path = os.path.join(self.folder, rel)
        with open(path + '.tmp', 'wb') as f:
            f.write(data)
        os.replace(path + '.tmp', path)

    def put_blobs(self, paths):
        for p in paths:
            with open(p, 'rb') as src, open(os.path.join(self.folder, 'blobs', os.path.basename(p)), 'wb') as dst:
                dst.write(src.read())

    def remove(self, rels):
        for rel in rels:
            try:
                os.remove(os.path.join(self.folder, rel))
            except FileNotFoundError:
                pass


NO_FILE = 'RL-NO-SUCH-FILE-7f3a'


class SshRemote:
    def __init__(self, host=HOST, key=KEY):
        self.base = ['ssh', '-i', key, '-o', 'BatchMode=yes', '-o', 'ConnectTimeout=20', host]

    def run(self, cmd, data=None):
        r = subprocess.run(self.base + [cmd], input=data, capture_output=True)
        if r.returncode != 0:
            raise PublishError(f'the server said: {r.stderr.decode("utf-8", "replace").strip()[-400:]}')
        return r.stdout

    def blobs(self):
        return set(self.run(f'ls {DATA}/blobs').decode().split())

    def read(self, rel):
        # A file that is not there is None; any other failure stops the publish (an empty list read by mistake would
        # otherwise be written back and every other version's files deleted).
        path = shlex.quote(DATA + '/' + rel)
        out = self.run(f'if [ -e {path} ]; then cat {path}; else printf {NO_FILE}; fi')
        return None if out == NO_FILE.encode() else out

    def write(self, rel, data):
        target = shlex.quote(f'{DATA}/{rel}')
        self.run(f'cat > {target}.tmp && chmod 644 {target}.tmp && mv {target}.tmp {target}', data)

    def put_blobs(self, paths):
        # One tar stream, unpacked straight into blobs/.
        proc = subprocess.Popen(self.base + [f'tar -x -C {DATA}/blobs && chmod 644 {DATA}/blobs/*'], stdin=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        with tarfile.open(fileobj=proc.stdin, mode='w|') as tar:
            for p in paths:
                tar.add(p, arcname=os.path.basename(p))
        proc.stdin.close()
        err = proc.stderr.read()
        if proc.wait() != 0:
            raise PublishError(f'the upload failed: {err.decode("utf-8", "replace").strip()[-400:]}')

    def remove(self, rels):
        for i in range(0, len(rels), 200):
            self.run('rm -f ' + ' '.join(shlex.quote(f'{DATA}/{r}') for r in rels[i:i + 200]))


def read_channels(remote):
    raw = remote.read('channels.json')
    ch = json.loads(raw) if raw else {}
    ch.setdefault('schema', 1)
    ch.setdefault('public', [])
    ch.setdefault('tester', [])
    ch.setdefault('launcher', None)
    ch.setdefault('mods', [])
    return ch


def send(remote, ch, manifests, blobs, say, dry):
    """Uploads the blobs the server lacks, the manifests, channels.json; then deletes what nothing names any more."""
    if not dry:
        _sign_key(SIGN_KEY)  # no key: nothing goes up
    have = remote.blobs()
    want = set()
    listed = {}
    for v in ch['public'] + ch['tester']:
        m = manifests.get(v)
        if m is None:
            raw = remote.read(f'versions/{v}.json')
            m = json.loads(raw) if raw else None
        if m:
            listed[v] = m
            want |= manifest_blobs(m)
    if ch.get('launcher'):
        want.add(ch['launcher']['h'])
    for pack in ch.get('mods', []):
        want |= {f['h'] for f in pack['files']}
    missing = sorted(h for h in want if h not in have)
    for h in missing:
        if not os.path.exists(blobs.path(h)):
            raise PublishError(f'blob {h[:12]} is neither on the server nor here: publish its version again from its zips')
    size = sum(os.path.getsize(blobs.path(h)) for h in missing)
    say(f'{len(missing)} file(s) to send, {size / 1e6:.1f} MB; {len(want) - len(missing)} already there')
    stale = sorted(h for h in have if h not in want and re.fullmatch(r'[0-9a-f]{64}', h))
    gone_versions = []
    raw = remote.read('channels.json')
    if raw:
        old = json.loads(raw)
        gone_versions = [v for v in old.get('public', []) + old.get('tester', []) if v not in listed]
    if dry:
        say(f'dry run: nothing sent ({len(stale)} old file(s) and {len(gone_versions)} version(s) would go)')
        return
    if missing:
        remote.put_blobs([blobs.path(h) for h in missing])
    for v, m in manifests.items():
        if v in listed:
            text = json.dumps(m, separators=(',', ':')).encode()
            remote.write(f'versions/{v}.json', text)
            remote.write(f'versions/{v}.sig', sign(text).encode())
    remote.write('channels.json', json.dumps(ch, indent=1).encode())
    if gone_versions:
        remote.remove([f'versions/{v}.{ext}' for v in gone_versions for ext in ('json', 'sig')])
        say(f'off the lists: {", ".join(gone_versions)}')
    if stale:
        remote.remove([f'blobs/{h}' for h in stale])
        say(f'{len(stale)} file(s) no version names any more: deleted')


# ---- signatures ----
# What the launcher installs is signed here, with a key that never leaves this PC: each version's manifest (its bytes as the
# server keeps them, versions/<v>.sig), the launcher's exe and each weapon pack. The launcher checks them with the public
# half built into it (rm/launcher_sign.h kSignKey), so a server reached through a name someone else controls (nip.io's DNS,
# the second address) can at worst hide or hold back versions, never hand out files of its own.

SIGN_KEY = os.environ.get('RL_SIGN_KEY', os.path.join(SECRETS, 'rm_launcher_sign_key.pem'))


def launcher_signed(l):
    return f"RogueLauncher 1\n{l['version']}\n{l['h']}\n{l['s']}\n"


def pack_signed(p):
    return 'RoguePack 1\n' + p['id'] + '\n' + p['folder'] + '\n' + ''.join(f"{f['p']}\n{f['h']}\n{f['s']}\n" for f in p['files'])


@functools.lru_cache(maxsize=None)
def _sign_key(path):
    from cryptography.hazmat.primitives import serialization
    if not os.path.exists(path):
        raise PublishError(f'no signing key at {path}: "python tools/launcher/publish.py keygen" makes one (once, ever: '
                           'the launchers out there know only its public half)')
    return serialization.load_pem_private_key(open(path, 'rb').read(), password=None)


def sign(data):
    """The Ed25519 signature of `data` (bytes or text), 128 hex digits."""
    return _sign_key(SIGN_KEY).sign(data.encode() if isinstance(data, str) else data).hex()


def cmd_keygen(a, remote, say):
    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    if os.path.exists(SIGN_KEY):
        raise PublishError(f'{SIGN_KEY} is there already: a new key would leave every launcher out there unable to update')
    key = Ed25519PrivateKey.generate()
    pem = key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption())
    with open(SIGN_KEY, 'xb') as f:
        f.write(pem)
    pub = key.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw).hex()
    say(f'signing key written to {SIGN_KEY} (keep a copy with the other keys)')
    say(f'its public half, for core/include/rm/launcher_sign.h kSignKey: {pub}')


# ---- Discord ----

def announce(version, notes, say):
    token_file = os.path.join(SECRETS, 're5_bot_token.txt')
    if not os.path.exists(token_file):
        say('no bot token here: #beta-builds not told')
        return
    token = open(token_file, encoding='utf-8').read().strip()
    lines = [f'- {n}' if len(n) < 300 else f'- {n[:297]}...' for n in notes[:8]]
    desc = '\n'.join(lines)[:3500] or 'Fixes and changes: see the README.'
    body = {
        'embeds': [{
            'title': f'🧪 {version} is in Rogue Launcher',
            'description': f'Open Rogue Launcher and press UPDATE (signed in with Discord).\n\n**New in {version}**\n{desc}',
            'color': 0xF08A24,
            # The first download from the mod's Nexus page: only an installed launcher checks signatures, and the server's
            # page is only as safe as the address it was reached at.
            'footer': {'text': 'No launcher yet? RogueLauncher.exe is in the files of nexusmods.com/residentevil5goldedition/mods/1274'},
        }],
        'allowed_mentions': {'parse': []},
    }
    req = urllib.request.Request(f'https://discord.com/api/v10/channels/{BETA_BUILDS}/messages', data=json.dumps(body).encode(),
                                 headers={'Authorization': f'Bot {token}', 'Content-Type': 'application/json',
                                          'User-Agent': 'DiscordBot (rogue-launcher, 1)'})
    try:
        urllib.request.urlopen(req, timeout=20).read()
        say('#beta-builds told')
    except Exception as e:  # the version is out either way
        say(f'#beta-builds not told: {e}')


# ---- the commands ----

def cmd_version(a, remote, say):
    if not VERSION_RE.match(a.version):
        raise PublishError(f'{a.version} is not a version')
    tester = a.channel == 'tester'
    packages = {}
    for kind in KINDS:
        path = os.path.join(a.dist, zip_name(a.version, tester, kind))
        if not os.path.exists(path):
            raise PublishError(f'{os.path.basename(path)} is not in {a.dist}: package the version first')
        packages[kind] = read_zip(path)
    for kind, files in packages.items():
        for need in (ECON, 'RogueMercenaries/adapter.json'):
            if need not in files:
                raise PublishError(f'{zip_name(a.version, tester, kind)} has no {need}')
    combos, fan = combinations(packages)
    blobs = Blobs(a.cache)
    made = os.path.getmtime(os.path.join(a.dist, zip_name(a.version, tester, 0)))
    m = manifest_for(a.version, a.channel, combos, fan, blobs, notes_of(packages[0].get(README, b''), a.version), made)
    say(f'{a.version} ({a.channel}): {len(m["files"])} entries, {len(manifest_blobs(m))} distinct files'
        + (', fan-made maps switchable' if fan else ''))
    ch = read_channels(remote)
    if a.channel == 'public' and a.version in ch['tester']:
        ch['tester'].remove(a.version)  # the release replaces its tester build of the same name
    if a.channel == 'tester' and a.version in ch['public']:
        raise PublishError(f'{a.version} is already out for everyone')
    ch[a.channel] = newest_first(ch[a.channel] + [a.version])[:KEEP]
    if a.version not in ch[a.channel]:
        raise PublishError(f'{a.version} is older than the {KEEP} versions on the {a.channel} list')
    send(remote, ch, {a.version: m}, blobs, say, a.dry_run)
    if not a.dry_run and tester and a.announce:
        announce(a.version, m['notes'], say)


def cmd_drop(a, remote, say):
    ch = read_channels(remote)
    if a.version not in ch[a.channel]:
        raise PublishError(f'{a.version} is not on the {a.channel} list')
    ch[a.channel].remove(a.version)
    send(remote, ch, {}, Blobs(a.cache), say, a.dry_run)


def launcher_version():
    text = open(os.path.join(ROOT, 'tools', 'launcher', 'app', 'version.h'), encoding='utf-8').read()
    m = re.search(r'#define RL_VERSION "([^"]+)"', text)
    if not m:
        raise PublishError('tools/launcher/app/version.h has no RL_VERSION')
    return m.group(1)


def exe_version(data):
    """The ProductVersion in an exe's version resource (launcher.rc's RL_VERSION), or None."""
    key = 'ProductVersion'.encode('utf-16-le')
    i = data.rfind(key)
    if i < 0:
        return None
    j = i + len(key)
    while j + 1 < len(data) and data[j:j + 2] == b'\0\0':  # the key's end and the padding to the value
        j += 2
    end = j
    while end + 1 < len(data) and data[end:end + 2] != b'\0\0':
        end += 2
    return data[j:end].decode('utf-16-le', 'replace')


def cmd_launcher(a, remote, say):
    exe = a.exe or os.path.join(ROOT, 'build', 'x64', 'Release', 'RogueLauncher.exe')
    data = open(exe, 'rb').read()
    if data[:2] != b'MZ':
        raise PublishError(f'{exe} is not a program')
    version = launcher_version()
    # Every launcher replaces itself with this exe when it names a newer version: it must be that version.
    if exe_version(data) != version:
        raise PublishError(f'{exe} is version {exe_version(data)}, version.h says {version}: build the RogueLauncher target first')
    blobs = Blobs(a.cache)
    h, z = blobs.add(data)
    ch = read_channels(remote)
    ch['launcher'] = {'version': version, 'h': h, 's': len(data), **({'z': z} if z else {})}
    ch['launcher']['sig'] = '' if a.dry_run else sign(launcher_signed(ch['launcher']))
    say(f'Rogue Launcher {version}: {len(data) / 1e6:.1f} MB')
    send(remote, ch, {}, blobs, say, a.dry_run)


def find_game_mods():
    for lib in ('G:/SteamLibrary', 'D:/Steam', 'C:/Program Files (x86)/Steam'):
        p = os.path.join(lib, 'steamapps', 'common', 'Resident Evil 5', 'RogueMercenaries', 'mods')
        if os.path.isdir(p):
            return p
    return None


# Each pack gun's kind (its base gun's class), for the launcher's icon of it: handgun, magnum, shotgun, smg, rifle, launcher.
GUN_KINDS = {
    'm92f': 'handgun', 'sig_p226': 'handgun', 'h_and_k_p8': 'handgun', 'm93r': 'handgun', 'px4': 'handgun',
    'm29': 'magnum', 'l_hawk': 'magnum', 'm500': 'magnum',
    'ithaca_m37': 'shotgun', 'm3': 'shotgun', 'jail_breaker': 'shotgun', 'hydra': 'shotgun',
    'vz61': 'smg', 'mp5': 'smg', 'sig556': 'smg', 'ak74': 'smg',
    's75': 'rifle', 'psg1': 'rifle', 'dragunov': 'rifle',
    'grenade_launcher': 'launcher', 'rocket_launcher': 'launcher',
}


def cmd_mods(a, remote, say):
    src = a.from_dir or find_game_mods()
    if not src:
        raise PublishError('no mods folder found: --from the folder that holds the packs')
    index = {}
    for d, _, names in os.walk(src):
        for n in names:
            full = os.path.join(d, n)
            index.setdefault((n.lower(), os.path.getsize(full)), full)
    weapons = json.load(open(os.path.join(ROOT, 'configs', 'weapons.json'), encoding='utf-8'))
    packs = {}
    for n in weapons.get('named', []):
        m = n.get('mod')
        if not m:
            continue
        nexus = m['url'].rstrip('/').rsplit('/', 1)[-1]
        if nexus not in PACKS_ALLOWED:
            continue
        p = packs.setdefault(m['drop_folder'], {'id': f'nexus-{nexus}', 'name': m['drop_folder'], 'title': m['name'],
                                                'author': m['author'], 'url': m['url'],
                                                'folder': f'{MODS}Weapons/{m["drop_folder"]}', 'guns': [], 'kinds': [],
                                                'want': {}})
        p['guns'].append(n['name'])
        p['kinds'].append(GUN_KINDS.get(n.get('base', ''), 'handgun'))
        for f in m['files']:
            p['want'][f['name']] = f['size']
    blobs = Blobs(a.cache)
    out = []
    for p in packs.values():
        files = []
        for name, size in sorted(p.pop('want').items()):
            full = index.get((name.lower(), size))
            if not full:
                raise PublishError(f'{p["name"]}: {name} ({size} bytes) is not in {src}')
            files.append(entry(name, open(full, 'rb').read(), blobs))
        p['files'] = files
        p['sig'] = '' if a.dry_run else sign(pack_signed(p))
        out.append(p)
        say(f'{p["title"]} by {p["author"]}: {len(files)} file(s)')
    ch = read_channels(remote)
    ch['mods'] = sorted(out, key=lambda p: p['name'].lower())
    send(remote, ch, {}, blobs, say, a.dry_run)


def cmd_status(a, remote, say):
    ch = read_channels(remote)
    say(f"public:   {', '.join(ch['public']) or '-'}")
    say(f"tester:   {', '.join(ch['tester']) or '-'}")
    say(f"launcher: {ch['launcher']['version'] if ch.get('launcher') else '-'}")
    say(f"packs:    {len(ch['mods'])}")


def main(argv=None, say=print):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('--local', help='publish into this folder instead of the server')
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--cache', default=os.path.join(ROOT, 'build', 'launcher', 'blobs'))
    sub = ap.add_subparsers(dest='cmd', required=True)
    v = sub.add_parser('version')
    v.add_argument('version')
    v.add_argument('--channel', choices=['tester', 'public'], required=True)
    v.add_argument('--dist', default=os.path.join(MAIN, 'dist'))
    v.add_argument('--no-announce', dest='announce', action='store_false')
    d = sub.add_parser('drop')
    d.add_argument('version')
    d.add_argument('--channel', choices=['tester', 'public'], required=True)
    l = sub.add_parser('launcher')
    l.add_argument('--exe')
    m = sub.add_parser('mods')
    m.add_argument('--from', dest='from_dir')
    sub.add_parser('status')
    sub.add_parser('keygen')
    a = ap.parse_args(argv)
    remote = LocalRemote(a.local) if a.local else SshRemote()
    try:
        {'version': cmd_version, 'drop': cmd_drop, 'launcher': cmd_launcher, 'mods': cmd_mods,
         'status': cmd_status, 'keygen': cmd_keygen}[a.cmd](a, remote, say)
        return 0
    except PublishError as e:
        say(f'publish: {e}')
        return 1


if __name__ == '__main__':
    sys.exit(main())
