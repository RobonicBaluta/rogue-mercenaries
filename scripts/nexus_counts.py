"""The numbers the Nexus page's images and description show, counted from the configs.

    python scripts/nexus_counts.py

Before a public release, compare them with the images (build/nexus-art/parts/body.html, rendered by
build/nexus-art/parts/render.sh into dist/nexus-images) and the description; re-render the images whose numbers changed.
How each is counted (2026-12-09, as the images count them):
  arenas      maps.json maps without "rotation": false (boss arenas included)
  bosses      maps.json maps with a "boss"
  guns        weapons.json weapons + the named guns that need no mod (named without needs_mod)
  characters  characters.json minus the developer's Tester
  skins       every skin of those characters (mod skins included)
  perks       perks.json style, supply and support perks (run-only ones from the "?" stops included)
"""
import json
import os

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'configs')


def load(name):
    with open(os.path.join(ROOT, name), encoding='utf-8') as f:
        return json.load(f)


def main():
    maps = load('maps.json')['maps']
    chars = [c for c in load('characters.json')['characters'] if c['id'] != 'tester']
    perks = load('perks.json')['perks']
    weapons = load('weapons.json')
    stops = load('stops.json')
    named = weapons.get('named', [])
    named_free = [n for n in named if not n.get('needs_mod')]
    skins = [s for c in chars for s in c['skins']]
    mod_skins = [s for s in skins if s.get('mod')]
    curse_kinds = {p['name'].split(':')[0] for p in perks if p['category'] == 'curse'}
    rows = [
        ('arenas', sum(1 for m in maps if m.get('rotation', True) is not False)),
        ('bosses', sum(1 for m in maps if m.get('boss'))),
        ('guns', len(weapons['weapons']) + len(named_free)),
        ('  named guns without a mod', len(named_free)),
        ('  unique guns with weapon mods', len(named) - len(named_free)),
        ('  weapon mod pages', len({n['mod']['url'] for n in named if n.get('mod')})),
        ('characters', len(chars)),
        ('skins', len(skins)),
        ('  skins wearing a costume mod', len(mod_skins)),
        ('  costume mod pages', len({s['mod']['url'] for s in mod_skins})),
        ('perks', sum(1 for p in perks if p['category'] in ('style', 'supply', 'support'))),
        ('  only from a "?" stop', sum(1 for p in perks if p.get('run_only'))),
        ('"?" stops', len(stops['stops'])),
        ('curses', len(curse_kinds)),
        ('style missions', len(load('missions.json').get('missions', []))),
    ]
    for name, n in rows:
        print(f'{name:34} {n}')


if __name__ == '__main__':
    main()
