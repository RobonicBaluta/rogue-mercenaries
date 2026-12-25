"""Asks Nexus for files newer than configs/downloads.json knows (the launcher's "A NEWER FILE IS ON ITS PAGE" dot).

    python scripts/downloads_check.py          every Nexus line: its MAIN and UPDATE files that are not in known[]

A new file is checked by hand (download it, compare its .arc names and sizes with the costume's config), then the line
moves to it (nexus.file, file, size, archive) and its id goes into known[], or only into known[] when the old file is still
the one the config's sizes come from. Nexus's public GraphQL needs no key. Nothing is sent but the mod ids.
"""
import json, os, sys, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    cfg = json.load(open(os.path.join(ROOT, 'configs', 'downloads.json'), encoding='utf-8'))
    lines = [d for d in cfg['downloads'] if d.get('nexus')]
    mods = sorted({d['nexus']['mod'] for d in lines})
    query = '{' + ' '.join(f'm{m}: modFiles(modId: {m}, gameId: {cfg["nexus_game_id"]}) {{ fileId name version category size }}' for m in mods) + '}'
    req = urllib.request.Request('https://api.nexusmods.com/v2/graphql', data=json.dumps({'query': query}).encode(),
                                 headers={'Content-Type': 'application/json', 'User-Agent': 'rm-downloads-check/1.0'})
    data = json.load(urllib.request.urlopen(req, timeout=30)).get('data') or {}
    newer = 0
    for d in lines:
        n = d['nexus']
        for f in data.get(f'm{n["mod"]}') or []:
            if f.get('category') in ('MAIN', 'UPDATE') and f.get('fileId') not in n['known']:
                newer += 1
                print(f'{d["kind"]}:{d["folder"]}  mod {n["mod"]}: file {f["fileId"]} "{f.get("name")}" {f.get("version") or ""} '
                      f'({f.get("size")} KB, {f["category"]}) is newer than its known {n["known"]}')
    missing = [m for m in mods if f'm{m}' not in data]
    if missing: print('no answer for mods', missing)
    print(f'{newer} newer file(s) on {len(mods)} pages')
    return 1 if newer or missing else 0


if __name__ == '__main__':
    sys.exit(main())
