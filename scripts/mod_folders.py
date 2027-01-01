#!/usr/bin/env python3
"""The mods folder as the package ships it (the user, 2026-12-01: "a clear way for people to add the mods, the weapon ones
too, maybe with already created directories where they only have to drop the zips? and some info").

  python scripts/mod_folders.py OUT_MODS_DIR [ECONOMY_JSON]

Writes OUT_MODS_DIR/HOW TO ADD MODS.txt, a folder for each supported download under Skins/, Weapons/, Enemies/ and Maps/ (the content's
drop_folder) with a note in it (PUT THE DOWNLOAD HERE.txt: its page, the file to get, what it adds), and Custom/ for the
player's own guns (its README). ECONOMY_JSON: the package's own (a release that holds the fan-made maps back has them off
there, and gets no Maps folder and no word of them). The game unpacks a download dropped in its folder (mod.cpp StartUnpacks) and finds the files
anywhere in the mods folder. Text files with Windows line endings, ASCII.
"""
import json
import os
import sys
import textwrap

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOTE = 'PUT THE DOWNLOAD HERE.txt'
WIDTH = 88

UNPACK = ('Either put the download into this folder as it is (.zip, .rar or .7z), or extract it here yourself. '
          'Rogue Mercenaries unpacks an archive when the game starts, a .zip, .rar or .7z alike, on Windows and on a Steam '
          'Deck, and finds the needed files anywhere below this folder.')


def para(text):
    return textwrap.fill(text, WIDTH)


def write(path, lines):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    text = '\n'.join(lines).rstrip('\n') + '\n'
    text.encode('ascii')  # the notes are plain ASCII
    with open(path, 'w', encoding='ascii', newline='\r\n') as f:
        f.write(text)


def page_lines(mod):
    lines = [f"{mod['name']}" + (f", by {mod['author']}" if mod.get('author') else ''), f"Its page: {mod['url']}"]
    nexus = 'nexusmods.com' in mod['url']
    where = 'On its Files tab, get: ' if nexus else 'On its page, get: '
    button = ' (the Manual download button)' if nexus else ''
    if mod.get('download'):
        lines.append(para(f"{where}{mod['download']}{button}. Another file or version may not work: the game takes its "
                          f"files only at their exact size."))
    else:
        lines.append(f'Get its main file{button}.')
    return lines


def main():
    out = sys.argv[1]
    chars = json.load(open(os.path.join(ROOT, 'configs', 'characters.json'), encoding='utf-8'))
    weapons = json.load(open(os.path.join(ROOT, 'configs', 'weapons.json'), encoding='utf-8'))
    economy = json.load(open(sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, 'configs', 'economy.json'), encoding='utf-8'))
    guns = {w['id']: w for w in weapons['weapons']}

    # One folder a download: the skins (and guns) that share one share its folder.
    skins, packs = {}, {}
    for ch in chars['characters']:
        for s in ch.get('skins', []):
            m = s.get('mod')
            if m:
                skins.setdefault(m['drop_folder'], {'mod': m, 'adds': []})['adds'].append((ch['name'], s['name']))
    for n in weapons.get('named', []):
        m = n.get('mod')
        if m:
            packs.setdefault(m['drop_folder'], {'mod': m, 'adds': []})['adds'].append(n)

    for folder, d in sorted(skins.items()):
        adds = [f"- {who}'s {what} skin." for who, what in d['adds']]
        lines = page_lines(d['mod']) + ['', para(UNPACK), '', 'It adds:'] + adds + [
            '', para('Nothing in the game\'s own folders changes: the game reads these files in place of its own while the '
                     'skin is worn. Some skins open as you play: the SKINS screen says how, and it marks a skin whose mod '
                     'is found.')]
        write(os.path.join(out, 'Skins', folder, NOTE), lines)

    for folder, d in sorted(packs.items()):
        adds = []
        for n in d['adds']:
            base = guns[n['base']]['name']
            when = 'only with this mod' if n.get('needs_mod') else 'without the mod too, in its base gun\'s look'
            adds.append(para(f"- {n['name']} (on the {base}): {n['description']} Comes {when}.").replace('\n', '\n  '))
        lines = page_lines(d['mod']) + ['', para(UNPACK), '', 'It adds these named guns to your runs:'] + adds + [
            '', para('Nothing in the game\'s own folders changes: the game reads the gun\'s files in place of its base '
                     'gun\'s while a run holds it, and shows its own picture.')]
        write(os.path.join(out, 'Weapons', folder, NOTE), lines)

    # The enemies from the mods folder (economy.json enemy_mods; the New Enemies workshop, 2026-12-12): one folder each.
    enemies = [m for m in economy.get('enemy_mods', []) if m.get('mod')]
    for m in enemies:
        bases = ', '.join(m['bases'])
        kind = ('a heavyweight of its own: a champion, a big one breaking in, or (from Ascension 6) a band\'s heavyweight'
                if m.get('heavy', True) else 'a variant of the enemy it dresses, in the arenas where it plays')
        lines = page_lines(m['mod']) + ['', para(UNPACK), '', 'It adds:',
                                        para(f"- {m['name']}: {kind}. {m.get('text', '')}").replace('\n', '\n  '), '',
                                        para('Nothing in the game\'s own folders changes: in the arenas where it plays, the game '
                                             f'reads every .arc in this folder in place of its own ({bases}); the other arenas keep '
                                             'the game\'s look. Offline runs only, never a daily run. MOD SETTINGS says how many '
                                             'enemy mods are found, and the run\'s end names the ones you met and their makers.')]
        write(os.path.join(out, 'Enemies', m['mod']['drop_folder'], NOTE), lines)

    # Project Bingo (economy.json project_bingo, desk project-bingo-re4-enemies, 2026-12-15): one rule, its download here.
    bingo = economy.get('project_bingo', {})
    if bingo.get('enabled') and bingo.get('mod'):
        m = bingo['mod']
        lines = [f"{m['name']}, by {', '.join(m['credits'])}", f"Its page: {m['url']}",
                 'On its Files tab, get its main file, RE4 Enemies V3 (the Manual download button); V2 works too.', '',
                 para('Put the download into this folder as it is (.zip, .rar or .7z), or extract it here yourself. That is all: '
                      'nothing goes into the game\'s own folders, and the MT Framework Extender its page asks for is not needed '
                      'here: Rogue Mercenaries starts the mod itself, from here. It unpacks the download when the game starts '
                      'and starts the mod from the next start on (so start the game twice the first time).'), '',
                 para('To see that it works: MOD SETTINGS has a line for it, PROJECT BINGO RUNNING. When something is missing, '
                      'that line says what, and the one thing to do about it.'), '',
                 'It adds, in runs that are no daily or style run (online too, when both players have the same version):',
                 '  - Los Iluminados: an arena of Zealots and their Leaders, paying half as much again.',
                 '  - the Bella Sisters, who break into an arena together.',
                 '  - El Gigante, one of the bosses of arena 8, out on the Savanna.', '',
                 para('The Zealots need the 4GB Patch on re5dx9.exe (a free tool, ntcore.com): their files do not fit in the '
                      'memory the game may use without it. The Sisters and El Gigante come without it when there is room.')]
        write(os.path.join(out, 'Enemies', m['drop_folder'], NOTE), lines)

    # The fan-made maps (economy.json fan_maps; the New Maps and Arenas workshop, 2026-12-15): one folder a download.
    fan = economy.get('fan_maps', {})
    maps = {}
    for m in fan.get('known', []) if fan.get('enabled') else []:
        maps.setdefault(m['mod']['drop_folder'], {'mod': m['mod'], 'adds': []})['adds'].append(m)
    patch = ('A big map needs the 4GB Patch on re5dx9.exe (a free tool, ntcore.com): its files do not fit in the memory the '
             'game may use without it. MOD SETTINGS has a FAN MAPS line: it says which maps were found and which wait for '
             'the patch.')
    for folder, d in sorted(maps.items()):
        adds = [f"- {m['name']}" + (', where Los Iluminados fight when Project Bingo is there.' if m.get('cult') else '.') for m in d['adds']]
        lines = page_lines(d['mod']) + ['', para(UNPACK + ' Maps are read as the game starts: after it has unpacked one, '
                                                 'close the game and start it once more.'), '',
                                        'It adds to your runs:'] + [para(a).replace('\n', '\n  ') for a in adds] + [
            '', para('It is an arena of its own, beside the stage its maker made it over: nothing in the game\'s own folders '
                     'changes, and the game\'s own stage stays. Offline runs only, never a daily run or a style run.'),
            '', para(patch)]
        write(os.path.join(out, 'Maps', folder, NOTE), lines)

    # Enhanced Movement (plugin_mods.h; the user, 2026-12-04: "how do I make it so people understand easily what to do and
    # that it works"): one rule, its download here, like a skin's.
    em = ['Enhanced Movement, by Nutelcio',
          'Its page: https://www.nexusmods.com/residentevil5goldedition/mods/1142',
          'On its Files tab, get its main file, ENHANCED MOVEMENT (the Manual download button).', '',
          para('Put the download into this folder as it is (.zip, .rar or .7z), or extract it here yourself. That is all: '
               'nothing goes into the game\'s own folders, not its dinput8.dll, not its plugins or nativePC_MT folders. '
               'Rogue Mercenaries unpacks it when the game starts, starts Enhanced Movement from here from the next start '
               'on (so start the game twice the first time), and the game reads its moves from here.'), '',
          para('To see that it works: the Rogue menu\'s MOD SETTINGS has a line for it, ENHANCED MOVEMENT RUNNING, and the '
               'game\'s OPTIONS menu has its own page. When something is missing, that line says what, and the one thing '
               'to do about it.'), '',
          para('Installed already the way its own page says (its files in the game folder)? That works too, and the line '
               'says RUNNING: you do not need it here as well.')]
    write(os.path.join(out, 'Enhanced Movement', NOTE), em)

    write(os.path.join(out, 'EM FPS Fix', NOTE), [
        'EM FPS Fix by Crystal-Shadow (optional, requires Enhanced Movement)',
        'https://www.nexusmods.com/residentevil5goldedition/mods/1391?tab=files&file_id=3392', '',
        para('Put the ZIP here and start the game twice, or use MODS > MOVEMENT in Rogue Launcher. '
             'The fix starts after Enhanced Movement. It was made for Enhanced Movement 4.0.'), '',
        para('Check RE5EnhancedMovement_FpsFix.log beside the unpacked DLL or in %TEMP%. '
             'ON means the fix is working. OFF gives the reason it stopped.')])

    how = ['ADDING MODS TO ROGUE MERCENARIES', '',
           para('Rogue Mercenaries can use these mods from other creators: costumes (skins), gun models and Enhanced '
                'Movement. Each has a folder here, made for its download:'), '',
           '  Skins\\<name>\\        a costume',
           '  Weapons\\<name>\\      a gun pack',
           '  Enemies\\<name>\\      an enemy (it plays in some arenas of a run)',
           *(['  Maps\\<name>\\         a fan-made map (an arena of its own in your runs)'] if maps else []),
           '  Enhanced Movement\\   Enhanced Movement by Nutelcio (the note in it says how)',
           '  EM FPS Fix\\          optional FPS fix for Enhanced Movement by Crystal-Shadow',
           '  Custom\\              your own guns (see the README in it)',
           '  Motions\\             your own animation edits (see the README in it)', '',
           para('1. Open the mod\'s folder and read the note in it: it says which page and which file to get.'),
           para('2. Download that file (the Manual download button on its Files tab). Put the archive into its folder as it is, '
                'or extract the download into that folder yourself.'),
           para('3. Start the game. Rogue Mercenaries unpacks any archive and finds the files. The SKINS screen marks a skin\'s '
                'mod as found; a gun pack\'s guns start to come in runs.'), '',
           *([para('A fan-made map not listed here works too: make a folder for it in Maps and put its download there. It has '
                   'to be one that takes the place of a Mercenaries stage (its file is s400.arc to s407.arc), and its name in '
                   'the game is its download\'s. ' + patch), ''] if maps else []),
           para('A .zip, .rar or .7z unpacks alike, on Windows and on a Steam Deck. A mod you already installed another '
                'way is found too: unzipped anywhere in this mods folder, or put into the game\'s own folders by a mod '
                'manager.'), '',
           'SKINS']
    for folder, d in sorted(skins.items()):
        m = d['mod']
        how.append(f"  {folder}: {m['name']}" + (f" by {m['author']}" if m.get('author') else ''))
    how += ['', 'WEAPONS']
    for folder, d in sorted(packs.items()):
        m = d['mod']
        names = ', '.join(n['name'] for n in d['adds'])
        by = '' if m['author'].lower() in m['name'].lower() else f" by {m['author']}"
        how.append(para(f"  {folder}: {m['name']}{by} ({names})").replace('\n', '\n    '))
    how += ['', 'ENEMIES']
    for m in enemies:
        mod = m['mod']
        how.append(para(f"  {mod['drop_folder']}: {mod['name']} by {mod['author']} ({m['name']})").replace('\n', '\n    '))
    how += ['', 'MAPS'] if maps else []
    for folder, d in sorted(maps.items()):
        names = ', '.join(m['name'] for m in d['adds'])
        how.append(para(f"  {folder}: {d['mod']['name']} by {d['mod']['author']} ({names})").replace('\n', '\n    '))
    write(os.path.join(out, 'HOW TO ADD MODS.txt'), how)

    custom = os.path.join(ROOT, 'installer', 'custom_guns_readme.txt')
    if os.path.exists(custom):
        write(os.path.join(out, 'Custom', 'README.txt'), open(custom, encoding='ascii').read().splitlines())
    else:
        os.makedirs(os.path.join(out, 'Custom'), exist_ok=True)
    motions = os.path.join(ROOT, 'installer', 'motion_edits_readme.txt')
    if os.path.exists(motions):
        write(os.path.join(out, 'Motions', 'README.txt'), open(motions, encoding='ascii').read().splitlines())
    else:
        os.makedirs(os.path.join(out, 'Motions'), exist_ok=True)
    print(f'{out}: {len(skins)} skin folders, {len(packs)} weapon folders, {len(maps)} map folders')


if __name__ == '__main__':
    main()
