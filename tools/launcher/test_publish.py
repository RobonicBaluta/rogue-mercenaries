#!/usr/bin/env python3
"""python tools/launcher/test_publish.py: Rogue Launcher's publisher against a folder (publish.py --local), with made-up
packages shaped like package_release.ps1's: each switch combination gets exactly its package's files, a version's files go up
once, each list keeps five, and what no version names any more is deleted."""
import hashlib
import io
import json
import os
import sys
import tempfile
import zipfile
import zlib

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

# A key of the tests' own, never the real one (publish.py reads RL_SIGN_KEY when it is imported).
KEYDIR = tempfile.TemporaryDirectory()
TEST_KEY = Ed25519PrivateKey.generate()
os.environ['RL_SIGN_KEY'] = os.path.join(KEYDIR.name, 'key.pem')
open(os.environ['RL_SIGN_KEY'], 'wb').write(
    TEST_KEY.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
import publish as P  # noqa: E402

ROOT = P.ROOT
FAILS = []


def signed(data, sig):
    """True when `sig` (hex) is the tests' key's signature of `data` (text or bytes)."""
    try:
        TEST_KEY.public_key().verify(bytes.fromhex(sig), data.encode() if isinstance(data, str) else data)
        return True
    except Exception:
        return False


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what)
    if not ok:
        FAILS.append(what)


ECONOMY = open(os.path.join(ROOT, 'configs', 'economy.json'), 'rb').read()
ECON_OFF = P.set_fan(ECONOMY, False)
ADAPTER = b'{\r\n  "log_level": "info",\r\n  "developer_mode": false,\r\n  "overlay_key_vk": 118\r\n}\r\n'


def package(version, tester, kind, dll=b'MZ the mod'):
    unlocked, plugin = kind & 1, kind & 2
    adapter = ADAPTER
    if tester:
        adapter = adapter.replace(b'"developer_mode": false,', b'"developer_mode": false,\r\n  "test_build": true,')
    if unlocked:
        adapter = adapter.replace(b'"developer_mode": false,', b'"developer_mode": false,\r\n  "everything_unlocked": true,')
    files = {
        'modinfo.ini': f'name=Rogue Mercenaries {version}{" Unlocked" if unlocked else ""}{" Plugin" if plugin else ""}\r\n'.encode(),
        'plugins/RogueMercenaries.dll': dll,
        'RogueMercenaries/adapter.json': adapter,
        P.ECON: ECON_OFF,
        'RogueMercenaries/music/song.sngw': b'\x00' * 5000,  # packs well
        'RogueMercenaries/configs/maps.json': b'{"maps": []}',
        P.README: f'NEWS\r\n    - New in {version}: one thing,\r\n      over two lines.\r\n    - New in 0.0.1: old.\r\n'.encode(),
    }
    if not plugin:
        files.update({'dinput8.dll': dll, 'plugins/RogueMercenaries.asi': dll, 'plugins/README.txt': b'plugins'})
    files.update(P.mod_notes(ECON_OFF))
    sums = '\r\n'.join(f'{hashlib.sha256(files[p]).hexdigest().upper()}  {p.replace("/", chr(92))}'
                       for p in sorted(files, key=str.lower)) + '\r\n'
    files[P.SUMS] = sums.encode()
    return files


def write_zips(dist, version, tester, dll=b'MZ the mod'):
    for kind in P.KINDS:
        with zipfile.ZipFile(os.path.join(dist, P.zip_name(version, tester, kind)), 'w') as z:
            for p, data in package(version, tester, kind, dll).items():
                z.writestr(p, data)


def files_for(m, combo):
    return {f['p']: f for f in m['files'] if (f.get('k', 255) >> combo) & 1}


def blob(server, f):
    data = open(os.path.join(server, 'blobs', f['h']), 'rb').read()
    return zlib.decompress(data) if f.get('z') else data


with tempfile.TemporaryDirectory() as tmp:
    dist, server, cache = (os.path.join(tmp, n) for n in ('dist', 'server', 'cache'))
    os.makedirs(dist)
    log = []
    run = lambda *argv: P.main(['--local', server, '--cache', cache, *argv], say=log.append)

    write_zips(dist, '0.3.9d', True)
    check(run('version', '0.3.9d', '--channel', 'tester', '--dist', dist, '--no-announce') == 0, 'a tester build goes up')
    m = json.load(open(os.path.join(server, 'versions', '0.3.9d.json')))
    ch = json.load(open(os.path.join(server, 'channels.json')))
    check(ch['tester'] == ['0.3.9d'] and ch['public'] == [], 'it is on the tester list only')
    check(m['channel'] == 'tester' and m['fanmaps'] is True, 'its manifest says tester, fan maps switchable')
    check(m['notes'] == ['one thing, over two lines.'], 'its notes are its README\'s New in lines')
    raw = open(os.path.join(server, 'versions', '0.3.9d.json'), 'rb').read()
    sig = open(os.path.join(server, 'versions', '0.3.9d.sig')).read().strip()
    check(signed(raw, sig), 'its manifest\'s bytes, as the server keeps them, carry the key\'s signature')
    check(not signed(raw.replace(b'"tester"', b'"public"', 1), sig) and not signed(raw, '00' * 64), 'a changed manifest or another signature fails')

    # Every combination is its package's files, byte for byte, from the server's blobs.
    for combo in range(8):
        kind, fan = combo & 3, bool(combo & 4)
        want = package('0.3.9d', True, kind)
        if fan:
            want = P.derive_fan(want, True)
        got = {p: blob(server, f) for p, f in files_for(m, combo).items()}
        check(got == want, f'combination {combo} (unlocked {kind & 1}, plugin {kind >> 1}, fan maps {int(fan)}) is its package')
    plug = files_for(m, 2)
    check('dinput8.dll' not in plug and 'plugins/RogueMercenaries.dll' in plug, 'the plugin layout has no dinput8.dll')
    on = files_for(m, 4)
    check(b'"enabled": true' in blob(server, on[P.ECON]) and any(p.startswith(P.FAN_PICS) for p in on),
          'fan maps on: economy.json says so and the pictures come')
    check(any(p.startswith(P.MODS + 'Maps/') for p in on) and not any(p.startswith(P.MODS + 'Maps/') for p in files_for(m, 0)),
          'fan maps on: the Maps folders\' notes come with them')
    unl = blob(server, files_for(m, 1)['RogueMercenaries/adapter.json'])
    check(b'"everything_unlocked": true' in unl and b'"test_build": true' in unl, 'unlocked: its adapter.json')
    dll = [f for f in m['files'] if f['p'] == 'dinput8.dll'][0]
    check(dll['k'] == 0x33, 'dinput8.dll is in the four combinations without the plugin layout')
    song = [f for f in m['files'] if f['p'] == 'RogueMercenaries/music/song.sngw'][0]
    check('k' not in song and song['z'] < song['s'], 'a file every combination has carries no mask, and packs')
    blobs_before = set(os.listdir(os.path.join(server, 'blobs')))
    check(len(blobs_before) == len({f['h'] for f in m['files']}), 'each distinct file is on the server once')

    # The same version again: nothing new goes up.
    log.clear()
    run('version', '0.3.9d', '--channel', 'tester', '--dist', dist, '--no-announce')
    check(any(l.startswith('0 file(s) to send') for l in log), 'publishing it again sends nothing')

    # Public releases; the newest five stay.
    for i, v in enumerate(['0.3.9', '0.3.9a', '0.3.9b', '0.3.9e', '0.3.10', '0.3.9f']):
        write_zips(dist, v, False, dll=f'MZ {v}'.encode())
        run('version', v, '--channel', 'public', '--dist', dist)
    ch = json.load(open(os.path.join(server, 'channels.json')))
    check(ch['public'] == ['0.3.10', '0.3.9f', '0.3.9e', '0.3.9b', '0.3.9a'], f'the public list keeps the newest five: {ch["public"]}')
    check(not os.path.exists(os.path.join(server, 'versions', '0.3.9.json')), 'the sixth one\'s manifest is gone')
    check(not os.path.exists(os.path.join(server, 'versions', '0.3.9.sig')), 'its signature too')
    check(all(signed(open(os.path.join(server, 'versions', f'{v}.json'), 'rb').read(),
                     open(os.path.join(server, 'versions', f'{v}.sig')).read().strip()) for v in ch['public']), 'each listed version is signed')
    gone = hashlib.sha256(b'MZ 0.3.9').hexdigest()
    check(gone not in os.listdir(os.path.join(server, 'blobs')), 'and its DLL, which no listed version has')
    check(hashlib.sha256(b'MZ 0.3.9a').hexdigest() in os.listdir(os.path.join(server, 'blobs')), 'a listed version keeps its DLL')

    # A tester build goes public under its own name: off the tester list.
    write_zips(dist, '0.3.9d', False, dll=b'MZ 0.3.9d public')
    run('version', '0.3.9d', '--channel', 'public', '--dist', dist)
    ch = json.load(open(os.path.join(server, 'channels.json')))
    check('0.3.9d' in ch['public'] and '0.3.9d' not in ch['tester'], 'a release replaces its tester build')
    check(json.load(open(os.path.join(server, 'versions', '0.3.9d.json')))['channel'] == 'public', 'its manifest is the release\'s')
    log.clear()
    check(run('version', '0.3.9d', '--channel', 'tester', '--dist', dist, '--no-announce') == 1, 'a released version cannot go back to testers')

    # Refusals.
    log.clear()
    check(run('version', '0.4', '--channel', 'public', '--dist', dist) == 1 and 'package the version first' in log[-1],
          'a version without its zips is refused')
    bad = os.path.join(dist, P.zip_name('0.5', False, 0))
    write_zips(dist, '0.5', False)
    with zipfile.ZipFile(bad, 'a') as z:
        z.writestr('../re5dx9.exe', b'evil')
    log.clear()
    check(run('version', '0.5', '--channel', 'public', '--dist', dist) == 1 and 'not a place' in log[-1],
          'a zip with a path outside the mod\'s places is refused')

    # The launcher and the packs.
    exe = os.path.join(tmp, 'RogueLauncher.exe')
    res = lambda v: 'ProductVersion'.encode('utf-16-le') + b'\0\0' + v.encode('utf-16-le') + b'\0\0'
    open(exe, 'wb').write(b'MZ' + b'\x00' * 4000 + res('0.1'))
    log.clear()
    check(run('launcher', '--exe', exe) == 1 and 'build the RogueLauncher target' in log[-1], 'an exe of another version than version.h is refused')
    open(exe, 'wb').write(b'MZ' + b'\x00' * 4000 + res(P.launcher_version()))
    check(run('launcher', '--exe', exe) == 0, 'the launcher goes up')
    ch = json.load(open(os.path.join(server, 'channels.json')))
    check(ch['launcher']['version'] == P.launcher_version() and ch['launcher']['h'] in os.listdir(os.path.join(server, 'blobs')),
          'channels.json names it')
    l = ch['launcher']
    check(signed(f"RogueLauncher 1\n{l['version']}\n{l['h']}\n{l['s']}\n", l.get('sig', '')), 'its version, hash and size are signed')
    mods = os.path.join(tmp, 'mods')
    weapons = json.load(open(os.path.join(ROOT, 'configs', 'weapons.json'), encoding='utf-8'))
    for n in weapons['named']:
        mm = n.get('mod')
        if mm:
            for f in mm['files']:
                d = os.path.join(mods, mm['drop_folder'] + ' download')
                os.makedirs(d, exist_ok=True)
                open(os.path.join(d, f['name']), 'wb').write(os.urandom(16)[:1] * f['size'])
    check(run('mods', '--from', mods) == 0, 'the weapon packs go up')
    ch = json.load(open(os.path.join(server, 'channels.json')))
    check(sorted(p['id'] for p in ch['mods']) == sorted(f'nexus-{i}' for i in P.PACKS_ALLOWED), 'every pack whose maker said yes')
    check(all(p['folder'].startswith('RogueMercenaries/mods/Weapons/') and P.safe_path(p['folder'] + '/' + f['p'])
              for p in ch['mods'] for f in p['files']), 'each goes in its mods\\Weapons folder')
    check(ch['launcher'] is not None and len(ch['public']) == 5, 'the packs leave the versions and the launcher alone')
    check(all(signed('RoguePack 1\n' + p['id'] + '\n' + p['folder'] + '\n' + ''.join(f"{f['p']}\n{f['h']}\n{f['s']}\n" for f in p['files']),
                     p.get('sig', '')) for p in ch['mods']), 'each pack\'s folder and files are signed')

    # No key: nothing goes up.
    real, P.SIGN_KEY = P.SIGN_KEY, os.path.join(tmp, 'no-key.pem')
    log.clear()
    before = open(os.path.join(server, 'channels.json'), 'rb').read()
    check(run('version', '0.3.9e', '--channel', 'public', '--dist', dist) == 1 and 'no signing key' in log[-1], 'without the key a send is refused')
    check(open(os.path.join(server, 'channels.json'), 'rb').read() == before, 'and the server is left as it was')
    P.SIGN_KEY = real

    # The server's own reader takes it.
    import subprocess
    js = ("import('./server/launcher/lib.mjs').then(l=>{const c=l.readChannels(JSON.parse(require('fs').readFileSync(process.argv[1],'utf8')));"
          "console.log(JSON.stringify([c.public.length,c.tester.length,!!c.launcher,c.mods.length]))})")
    out = subprocess.run(['node', '-e', js, os.path.join(server, 'channels.json')], cwd=ROOT, capture_output=True, text=True)
    check(out.stdout.strip() == f'[5,0,true,{len(P.PACKS_ALLOWED)}]', f'the server reads channels.json whole: {out.stdout.strip() or out.stderr[-200:]}')

# The server's list, read over SSH: a file not there is None, a failed read stops the publish.
class FakeSsh(P.SshRemote):
    def __init__(self, answer):
        self.answer = answer

    def run(self, cmd, data=None):
        if isinstance(self.answer, Exception):
            raise self.answer
        return self.answer


check(FakeSsh(P.NO_FILE.encode()).read('channels.json') is None, 'a channels.json not there reads as none')
check(FakeSsh(b'{"public":[]}').read('channels.json') == b'{"public":[]}', 'one there reads as it is')
try:
    P.read_channels(FakeSsh(P.PublishError('the server said: cat: Permission denied')))
    check(False, 'a failed read stops the publish')
except P.PublishError:
    check(True, 'a failed read stops the publish')

print(f'\n{len(FAILS)} failed' if FAILS else '\nall passed')
sys.exit(1 if FAILS else 0)
