#!/usr/bin/env python3
"""python tools/launcher/test_e2e.py [--dist DIR] [--exe PATH]: Rogue Launcher from end to end, on this PC, nothing sent out.

The real packages of a public version and a tester build (dist/, default 0.3.9b and 0.3.9d) are published into a folder
(publish.py --local); the launcher's server runs on it (server/launcher/server.mjs, a made-up Discord that knows one Beta
Tester); RogueLauncher.exe --cli installs into a made-up game folder. After each step the folder is compared with the
package that step stands for, file by file: a fresh install, an update, each switch, a repair, PUT BACK, a by-hand install
taken over, a weapon pack in and out. Needs node and the built exe (build/x64/Release/RogueLauncher.exe)."""
import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile
import zlib
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import publish as P  # noqa: E402

ROOT = P.ROOT
FAILS = []
TOKEN = 'ab' * 32
SKIP = {'re5dx9.exe', 'RogueMercenaries/launcher.json'}


def check(ok, what):
    print(('ok   ' if ok else 'FAIL ') + what, flush=True)
    if not ok:
        FAILS.append(what)


def folder(game):
    out = {}
    for d, _, names in os.walk(game):
        for n in names:
            full = os.path.join(d, n)
            rel = os.path.relpath(full, game).replace(os.sep, '/')
            if rel not in SKIP:
                out[rel] = open(full, 'rb').read()
    return out


def same(game, want, what):
    have = folder(game)
    extra = sorted(set(have) - set(want))
    missing = sorted(set(want) - set(have))
    differ = sorted(p for p in want if p in have and have[p] != want[p])
    ok = not extra and not missing and not differ
    detail = '' if ok else f' (extra {extra[:3]}, missing {missing[:3]}, differ {differ[:3]})'
    check(ok, what + detail)


SERVER_JS = r"""
import { makeServer } from './server/launcher/server.mjs';
const roles = { '111': ['999'] };
const discord = {
  me: async () => null,
  member: async (_g, id) => (roles[id] ? { roles: roles[id] } : null),
  messages: async () => [{ id: '1', content: 'Test news', timestamp: '2026-12-17T10:00:00Z' }],
};
const s = makeServer({ data: process.argv[2], publicUrl: 'http://127.0.0.1', clientId: '1', guild: '7', testerRole: '999',
  newsChannel: '8', deskKeySha: '', discord, log: () => {} });
const port = await s.start(0);
console.log('PORT ' + port);
"""


def movement(cli, game, tmp):
    """Only stand-ins here. Use the shipped list with the digest of our test ZIP."""
    root = Path(game)
    cfg = root / 'RogueMercenaries/configs'
    mods = root / 'RogueMercenaries/mods'
    cfg.mkdir(parents=True, exist_ok=True)
    for name in ('characters.json', 'economy.json'):
        shutil.copyfile(Path(ROOT, 'configs', name), cfg / name)
    downloads = json.loads(Path(ROOT, 'configs/downloads.json').read_text(encoding='utf-8'))
    fix = 'RE5EnhancedMovement_FpsFix.dll'
    archive = Path(tmp, 'fix.zip')
    with zipfile.ZipFile(archive, 'w') as z:
        z.writestr(fix, b'stand-in')
    item = next(d for d in downloads['downloads'] if d['folder'] == 'EM FPS Fix')
    item['sha256'] = hashlib.sha256(archive.read_bytes()).hexdigest()
    (cfg / 'downloads.json').write_text(json.dumps(downloads), encoding='utf-8')
    wrong = Path(tmp, 'wrong.zip')
    with zipfile.ZipFile(wrong, 'w') as z:
        z.writestr(fix, b'other file')
    check(cli('take', 'EM FPS Fix', str(wrong))[0] == 4 and wrong.exists(), 'wrong fix with the right DLL name stays outside mods')
    check(cli('take', 'EM FPS Fix', str(archive))[0] == 0 and not archive.exists(), 'unpack the FPS fix independently')
    check('EM FPS Fix  needs Enhanced Movement' in cli('mods')[1], 'fix alone needs EM')
    base = mods / 'Enhanced Movement/EM 4.0/plugins/RE5EnhancedMovement.dll'
    base.parent.mkdir(parents=True)
    base.write_bytes(b'base')
    check('EM FPS Fix  ready (EM FPS Fix)' in cli('mods')[1], 'fix ready with the base in mods')
    loose = root / 'plugins/A/RE5EnhancedMovement.dll'
    nested = root / 'plugins/B/plugins/RE5EnhancedMovement.dll'
    for path in (loose, nested):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(b'base')
    check('Enhanced Movement  ready elsewhere (plugins\\B\\plugins)' in cli('mods')[1], 'nested plugin loads before loose fallback')
    manual = root / 'plugins/plugins' / fix
    manual.parent.mkdir(parents=True, exist_ok=True)
    manual.write_bytes(b'manual')
    check('EM FPS Fix  ready elsewhere (plugins\\plugins)' in cli('mods')[1], 'manual copy takes priority over the launcher copy')
    check(cli('drop', 'EM FPS Fix')[0] == 0 and manual.read_bytes() == b'manual' and base.read_bytes() == b'base'
          and not list((mods / 'EM FPS Fix').rglob(fix)), 'remove only the managed fix')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--dist', default=os.path.join(ROOT, 'dist'))
    ap.add_argument('--exe', default=os.path.join(ROOT, 'build', 'x64', 'Release', 'RogueLauncher.exe'))
    ap.add_argument('--public', default='0.3.9b')
    ap.add_argument('--tester', default='0.3.9d')
    a = ap.parse_args()
    if not os.path.exists(a.exe):
        print(f'no launcher at {a.exe}: build RogueLauncher first')
        return 2
    if not os.path.exists(P.SIGN_KEY):
        print(f'no signing key at {P.SIGN_KEY}: the launcher takes only what the real key signed (run this on the desk\'s PC)')
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        server, cache, game, data = (os.path.join(tmp, n) for n in ('server', 'cache', 'game', 'data'))
        mod_data = os.path.join(tmp, 'RogueMercenaries')  # the launcher's data folder's sibling: the mod's own, made up
        for d in (game, data, mod_data):
            os.makedirs(d)
        open(os.path.join(game, 're5dx9.exe'), 'wb').close()
        open(os.path.join(mod_data, 'profile.json'), 'w').write('{"credits": 1}')
        say = lambda *_: None
        t = time.time()
        check(P.main(['--local', server, '--cache', cache, 'version', a.public, '--channel', 'public', '--dist', a.dist], say=say) == 0,
              f'{a.public} published')
        check(P.main(['--local', server, '--cache', cache, 'version', a.tester, '--channel', 'tester', '--dist', a.dist, '--no-announce'],
                     say=say) == 0, f'{a.tester} published ({time.time() - t:.0f} s)')
        # A small weapon pack of its own.
        pack = b'pack file ' * 1000
        h = hashlib.sha256(pack).hexdigest()
        z = zlib.compress(pack, 9)
        open(os.path.join(server, 'blobs', h), 'wb').write(z)
        ch = json.load(open(os.path.join(server, 'channels.json')))
        ch['mods'] = [{'id': 'test-pack', 'name': 'Test Pack', 'title': 'Test Pack', 'author': 'tests', 'url': 'https://www.nexusmods.com/x',
                       'folder': 'RogueMercenaries/mods/Weapons/Test Pack', 'guns': ['Red9'], 'files': [{'p': 'uWp99.arc', 'h': h, 's': len(pack), 'z': len(z)}]}]
        ch['mods'][0]['sig'] = P.sign(P.pack_signed(ch['mods'][0]))
        # The same pack with its folder moved after signing: a server's own change, never offered.
        forged = json.loads(json.dumps(ch['mods'][0]))
        forged.update(id='forged-pack', folder='RogueMercenaries/mods/Weapons/Forged')
        ch['mods'].append(forged)
        # A newer launcher, signed: the window would take it (the CLI only says so).
        exe_blob = b'MZ a newer launcher'
        ch['launcher'] = {'version': '99.0', 'h': hashlib.sha256(exe_blob).hexdigest(), 's': len(exe_blob)}
        ch['launcher']['sig'] = P.sign(P.launcher_signed(ch['launcher']))
        json.dump(ch, open(os.path.join(server, 'channels.json'), 'w'))
        os.makedirs(os.path.join(server, 'state'), exist_ok=True)
        now = int(time.time() * 1000)
        json.dump({hashlib.sha256(TOKEN.encode()).hexdigest(): {'id': '111', 'name': 'Tess', 'created': now, 'seen': now}},
                  open(os.path.join(server, 'state', 'tokens.json'), 'w'))

        js = os.path.join(tmp, 'server.mjs')
        open(js, 'w').write(SERVER_JS.replace("'./server/launcher/server.mjs'", json.dumps('file:///' + os.path.join(ROOT, 'server', 'launcher', 'server.mjs').replace(os.sep, '/'))))
        node = subprocess.Popen(['node', js, server], stdout=subprocess.PIPE, text=True)
        try:
            port = int(node.stdout.readline().split()[1])
            url = f'http://127.0.0.1:{port}'

            def cli(*args, token=False):
                cmd = [a.exe, '--cli', '--server', url, '--game', game, '--data', data, '--ignore-running', *args]
                if token:
                    cmd += ['--token', TOKEN]
                r = subprocess.run(cmd, capture_output=True, text=True, timeout=600)
                return r.returncode, r.stdout

            def zipped(version, tester, kind):
                return P.read_zip(os.path.join(a.dist, P.zip_name(version, tester, kind)))

            code, out = cli('status')
            check(code == 0 and f'public {a.public}' in out and '(1 for Beta Testers)' in out, 'status: the public list, the tester build hidden')
            if code != 0 or f'public {a.public}' not in out:
                print(out)

            code, out = cli('install', a.public)
            check(code == 0, f'install {a.public}: {out.strip().splitlines()[-1] if out.strip() else code}')
            same(game, zipped(a.public, False, 0), f'the folder is {a.public}\'s package, byte for byte')
            code, out = cli('check')
            check(code == 0 and 'all ' in out, 'check: every file as the version has it')

            econ = os.path.join(game, *P.ECON.split('/'))
            open(econ, 'ab').write(b' ')
            code, out = cli('check')
            check(code == 3 and 'economy.json' in out, 'check: a changed file is found')

            code, out = cli('install', a.tester, '--unlocked')
            check(code != 0 and 'Beta Tester' in out, 'a tester build without a sign-in is refused')
            code, out = cli('install', a.tester, '--unlocked', token=True)
            check(code == 0, f'install {a.tester} unlocked as a Beta Tester')
            same(game, zipped(a.tester, True, 1), f'the folder is {a.tester}-TesterBuild-unlocked\'s package')
            check(any(n for n in os.listdir(os.path.join(data, 'progress'))), 'a progress copy was made first')

            code, out = cli('install', a.tester, '--unlocked', '--plugin', token=True)
            import re
            got = re.search(r'plan: (\d+) to download \(([\d.]+) (KB|MB)\)', out)
            check(code == 0 and got and got.group(3) == 'KB', f'the plugin layout: only its own few small files come down ({got.group(0) if got else out})')
            same(game, zipped(a.tester, True, 3), 'the folder is the unlocked plugin package (no dinput8.dll)')

            code, out = cli('install', a.tester, '--fanmaps', token=True)
            want = P.derive_fan(zipped(a.tester, True, 0), True)
            same(game, want, 'fan maps on: the package with economy.json on, the pictures and the Maps notes')

            code, out = cli('putback')
            check(code == 0, 'PUT BACK')
            same(game, zipped(a.tester, True, 3), 'put back: the unlocked plugin package again')

            # A ZIP copied in by hand over it: taken over by the next install.
            for p, d in zipped(a.public, False, 0).items():
                full = os.path.join(game, *p.split('/'))
                os.makedirs(os.path.dirname(full), exist_ok=True)
                open(full, 'wb').write(d)
            code, out = cli('status')
            check(f'installed {a.public}' in out and 'by hand' in out, f'a by-hand {a.public} is recognised: {out.splitlines()[2] if len(out.splitlines()) > 2 else out}')
            code, out = cli('install', a.tester, token=True)
            want = zipped(a.tester, True, 0)
            have = folder(game)
            check(code == 0 and all(have.get(p) == d for p, d in want.items()), f'the by-hand install taken over by {a.tester}')

            # Another mod's dinput8.dll.
            open(os.path.join(game, 'dinput8.dll'), 'wb').write(b'MZ another mod')
            code, out = cli('status')
            check("another mod's dinput8.dll" in out, 'another mod\'s dinput8.dll is seen')

            code, out = cli('pack', 'test-pack')
            packed = os.path.join(game, 'RogueMercenaries', 'mods', 'Weapons', 'Test Pack', 'uWp99.arc')
            check(code == 0 and open(packed, 'rb').read() == pack, 'a weapon pack goes in its folder')
            code, out = cli('unpack', 'test-pack')
            check(code == 0 and not os.path.exists(packed), 'and comes out again')

            code, out = cli('pack', 'forged-pack')
            check(code != 0 and 'no such pack' in out, 'a pack changed after it was signed is not offered')

            code, out = cli('copies')
            check(code == 0 and 'before installing' in out, 'the progress copies are listed')

            code, out = cli('launcher')
            check(code == 0 and 'launcher 99.0 signed, newer' in out, f'the server\'s newer launcher is signed: {out.strip()}')

            # A file the server never listed is not served, and a broken blob is refused.
            blob = os.path.join(server, 'blobs', [f for f in json.load(open(os.path.join(server, 'versions', f'{a.public}.json')))['files']
                                                  if f['p'] == 'modinfo.ini'][0]['h'])
            open(blob, 'wb').write(b'broken')
            shutil.rmtree(os.path.join(data, 'cache'), ignore_errors=True)
            before = folder(game)
            code, out = cli('install', a.public)
            check(code != 0 and 'broken' in out, f'a broken download is refused: {out.strip().splitlines()[-1] if out.strip() else ""}')
            check(folder(game) == before, 'and the folder is left as it was')

            # What the server changes after publish.py signed it is refused: a version's list, the launcher.
            shutil.rmtree(os.path.join(data, 'cache'), ignore_errors=True)
            man = os.path.join(server, 'versions', f'{a.public}.json')
            text = open(man, 'rb').read()
            open(man, 'wb').write(text.replace(b'"files"', b'"files" ', 1))
            ch = json.load(open(os.path.join(server, 'channels.json')))
            ch['launcher']['s'] += 1
            json.dump(ch, open(os.path.join(server, 'channels.json'), 'w'))
            time.sleep(2.5)  # the server reads channels.json again after 2 s
            code, out = cli('install', a.public)
            check(code != 0 and 'not signed by Rogue Mercenaries' in out, f'a version\'s list changed after signing is refused: {out.strip().splitlines()[-1] if out.strip() else ""}')
            check(folder(game) == before, 'and the folder is left as it was')
            open(man, 'wb').write(text)
            os.remove(os.path.join(server, 'versions', f'{a.public}.sig'))
            json.dump(ch, open(os.path.join(server, 'channels.json'), 'w'))
            time.sleep(2.5)
            code, out = cli('install', a.public)
            check(code != 0 and 'not signed by Rogue Mercenaries' in out, 'a version\'s list with no signature is refused')
            code, out = cli('launcher')
            check(code == 3 and 'not signed' in out, f'a launcher whose size changed after signing is not taken: {out.strip()}')

            # The lists name another mod's dinput8.dll as 0.3.9b's: only that version's signed list would make it ours.
            open(os.path.join(game, 'dinput8.dll'), 'wb').write(b'MZ another mod')
            m = json.loads(text)
            m['dll'] = hashlib.sha256(b'MZ another mod').hexdigest()
            open(man, 'w').write(json.dumps(m))
            json.dump(ch, open(os.path.join(server, 'channels.json'), 'w'))
            time.sleep(2.5)
            code, out = cli('status')
            check("another mod's dinput8.dll" in out, f'the server calling another mod\'s dinput8.dll ours is not believed: {out.splitlines()[2] if len(out.splitlines()) > 2 else out}')
            movement(cli, game, tmp)
        finally:
            node.kill()
    print(f'\n{len(FAILS)} failed' if FAILS else '\nall passed')
    return 1 if FAILS else 0


if __name__ == '__main__':
    sys.exit(main())
