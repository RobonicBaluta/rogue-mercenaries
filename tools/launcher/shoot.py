"""Screenshots of Rogue Launcher's window against a local server, to check its screens after a change (it opens the
window, never the game): python tools/launcher/shoot.py OUTDIR [play versions mods tools costumes enemies movement]

The real packages in dist/ (0.3.9b, 0.3.9a, 0.3.9 public; 0.3.9c, 0.3.9d tester; RL_DIST for another folder, such as the
main checkout's from a worktree) go to a local server with made-up news and the six weapon packs, signed with the real key
(this PC only). The environment picks the state: SIGNED=1 (signed in as a Beta Tester), INSTALL=<version> (installed
first), CHANNEL=public, OFFLINE=1 (no server), NOGAME=1 (no --game: the launcher looks for the game itself, read only),
CLICK=x,y (a click before the shot, in the window's pixels), WHEEL=n (n notches down
the page before it, negative up), NEXUSTEST=1 (the test build for Nexus: PASTE KEY), WAIT=seconds before the shot (4). The made-up game folder has
the repository's characters.json, economy.json, downloads.json and portraits (the MODS tabs' list); READY=<drop folder>;...
puts those costumes' files in its mods folder (empty files of their sizes).
"""
import ctypes, ctypes.wintypes as W, hashlib, json, os, shutil, subprocess, sys, tempfile, time, zlib
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, 'tools', 'launcher'))
import publish as P
from PIL import Image
EXE = os.path.join(ROOT, 'build', 'x64', 'Release', 'RogueLauncher.exe')
DIST = os.environ.get('RL_DIST', os.path.join(ROOT, 'dist'))
out = sys.argv[1]; os.makedirs(out, exist_ok=True)
tabs = sys.argv[2:] or ['play', 'versions', 'mods', 'tools']
tmp = tempfile.mkdtemp()
server, cache, game, data = (os.path.join(tmp, n) for n in ('server', 'cache', 'game', 'data'))
for d in (game, data, os.path.join(tmp, 'RogueMercenaries')): os.makedirs(d)
if not os.environ.get('NOGAME'):
    open(os.path.join(game, 're5dx9.exe'), 'wb').close()
    cfg = os.path.join(game, 'RogueMercenaries', 'configs')
    os.makedirs(cfg)
    for n in ('characters.json', 'economy.json', 'downloads.json'): shutil.copy(os.path.join(ROOT, 'configs', n), cfg)
    shutil.copytree(os.path.join(ROOT, 'configs', 'portraits'), os.path.join(cfg, 'portraits'))
    ready = [r for r in os.environ.get('READY', '').split(';') if r]
    for ch in json.load(open(os.path.join(ROOT, 'configs', 'characters.json'), encoding='utf-8'))['characters']:
        for s in ch.get('skins', []):
            m = s.get('mod') or {}
            if m.get('drop_folder') not in ready: continue
            for f in m.get('files', []):
                d = os.path.join(game, 'RogueMercenaries', 'mods', 'Skins', m['drop_folder'], s['id'])
                os.makedirs(d, exist_ok=True)
                with open(os.path.join(d, f['name']), 'wb') as fh: fh.truncate(f.get('size') or f['sizes'][0])
q = lambda *a: None
cache = os.path.join(ROOT, 'build', 'launcher', 'blobs')
P.main(['--local', server, '--cache', cache, 'version', '0.3.9b', '--channel', 'public', '--dist', DIST], say=q)
P.main(['--local', server, '--cache', cache, 'version', '0.3.9a', '--channel', 'public', '--dist', DIST], say=q)
P.main(['--local', server, '--cache', cache, 'version', '0.3.9', '--channel', 'public', '--dist', DIST], say=q)
P.main(['--local', server, '--cache', cache, 'version', '0.3.9c', '--channel', 'tester', '--dist', DIST, '--no-announce'], say=q)
P.main(['--local', server, '--cache', cache, 'version', '0.3.9d', '--channel', 'tester', '--dist', DIST, '--no-announce'], say=q)
ch = json.load(open(os.path.join(server, 'channels.json')))
packs = []
for i, (nm, au, guns, kinds) in enumerate([('AWP Costume', 'Sumintomoto', ['AWP'], ['rifle']),
    ('Cond3mned and verdugo7 Gun Pack', 'Cond3mned, Izacky, verdugo7', ['Laser Colt'], ['handgun']), ('M1911 Silenced', 'Knabsi', ['M1911 Silenced'], ['handgun']),
    ('RE4 VR Weapon Pack', 'kreed', ['Red9', 'Striker', 'Killer7', 'Blacktail', 'Chicago Typewriter', 'Matilda'], ['handgun', 'shotgun', 'magnum', 'handgun', 'smg', 'handgun']),
    ('Revelations Legendary Weapons Pack', 'doguin23', ['High Roller', 'Drake', 'Pale Rider', 'Muramasa'], ['smg', 'shotgun', 'magnum', 'rifle']),
    ('Super Weapon Pack', 'Angeltitilxyz', ['Broken Butterfly', 'Longshot', 'Thunderclap', 'SG-09 R', 'Revelations Handgun', 'Shorty'], ['magnum', 'rifle', 'launcher', 'handgun', 'handgun', 'shotgun'])]):
    b = (nm * 5000).encode(); h = hashlib.sha256(b).hexdigest(); open(os.path.join(server, 'blobs', h), 'wb').write(b)
    pk = {'id': f'nexus-{i}', 'name': nm, 'title': nm, 'author': au, 'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/196',
          'folder': f'RogueMercenaries/mods/Weapons/{nm}', 'guns': guns, 'kinds': kinds, 'files': [{'p': 'uWp11.arc', 'h': h, 's': len(b)}]}
    pk['sig'] = P.sign(P.pack_signed(pk))
    packs.append(pk)
ch['mods'] = packs
json.dump(ch, open(os.path.join(server, 'channels.json'), 'w'))
js = os.path.join(tmp, 's.mjs')
open(js, 'w').write("""import { makeServer } from 'file:///""" + ROOT.replace(os.sep, '/') + """/server/launcher/server.mjs';
const discord = { me: async () => null, member: async () => ({ roles: ['999'] }),
  messages: async () => [{ id: '1', content: '**0.3.9d** is out for Beta Testers: Nightmares, map pack 3 and Bonus Time online. Open Rogue Launcher and press UPDATE.', timestamp: '2026-12-17T10:00:00Z' },
                         { id: '2', content: 'Tester call: online Nightmares tonight, 20:00.', timestamp: '2026-12-16T18:00:00Z' }] };
const s = makeServer({ data: process.argv[2], publicUrl: 'http://127.0.0.1', clientId: '1', guild: '7', testerRole: '999', newsChannel: '8', discord, log: () => {} });
const port = await s.start(0); await s.refreshNews(); console.log('PORT ' + port);""")
if os.environ.get('SIGNED'):
    tok = hashlib.sha256(b'shot').hexdigest()
    os.makedirs(os.path.join(server, 'state'), exist_ok=True)
    json.dump({hashlib.sha256(tok.encode()).hexdigest(): {'id': '111', 'name': 'Grindin', 'created': int(time.time() * 1000), 'seen': int(time.time() * 1000)}},
              open(os.path.join(server, 'state', 'tokens.json'), 'w'))
    class BLOB(ctypes.Structure): _fields_ = [('cbData', W.DWORD), ('pbData', ctypes.POINTER(ctypes.c_char))]
    text = json.dumps({'token': tok, 'name': 'Grindin'}).encode()
    bi = BLOB(len(text), ctypes.cast(ctypes.create_string_buffer(text, len(text)), ctypes.POINTER(ctypes.c_char))); bo = BLOB()
    assert ctypes.windll.crypt32.CryptProtectData(ctypes.byref(bi), 'Rogue Launcher', None, None, None, 1, ctypes.byref(bo))
    open(os.path.join(data, 'account.bin'), 'wb').write(ctypes.string_at(bo.pbData, bo.cbData))
    json.dump({'channel': os.environ.get('CHANNEL', 'tester')}, open(os.path.join(data, 'settings.json'), 'w'))
if os.environ.get('OFFLINE'):
    class _N:
        def kill(self): pass
    node = _N(); url = 'http://127.0.0.1:9'
else:
    node = subprocess.Popen(['node', js, server], stdout=subprocess.PIPE, text=True)
    port = int(node.stdout.readline().split()[1])
    url = f'http://127.0.0.1:{port}'
if os.environ.get('INSTALL'):
    subprocess.run([EXE, '--cli', '--server', url, '--game', game, '--data', data, '--ignore-running', 'install', os.environ['INSTALL']], capture_output=True)
user32 = ctypes.windll.user32; gdi32 = ctypes.windll.gdi32
user32.SetProcessDPIAware()
for tab in tabs:
    args = [EXE, '--server', url, '--data', data, '--tab', tab] + ([] if os.environ.get('NOGAME') else ['--game', game])
    if os.environ.get('NEXUSTEST'): args.append('--nexus-test')
    p = subprocess.Popen(args)
    hwnd = 0
    for _ in range(50):
        time.sleep(0.2)
        hwnd = user32.FindWindowW('RogueLauncher', None)
        if hwnd: break
    time.sleep(float(os.environ.get('WAIT', '4')))
    if os.environ.get('WHEEL'):
        r0 = W.RECT(); user32.GetWindowRect(hwnd, ctypes.byref(r0))
        for _ in range(abs(int(os.environ['WHEEL']))):
            d = (-120 if int(os.environ['WHEEL']) > 0 else 120) & 0xFFFF
            user32.SendMessageW(hwnd, 0x020A, d << 16, ((r0.top + 300) << 16) | (r0.left + 300))
        time.sleep(0.5)
    if os.environ.get('CLICK'):
        cx, cy = (int(v) for v in os.environ['CLICK'].split(','))
        user32.SendMessageW(hwnd, 0x0201, 1, (cy << 16) | cx); user32.SendMessageW(hwnd, 0x0202, 0, (cy << 16) | cx)
        time.sleep(0.8)
    r = W.RECT(); user32.GetWindowRect(hwnd, ctypes.byref(r))
    w, h = r.right - r.left, r.bottom - r.top
    hdc = user32.GetWindowDC(hwnd); mdc = gdi32.CreateCompatibleDC(hdc); bmp = gdi32.CreateCompatibleBitmap(hdc, w, h)
    gdi32.SelectObject(mdc, bmp); user32.PrintWindow(hwnd, mdc, 2)
    class BIH(ctypes.Structure):
        _fields_ = [('biSize', W.DWORD), ('biWidth', W.LONG), ('biHeight', W.LONG), ('biPlanes', W.WORD), ('biBitCount', W.WORD), ('biCompression', W.DWORD),
                    ('biSizeImage', W.DWORD), ('biXPelsPerMeter', W.LONG), ('biYPelsPerMeter', W.LONG), ('biClrUsed', W.DWORD), ('biClrImportant', W.DWORD)]
    bih = BIH(ctypes.sizeof(BIH), w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
    buf = ctypes.create_string_buffer(w * h * 4)
    gdi32.GetDIBits(mdc, bmp, 0, h, buf, ctypes.byref(bih), 0)
    Image.frombuffer('RGBA', (w, h), buf, 'raw', 'BGRA', 0, 1).convert('RGB').save(os.path.join(out, f'{tab}.png'))
    print(tab, w, h)
    user32.PostMessageW(hwnd, 0x0010, 0, 0)
    p.wait(timeout=20)
node.kill()
