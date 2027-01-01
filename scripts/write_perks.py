"""Rewrites configs/perks.json in the style / supply / support / skin scheme and aligns
characters.json, loadouts.json and weapons.json with it. Run from the repository root (python scripts/write_perks.py)."""
import json

HAND, INCENDIARY, FLASH, SPRAY, HANDGUN_AMMO = 0x0106, 0x0107, 0x0108, 0x0304, 0x0201
M92F, ITHACA, MP5, LHAWK, SHELLS, MG_AMMO, MAGNUM_AMMO = 0x0102, 0x0104, 0x0113, 0x011A, 0x0203, 0x0202, 0x0209
VZ61, M500, M29, PSG1, DRAGUNOV, RIFLE_AMMO = 0x0103, 0x011B, 0x010B, 0x011C, 0x0120, 0x0204
M93R = 0x011E

# Charms (the Perk Workshop's picks, 2026-11-24): items that take a cell of the grid and act while carried.
# Each is a treasure no run hands out, drawn over by its own picture (configs/charms, scripts/charm_pictures.py).
FIDELITY_CARD = {
    'id': 'fidelity_card', 'name': 'Fidelity Card', 'game_item': '0x0419', 'picture': 'fidelity_card.png',
    'description': 'While it is in her grid, every third chest she opens holds a weapon, rare or better.',
    'chest_weapon_every': 3, 'chest_weapon_rarity': 'rare',
}
# The user, 2026-11-24: "it should max at 30 or so and at 30 if you have midnight wesker the burst button combo should
# transform you into uroboros wesker (with a camera while everyone else is not moving so you get to see the
# transformation) and for 12 seconds you are invulnerable (don't even flinch) and the other button combo lets you do
# some uroboros wesker attacks, with a high cooldown on the transformation (but lets you do burst in the meantime)".
# 30 stacks give what 10 gave before (30 percent damage, 21 less taken, 9 crit, 15 speed), three times slower.
UROBOROS_VIRUS = {
    'id': 'uroboros_virus', 'name': 'Uroboros Virus', 'game_item': '0x0422', 'picture': 'uroboros_virus.png',
    'description': 'While it is in his grid, every kill adds a stack, up to 30: 1 percent more damage, 0.7 percent less '
                   'damage taken, 0.3 percent more critical chance and 0.5 percent more speed each. A hit he takes clears '
                   'them. Midnight Wesker at 30: hold LB and press L3 to turn into Uroboros for 25 seconds, which spends them; '
                   'his kills add half a second each, up to 40.',
    'kill_stack_stats': {'damage': 0.01, 'defense': 0.007, 'crit': 0.003, 'move_speed': 0.005},
    'kill_stack_max': 30, 'stacks_end_on_hit': True,
    # The user, 2026-11-30 ("A and end it early stays"): its own button (hold LB + L3), the virus spent on turning, and
    # its own moves: hold LB + A, X, B the lash, javelin and ground slam; R3, L3 erupt, end it. The Uroboros Wesker Oomph
    # workshop (2026-12-10): the tornado and the surge gone ("select a few animations that actually look good and take back
    # the ones that don't"), the boss's arm dance on Y once a chain reaches x3 ("chain finishers"), his leap on RB; kills
    # add half a second each up to 40 s ("kills feed it"); its hits grow 5 percent an arena from arena 5 as the enemies do
    # and hit bosses, champions, elites and heavies half as hard again ("both").
    'transform': {
        'skin': 'wesker_midnight', 'slot': 2, 'cinematic_seconds': 4.0, 'spends_stacks': True,
        'kill_seconds': 0.5, 'longest_seconds': 40, 'damage_grows': True, 'big_damage': 0.5,
        'special': {'kind': 'transform', 'name': 'Uroboros', 'icon': 'syringe', 'cooldown_seconds': 0,
                    'duration_seconds': 25, 'power': 1500, 'text': 'Needs 30 virus. Kills fill it, a hit clears it.'},
        'moves': [
            {'slot': 3, 'kind': 'lash', 'name': 'Lash', 'icon': 'fist', 'cooldown_seconds': 0, 'power': 1400,
             'text': 'Strikes 7.5 m ahead and anyone close.'},
            {'slot': 4, 'kind': 'javelin', 'name': 'Javelin', 'icon': 'crosshair', 'cooldown_seconds': 2, 'power': 2100,
             'text': 'Strikes 15 m in a line.'},
            {'slot': 5, 'kind': 'slam', 'name': 'Ground Slam', 'icon': 'explosion', 'cooldown_seconds': 3, 'power': 1680,
             'text': 'Strikes 6.5 m all around.'},
            {'slot': 6, 'kind': 'arm_dance', 'name': 'Arm Dance', 'icon': 'tornado', 'cooldown_seconds': 4, 'power': 1600,
             'needs_chain': 3, 'text': 'At CHAIN x3: whips, sweeps and chops. Throws them far.'},
            {'slot': 0, 'kind': 'leap', 'name': 'Leap', 'icon': 'dash', 'cooldown_seconds': 3, 'power': 1500,
             'text': 'Leaps about 9 m where he aims and lands on them.'},
            {'slot': 1, 'kind': 'eruption', 'name': 'Eruption', 'icon': 'shockwave', 'cooldown_seconds': 8, 'power': 1500,
             'text': 'Throws everyone within 6 m.'},
            {'slot': 2, 'kind': 'end', 'name': 'End It', 'icon': 'syringe', 'duration_seconds': 2.2,
             'text': 'Ends it early. The seconds left come back as virus.'},
        ],
    },
}
# Classic Jill's Reloading Tool (the user's pick for her rework, 2026-11-24: RE3's gunpowder): the grenade launcher's
# own flame, acid and freeze (nitrogen) rounds, two at a time every 8 kills, in turn. A treasure no run hands out.
RELOADING_TOOL = {
    'id': 'reloading_tool', 'name': 'Reloading Tool', 'game_item': '0x0424', 'picture': 'reloading_tool.png',
    'description': 'While it is in her grid, every 8 kills she mixes two grenade launcher rounds, flame, then acid, '
                   'then freeze, in turn.',
    'craft_every_kills': 8, 'craft_items': ['0x020E', '0x0207', '0x0208'], 'craft_amount': 2,
}
GRAPPLE_GUN = {
    'id': 'grapple_gun', 'name': 'Grapple Gun', 'game_item': '0x0423', 'picture': 'grapple_gun.png',
    'description': 'While it is in her grid, she slips out of every grab at once, and the special button flips her '
                   'clear of the nearest enemy, kicking those around her.',
    'breaks_grabs': True,
    'special': {'kind': 'flip', 'name': 'Flip', 'icon': 'lunge', 'cooldown_seconds': 6, 'duration_seconds': 0.7, 'power': 350},
}
# The longbow takes no ammo item: the game's item table (0x011B5170, 0x140 bytes an item) gives
# WP0F BOW 0x0200, "none", at +0x1C, like the knife and the rocket launcher (2026-11-24); 0x020B is not
# its arrows (a stack of one), so nothing hands it out.
LONGBOW = 0x010F
# The rocket launcher: one rocket, never reloaded; a run that owns it has it back at every arena (weapons.json restocks).
ROCKET_LAUNCHER = 0x010D


def perk(pid, name, desc, category, effects, characters=None, cost=0, rarity='common', tags=None, enabled=True, build=None,
         skin_effects=None):
    p = {'id': pid, 'name': name, 'description': desc, 'category': category, 'rarity': rarity,
         'tags': tags or [], 'max_stacks': 1, 'effects': effects}
    if skin_effects:
        # A supply perk's start items for a skin in place of its own (core/include/rm/supply_gifts.h): a gun the skin can hold.
        p['skin_effects'] = skin_effects
    if characters:
        p['characters'] = characters
    if cost:
        p['unlock_cost_credits'] = cost
    if not enabled:
        p['enabled'] = False
    if build:
        p['build'] = build
    return p


def item_start(game_item, amount=1):
    return {'kind': 'item_on_start', 'game_item': game_item, 'amount': amount}


perks = []
# ---- Style: the character's way of playing (one free trait each, more to unlock) ----
perks += [
    perk('chris_veteran', 'B.S.A.A. Veteran', 'Chris. Clearing an arena restocks a first aid spray.', 'style',
         [{'kind': 'item_on_arena_clear', 'game_item': SPRAY, 'amount': 1}], ['chris'], tags=['items']),
    perk('chris_pocket_grenades', 'Pocket Grenades', 'Chris. Every 4 kills put a hand grenade in your pocket.', 'style',
         [{'kind': 'item_on_kill', 'game_item': HAND, 'amount': 1, 'every_kills': 4}], ['chris'], cost=120, rarity='rare', tags=['items']),
    perk('sheva_field_training', 'Field Training', 'Sheva. Each kill heals 2 percent of max health.', 'style',
         [{'kind': 'heal_on_kill', 'amount_fraction_of_max': 0.02}], ['sheva'], tags=['heal']),
    perk('sheva_flash_tactics', 'Flash Tactics', 'Sheva. Every 3 kills hand you a flash grenade.', 'style',
         [{'kind': 'item_on_kill', 'game_item': FLASH, 'amount': 1, 'every_kills': 3}], ['sheva'], cost=120, rarity='rare', tags=['items']),
    perk('jill_battle_instinct', 'Battle Instinct', 'Jill. 15 percent of hits are critical and deal double damage.', 'style',
         [{'kind': 'crit', 'chance': 0.15, 'multiplier': 2.0}], ['jill'], tags=['crit']),
    # Firestarter became Perfection (the Perk Workshop, 2026-11-24: "Completely change it to. Perfection"); its id
    # stays, so the profiles that equip it and Wesker's own trait keep it.
    # Epic, not common, though it is his own trait (the user, 2026-11-24: "I don't think is a common perk even if it
    # comes with the character").
    perk('wesker_firestarter', 'Perfection', 'Wesker. Kills make him stronger, up to 30. A hit clears it. '
         'At 30, Midnight can turn into Uroboros.', 'style',
         [], ['wesker'], rarity='epic', tags=['items'], build={'charms': [UROBOROS_VIRUS]}),
    # The supply perks, 2026-11-11 (the user: a marathon should pay for 4 or 5 guns built all the way;
    # scripts/economy_math.py): Squad Tactics 2 -> 1 a kill, Executive Bonus 25 -> 8 a clear, Hostile
    # Takeover 15 -> 1 and Suplex 10 -> 1 a melee kill, Clean Sweep 40 -> 15 a clean clear.
    # Squad Tactics' cluster grenades (the Perk Workshop, 2026-11-24: "The grenade explodes in several other grenades that
    # detonate a bit after (player shouldn't take damage from all of them but enemies should)").
    perk('josh_squad_tactics', 'Squad Tactics', 'Josh. 100 Naira a kill and a hand grenade every 8. His grenades burst into four bomblets.', 'style',
         [{'kind': 'supplies_on_kill', 'amount': 100, 'chance': 1.0},
          {'kind': 'item_on_kill', 'game_item': HAND, 'amount': 1, 'every_kills': 8}], ['josh'], tags=['supplies', 'items'],
         build={'cluster_bomblets': 4, 'cluster_damage_fraction': 0.5, 'cluster_radius_m': 2.5}),
    perk('barry_demolition_man', 'Demolition Man', 'Barry. A grenade every 5 kills, and two more for each arena clear.', 'style',
         [{'kind': 'item_on_kill', 'game_item': HAND, 'amount': 1, 'every_kills': 5},
          {'kind': 'item_on_arena_clear', 'game_item': HAND, 'amount': 2}], ['barry'], tags=['items']),
    perk('rebecca_combat_medic', 'Combat Medic', 'Rebecca. Each kill heals 2 percent of max health, and an arena clear restocks a spray.', 'style',
         [{'kind': 'heal_on_kill', 'amount_fraction_of_max': 0.02},
          {'kind': 'item_on_arena_clear', 'game_item': SPRAY, 'amount': 1}], ['rebecca'], tags=['heal', 'items']),
    perk('excella_executive_bonus', 'Executive Bonus', 'Excella. 800 extra Naira for every arena cleared.', 'style',
         [{'kind': 'supplies_on_arena_clear', 'amount': 800, 'require_no_damage': False}], ['excella'], tags=['supplies']),
    # Leon S. Kennedy (a mod character, 2026-11-08: Leon Definitive Edition): RE4's shoot, kick, shoot.
    perk('leon_roundhouse', 'Roundhouse', 'Leon. For 4 seconds after a melee hit his shots deal 40 percent more.', 'style',
         [{'kind': 'outgoing_damage_mult', 'value': 0.4, 'condition': {'type': 'after_melee', 'window_seconds': 4}}], ['leon'],
         tags=['damage']),
    # Ada Wong (a mod character, 2026-11-17: the Ada Bundle in Sheva's outfits): the spy who finishes the job.
    perk('ada_butterfly', 'Butterfly', 'Ada. Her shots deal 30 percent more to enemies under half their health.', 'style',
         [{'kind': 'outgoing_damage_mult', 'value': 0.3, 'condition': {'type': 'target_hp_below', 'fraction': 0.5}}], ['ada'],
         tags=['damage']),
]
# Two more per character (2026-11-04, the user's go): each a rule with its cost, made of what the
# builds already do in game ('build' adds into the run's build) or the perk effects.
GUNS = ['handgun', 'shotgun', 'smg', 'machine_gun', 'rifle', 'magnum', 'bow', 'launcher', 'flamethrower']
HANDGUN_AMMO_ITEM, MG_AMMO_ITEM, RIFLE_AMMO_ITEM, MAGNUM_AMMO_ITEM = 0x0201, 0x0202, 0x0204, 0x0209
PROXIMITY, GREEN_HERB_GROUND, GREEN_HERB, MIXED_HERB = 0x010A, 0x0301, 0x0305, 0x0309
perks += [
    perk('chris_boulder_puncher', 'Boulder Puncher', 'Chris. Melee hits deal two and a half times the damage, handguns 25 percent less.', 'style',
         [], ['chris'], cost=150, rarity='rare', tags=['melee'], build={'melee_damage': 1.5, 'category_damage': {'handgun': -0.25}}),
    perk('chris_iron_grip', 'Iron Grip', 'Chris. Throws off whatever grabs him at once, but every heal is 25 percent smaller.', 'style',
         [], ['chris'], cost=200, rarity='epic', tags=['survival'], build={'break_grabs': True, 'heal_mult': 0.75}),
    # The empty guns' rounds (the Perk Workshop, 2026-11-24: "When she has no more ammo from any weapons she carries she should
    # get ammo based on the weapon type (the bigger the class the more you have to wait and less ammo you get)").
    # Its pickups-into-ammo rule went (the user, 2026-11-24: "killing enemies refills current weapon (not completely) on
    # chance"): herbs and sprays stay herbs and sprays.
    # Supply crates (the Ammo on Bosses workshop, 2026-12-10, the user's pick A for her): she takes one twice as fast; and
    # (the Better Resupply on Bosses workshop, 2026-12-25, quick pick "her crates hold half again as much": do) each of her
    # crates holds one and a half times the rounds.
    perk('sheva_scavenger', 'Scavenger', 'Sheva. Kills may refill a third of her magazine. Dry, ammo trickles back. '
         'Crates twice as fast, 1.5x ammo.', 'style',
         [], ['sheva'], cost=150, rarity='rare', tags=['items'],
         build={'kill_refill': {'chance': 0.3, 'fraction': 0.34}, 'supply_take_mult': 0.5, 'supply_rounds_mult': 1.5,
                'empty_ammo_regen': {'handgun': [6, 10], 'smg': [8, 30], 'machine_gun': [10, 20], 'shotgun': [12, 4],
                                     'rifle': [15, 3], 'magnum': [18, 2], 'launcher': [25, 1]}}),
    perk('sheva_sharpshooter', 'Sharpshooter', 'Sheva. Rifles hit 35 percent harder, rifle rounds stack twice as high. Machine guns 20 percent less.', 'style',
         [], ['sheva'], cost=150, rarity='rare', tags=['weapon'],
         build={'category_damage': {'rifle': 0.35, 'smg': -0.2, 'machine_gun': -0.2}, 'stack_mult': {hex(RIFLE_AMMO_ITEM): 2}}),
    perk('jill_weapon_expert', 'Weapon Expert', 'Jill. Handguns hit 30 percent harder, handgun rounds stack twice as high. Shotguns 20 percent less.', 'style',
         [], ['jill'], cost=150, rarity='rare', tags=['weapon'],
         build={'category_damage': {'handgun': 0.3, 'shotgun': -0.2}, 'stack_mult': {hex(HANDGUN_AMMO_ITEM): 2}}),
    perk('jill_finisher', 'Finisher', 'Jill. Shots deal 60 percent more to enemies under a third of their health, 10 percent less otherwise.', 'style',
         [{'kind': 'outgoing_damage_mult', 'value': 0.7, 'condition': {'type': 'target_hp_below', 'fraction': 0.34}},
          {'kind': 'outgoing_damage_mult', 'value': -0.1}], ['jill'], cost=150, rarity='rare', tags=['damage']),
    perk('wesker_superior_being', 'Superior Being', 'Wesker. He takes 30 percent less damage, but heals are half as strong.', 'style',
         [{'kind': 'incoming_damage_mult', 'value': -0.3}], ['wesker'], cost=200, rarity='epic', tags=['defense'], build={'heal_mult': 0.5}),
    perk('wesker_predator', 'Predator', 'Wesker. Each kill within 5 seconds of the last adds 10 percent damage, up to 50. 85 percent health.', 'style',
         [{'kind': 'outgoing_damage_mult', 'value': 0.0,
           'condition': {'type': 'kill_streak', 'window_seconds': 5, 'per_kill': 0.1, 'max_bonus': 0.5}}],
         ['wesker'], cost=180, rarity='rare', tags=['damage'], build={'max_health_mult': 0.85}),
    perk('josh_field_commander', 'Field Commander', 'Josh. Every arena clear hands him a hand grenade and a flash grenade. 20 percent less Naira.', 'style',
         [{'kind': 'item_on_arena_clear', 'game_item': HAND, 'amount': 1}, {'kind': 'item_on_arena_clear', 'game_item': FLASH, 'amount': 1}],
         ['josh'], cost=150, rarity='rare', tags=['items'], build={'supplies_mult': 0.8}),
    perk('josh_point_man', 'Point Man', 'Josh. Machine guns hit 25 percent harder, their rounds stack 50 percent higher. No magnums offered.', 'style',
         [], ['josh'], cost=150, rarity='rare', tags=['weapon'],
         build={'category_damage': {'smg': 0.25, 'machine_gun': 0.25}, 'stack_mult': {hex(MG_AMMO_ITEM): 1.5},
                'never_offered': {'categories': ['magnum']}}),
    perk('barry_magnum_specialist', 'Magnum Specialist', 'Barry. Magnums hit 30 percent harder, magnum rounds stack twice as high. Machine guns 25 percent less.', 'style',
         [], ['barry'], cost=150, rarity='rare', tags=['weapon'],
         build={'category_damage': {'magnum': 0.3, 'smg': -0.25, 'machine_gun': -0.25}, 'stack_mult': {hex(MAGNUM_AMMO_ITEM): 2}}),
    perk('barry_trap_setter', 'Trap Setter', 'Barry. Every 4 kills hand him a proximity bomb.', 'style',
         [{'kind': 'item_on_kill', 'game_item': PROXIMITY, 'amount': 1, 'every_kills': 4}], ['barry'], cost=150, rarity='rare', tags=['items']),
    perk('rebecca_chemist', 'Chemist', 'Rebecca. Green herbs she picks up become mixed herbs. Every heal is 20 percent smaller.', 'style',
         [], ['rebecca'], cost=180, rarity='rare', tags=['heal'],
         build={'pickup_as': {hex(GREEN_HERB_GROUND): hex(MIXED_HERB), hex(GREEN_HERB): hex(MIXED_HERB)}, 'heal_mult': 0.8}),
    perk('rebecca_steady_nerves', 'Steady Nerves', 'Rebecca. Rifles hit 30 percent harder, shotguns 20 percent less.', 'style',
         [], ['rebecca'], cost=120, rarity='uncommon', tags=['weapon'], build={'category_damage': {'rifle': 0.3, 'shotgun': -0.2}}),
    perk('excella_hostile_takeover', 'Hostile Takeover', 'Excella. Every melee kill pays 100 Naira, but guns deal 15 percent less.', 'style',
         [{'kind': 'supplies_on_kill', 'amount': 100, 'melee_only': True}], ['excella'], cost=150, rarity='rare', tags=['supplies'],
         build={'category_damage': {g: -0.15 for g in GUNS}}),
    perk('leon_suplex', 'Suplex', 'Leon. Melee hits deal twice the damage, every melee kill pays 100 Naira. Rifles 25 percent less.', 'style',
         [{'kind': 'supplies_on_kill', 'amount': 100, 'melee_only': True}], ['leon'], cost=150, rarity='rare', tags=['melee'],
         build={'melee_damage': 1.0, 'category_damage': {'rifle': -0.25}}),
    perk('leon_agent_training', 'Agent Training', 'Leon. 20 percent of his hits are critical and deal double damage. Heals 25 percent weaker.', 'style',
         [{'kind': 'crit', 'chance': 0.2, 'multiplier': 2.0}], ['leon'], cost=200, rarity='epic', tags=['crit'], build={'heal_mult': 0.75}),
    # The grapple gun as a charm, its flip, no heal penalty (the Perk Workshop, 2026-11-24: "She can also have a button combo
    # that she can use to make a flip to evade and deal damage"; "Take out Heals 20 percent smaller").
    perk('ada_grapple', 'Grapple Gun', 'Ada. With her grapple gun no grab holds her, and her special flips her clear. 100 Naira a melee kill.',
         'style', [{'kind': 'supplies_on_kill', 'amount': 100, 'melee_only': True}], ['ada'], cost=150, rarity='rare', tags=['melee'],
         build={'charms': [GRAPPLE_GUN]}),
    perk('ada_double_agent', 'Double Agent', 'Ada. 1000 extra Naira for every arena cleared, but she takes 15 percent more damage.',
         'style', [{'kind': 'supplies_on_arena_clear', 'amount': 1000, 'require_no_damage': False},
                   {'kind': 'incoming_damage_mult', 'value': 0.15}], ['ada'], cost=180, rarity='rare', tags=['supplies']),
    perk('ada_assassin', 'Assassin', 'Ada. 15 percent of her hits are critical for two and a half times the damage. 85 percent health.',
         'style', [{'kind': 'crit', 'chance': 0.15, 'multiplier': 2.5}], ['ada'], cost=200, rarity='epic', tags=['crit'],
         build={'max_health_mult': 0.85}),
    perk('excella_golden_parachute', 'Golden Parachute', 'Excella. Once per arena she survives a lethal hit with 25 percent health. 20 percent less Naira.', 'style',
         [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.25}], ['excella'], cost=200, rarity='epic', tags=['survival'],
         build={'supplies_mult': 0.8}),
]
# ---- Supply: what you start with. Generic ones for everyone, one per character. ----
perks += [
    # The pouches' grenades do more (the Perk Workshop, 2026-11-24).
    perk('supply_grenades', 'Grenade Pouch', 'Start every run with 2 hand grenades. Hand grenades hit 50 percent harder, 2 m wider.', 'supply', [item_start(HAND, 2)], cost=60, tags=['items'],
         build={'grenade_damage': 0.5, 'grenade_blast_m': 2.0, 'grenade_blast_fraction': 0.5}),
    perk('supply_flash', 'Flash Pouch', 'Start every run with 2 flash grenades. They stun masked Majini too, 3 seconds longer.', 'supply', [item_start(FLASH, 2)], cost=50, tags=['items'],
         build={'flash_masked': True, 'flash_extra_seconds': 3.0}),
    perk('supply_incendiary', 'Fire Pouch', 'Start every run with 2 incendiary grenades. They burn like the Incendiary element.', 'supply', [item_start(INCENDIARY, 2)], cost=70, tags=['items'], build={'incendiary_burns': True}),
    perk('supply_spray', 'Medkit', 'Start every run with a first aid spray.', 'supply', [item_start(SPRAY, 1)], cost=80, tags=['items']),
    # 20 -> 50 percent (the Perk Workshop, 2026-11-24: "lets make it a bit bigger and check that it actually does it").
    perk('supply_ammo', 'Ammo Belt', 'Every kind of ammo stacks 50 percent higher.', 'supply', [], cost=40, tags=['items'], build={'ammo_stack_mult': 1.5}),
    # Each skin's gun is one it can hold, and the PERKS and SHOP rows name it (the Wesker Supply Perk workshop, 2026-12-09,
    # the user's pick A on each: "Gunslinger Chris's Shotgun Licence gives an M93R and 30 handgun rounds, Classic Jill's
    # Rapid Response an Ithaca M37 and 12 shells"; the game's rows come from core/perks/supply_gifts.cpp).
    perk('chris_shotgun', 'Shotgun Licence', 'Chris starts with an Ithaca M37 and 12 shells.', 'supply', [item_start(ITHACA), item_start(SHELLS, 12)], ['chris'], cost=150, rarity='rare', tags=['weapon'],
         skin_effects={'chris_gunslinger': [item_start(M93R), item_start(HANDGUN_AMMO, 30)]}),
    perk('sheva_smg', 'Close Support', 'Sheva starts with a VZ61 and 60 rounds.', 'supply', [item_start(VZ61), item_start(MG_AMMO, 60)], ['sheva'], cost=150, rarity='rare', tags=['weapon']),
    perk('jill_smg', 'Rapid Response', 'Jill starts with an MP5 and 60 rounds.', 'supply', [item_start(MP5), item_start(MG_AMMO, 60)], ['jill'], cost=150, rarity='rare', tags=['weapon'],
         skin_effects={'jill_classic': [item_start(ITHACA), item_start(SHELLS, 12)]}),
    # S.T.A.R.S. and RE4 Wesker hold only their own three guns: the M500 comes as a Lightning Hawk, and RE4's own (his
    # build's) becomes the better one (MrPatriot, 2026-12-08: "Both S.T.A.R.S. and RE4 Weskers are given no magnum"; the
    # Wesker Supply Perk workshop, 2026-12-09, pick A: each Wesker keeps a magnum he can hold, the rows name it per skin).
    perk('wesker_magnum', 'Hand Cannon', 'Wesker starts with an M500 and 6 rounds. S.T.A.R.S. and RE4 get a Lightning Hawk, made Epic for RE4.', 'supply', [item_start(M500), item_start(MAGNUM_AMMO, 6)], ['wesker'], cost=200, rarity='epic', tags=['weapon'],
         skin_effects={s: [item_start(LHAWK), item_start(MAGNUM_AMMO, 6)] for s in ('wesker_stars', 'wesker_re4')}),
    perk('josh_magnum', 'Big Iron', 'Josh starts with an M29 and 6 rounds.', 'supply', [item_start(M29), item_start(MAGNUM_AMMO, 6)], ['josh'], cost=150, rarity='rare', tags=['weapon']),
    perk('barry_smg', 'Old Reliable', 'Barry starts with an MP5 and 60 rounds.', 'supply', [item_start(MP5), item_start(MG_AMMO, 60)], ['barry'], cost=150, rarity='rare', tags=['weapon']),
    perk('rebecca_rifle', 'Rookie Marksman', 'Rebecca starts with a PSG-1 and 10 rounds.', 'supply', [item_start(PSG1), item_start(RIFLE_AMMO, 10)], ['rebecca'], cost=150, rarity='rare', tags=['weapon']),
    perk('leon_matilda', 'Matilda', 'Leon starts with an M93R and 30 handgun rounds.', 'supply', [item_start(M93R), item_start(HANDGUN_AMMO, 30)],
         ['leon'], cost=150, rarity='rare', tags=['weapon']),
    # Its id kept from the bow it was (a player who bought it keeps it): her RE4 TMP, as near as RE5 has.
    perk('ada_bowgun', 'Machine Pistol', 'Ada starts with a VZ61 and 60 rounds.', 'supply', [item_start(VZ61), item_start(MG_AMMO, 60)],
         ['ada'], cost=150, rarity='rare', tags=['weapon']),
    perk('excella_rifle', 'Private Security', 'Excella starts with a Dragunov and 10 rounds.', 'supply', [item_start(DRAGUNOV), item_start(RIFLE_AMMO, 10)], ['excella'], cost=150, rarity='rare', tags=['weapon']),
]
# ---- Support: bad situations. ----
perks += [
    perk('second_wind', 'Second Wind', 'Once per arena, survive a lethal hit with 25 percent health.', 'support',
         [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.25}], cost=250, rarity='epic', tags=['survival']),
    perk('last_stand', 'Last Stand', 'Below 30 percent health your shots deal 35 percent more damage.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.35, 'condition': {'type': 'player_hp_below', 'fraction': 0.30}}], cost=120, rarity='rare', tags=['damage']),
    perk('adrenaline_shield', 'Adrenaline Shield', 'Below 35 percent health you take 30 percent less damage.', 'support',
         [{'kind': 'incoming_damage_mult', 'value': -0.30, 'condition': {'type': 'player_hp_below', 'fraction': 0.35}}], cost=120, rarity='rare', tags=['defense']),
    perk('field_medic', 'Field Medic', 'Each kill heals 2 percent of max health.', 'support',
         [{'kind': 'heal_on_kill', 'amount_fraction_of_max': 0.02}], cost=100, rarity='uncommon', tags=['heal']),
    perk('clean_sweep', 'Clean Sweep', '1500 extra Naira for clearing an arena without taking damage.', 'support',
         [{'kind': 'supplies_on_arena_clear', 'amount': 1500, 'require_no_damage': True}], cost=90, rarity='uncommon', tags=['supplies']),
]
# ---- Skins round 1 (the user's Skin Workshop answers, 2026-11-30, https://claude.ai/artifact/RYBnwMrPrJaHuRxi5cy7gz): HUNK,
# Claire, Krauser and Piers, characters of their own, each with the style trait the user picked and three perks of their own
# made of the page's other options (the user did not pick these; they are mine, to change). ----
GREEN_HERB_ITEM, LAUNCHER_EXPLOSIVE_ITEM, LAUNCHER_ROUNDS_ITEM, S75 = 0x0305, 0x0125, 0x0206, 0x0105
perks += [
    perk('lady_survivor', '5th Survivor', 'Going down stuns nearby enemies within 5 m for 5 seconds, once an arena.',
         'style', [], ['ladyhunk'], tags=['defense'], build={'fifth_survivor': True}),
    perk('lady_funding', "Umbrella's Funding", 'One free ammo bundle per gun each shop. No healing sold.',
         'style', [], ['ladyhunk'], cost=200, rarity='epic', tags=['ammo'], build={'funded_ammo': True}),
    perk('lady_training', 'Elite Training', 'Every gun reloads in half the time.',
         'style', [], ['ladyhunk'], cost=150, rarity='rare', tags=['weapon'], build={'elite_training': True}),
    perk('lady_breaker', 'Horde Breaker', 'Lady HUNK starts with a Jail Breaker and 30 shells.',
         'supply', [item_start(0x0117), item_start(SHELLS, 30)], ['ladyhunk'], cost=200, rarity='epic', tags=['weapon']),
    perk('hunk_neck_snap', 'Neck Snap', 'HUNK. A melee hit on an enemy under half its health kills it. Heals 25 percent weaker.',
         'style', [], ['hunk'], tags=['melee'], build={'melee_execute_below': 0.5, 'heal_mult': 0.75}),
    perk('hunk_sole_survivor', 'Sole Survivor', 'HUNK. Once per arena he survives a lethal hit with 10 percent health. 20 percent less Naira.',
         'style', [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.1}], ['hunk'], cost=200, rarity='epic',
         tags=['survival'], build={'supplies_mult': 0.8}),
    perk('hunk_umbrella_cleaner', 'Umbrella Cleaner', 'HUNK. A hand grenade every 6 kills, bursting into four bomblets. Guns 10 percent less.',
         'style', [{'kind': 'item_on_kill', 'game_item': HAND, 'amount': 1, 'every_kills': 6}], ['hunk'], cost=150, rarity='rare',
         tags=['items'], build={'cluster_bomblets': 4, 'cluster_damage_fraction': 0.5, 'cluster_radius_m': 2.5,
                                'category_damage': {g: -0.1 for g in GUNS}}),
    # His supply (the user, 2026-11-30: "for hunk supply, also get something more special"; it was two hand grenades and two
    # flash grenades): Umbrella's rocket launcher, a gun of the run's that is back at every arena (weapons.json "restocks").
    perk('hunk_rocket', 'Umbrella Ordnance', 'HUNK starts with a rocket launcher. It is back at every arena.', 'supply',
         [item_start(ROCKET_LAUNCHER)], ['hunk'], cost=250, rarity='epic', tags=['weapon']),
    # Her rework (the user, 2026-11-30: "We need to refine and find something more fun and imaginative than this"; their pick on
    # the Skin Workshop: the Raccoon City Biker): her trait is the ride; Redfield Grit, her first trait, joins her pool.
    perk('claire_biker', 'Raccoon City Biker', 'Claire. Her special charges ahead, invulnerable, knocking enemies down. Shotguns push enemies back.',
         'style', [], ['claire'], tags=['melee'],
         build={'special': {'kind': 'charge', 'name': 'Biker Charge', 'icon': 'dash', 'cooldown_seconds': 10, 'power': 300,
                            'duration_seconds': 0.6, 'text': 'Charges ahead, invulnerable, knocking down all in her way.'},
                'knockback': {'shotgun': 0.5}}),
    perk('claire_redfield_grit', 'Redfield Grit', 'Claire. Under a third of her health her shots deal 40 percent more.', 'style',
         [{'kind': 'outgoing_damage_mult', 'value': 0.4, 'condition': {'type': 'player_hp_below', 'fraction': 0.34}}], ['claire'],
         cost=150, rarity='rare', tags=['damage']),
    perk('claire_survivor_kit', 'Survivor Kit', 'Claire. Every arena clear hands her a green herb and 15 handgun rounds.', 'style',
         [{'kind': 'item_on_arena_clear', 'game_item': GREEN_HERB_ITEM, 'amount': 1},
          {'kind': 'item_on_arena_clear', 'game_item': HANDGUN_AMMO, 'amount': 15}], ['claire'], cost=120, rarity='uncommon',
         tags=['items']),
    perk('claire_escape_artist', 'Escape Artist', 'Claire. No grab holds her, and she opens chests without keys. 20 percent less Naira.',
         'style', [], ['claire'], cost=150, rarity='rare', tags=['survival'],
         build={'break_grabs': True, 'chest_keys_exempt': True, 'supplies_mult': 0.8}),
    perk('claire_launcher', 'Grenadier', 'Claire starts with a grenade launcher and 3 explosive rounds.', 'supply',
         [item_start(LAUNCHER_EXPLOSIVE_ITEM), item_start(LAUNCHER_ROUNDS_ITEM, 3)], ['claire'], cost=150, rarity='rare',
         tags=['weapon']),
    # Krauser's arm (the user's pick): the build special kind arm_sweep, one strike through everything in front of him.
    # The user, 2026-11-30: "he should use his mutated arm ... and make a lot of damage, and get arrows from the kills that
    # you've gotten from the skill": the arm (Uroboros's, worn for it) comes down on everything ahead; its kills are melee kills.
    # 2026-11-30 again: "Krauser doesn't dash enough, he just dashes a bit forward": it rides him 8 m first, everyone on the
    # way struck as he reaches them; untouchable and unflinching for its 1.3 s (the core's duration_seconds).
    perk('krauser_mutated_arm', 'Mutated Arm', 'Krauser. Every 30 s his mutated arm drives him 8 m, 2500 damage to all in its way. '
         'Kills give arrows.',
         'style', [], ['krauser'], tags=['melee'],
         build={'special': {'kind': 'arm_sweep', 'name': 'Mutated Arm', 'icon': 'lunge', 'cooldown_seconds': 30, 'power': 2500,
                            'duration_seconds': 1.3, 'text': 'Drives him 8 m through all in its way. Kills give arrows.'}}),
    perk('krauser_knife_master', 'Knife Master', 'Krauser. Melee hits three times as hard, a melee kill gives 2 more arrows.', 'style',
         [], ['krauser'], cost=150, rarity='rare', tags=['melee'], build={'melee_damage': 2.0, 'bow_arrows': {'per_melee_kill': 2}}),
    perk('krauser_plaga_hunter', 'Plaga Hunter', 'Krauser. A bow headshot gives the arrow back. Arrows hit 30 percent harder. Heals x0.8.',
         'style', [], ['krauser'], cost=150, rarity='rare', tags=['weapon'],
         build={'headshot_refund': {'bow': 1.0}, 'category_damage': {'bow': 0.3}, 'heal_mult': 0.8}),
    # His supply (the user, 2026-11-30: "krauser supply skill is dumb, he gets grenades, without the pouch extra and it doesn't
    # go with his way of gameplay, I suggest him getting extra arrows"; it was three flash grenades): a bigger quiver.
    perk('krauser_quiver', 'Spare Quiver', 'Krauser starts with 35 arrows and carries up to 60. Every arena clear finds him 4 more.',
         'supply', [], ['krauser'], cost=150, rarity='rare', tags=['weapon'],
         build={'bow_arrows': {'start': 35, 'max': 60, 'per_clear': 4}}),
    perk('piers_overcharge', 'Overcharge', 'Piers. Every 10 kills his next shot is a bolt through everything in line.', 'style',
         [], ['piers'], tags=['damage'], build={'overcharge': {'every': 10, 'damage': 1500, 'width_m': 1.0, 'range_m': 30}}),
    perk('piers_marksman', 'Marksman', 'Piers. A rifle headshot gives its round back. Rifles hit 30 percent harder, machine guns 20 percent less.',
         'style', [], ['piers'], cost=150, rarity='rare', tags=['weapon'],
         build={'headshot_refund': {'rifle': 1.0}, 'category_damage': {'rifle': 0.3, 'smg': -0.2, 'machine_gun': -0.2}}),
    perk('piers_mutation', 'Mutation', 'Piers. Every gun hit carries Shock, melee hits three times as hard. Heals half as strong.',
         'style', [], ['piers'], cost=200, rarity='epic', tags=['damage'],
         build={'gun_elements': ['shock'], 'melee_damage': 2.0, 'heal_mult': 0.5}),
    perk('piers_rifle', 'Sniper Kit', 'Piers starts with an S75 and 10 rounds.', 'supply', [item_start(S75), item_start(RIFLE_AMMO, 10)],
         ['piers'], cost=150, rarity='rare', tags=['weapon']),
    # Sherry (the user added her three downloads, 2026-11-30): Regeneration as the page says, its cap the user's ("heals cap
    # at 80%": her health comes back by itself only up to 80 percent); "Herbs heal half" as heals x0.5.
    # The Sherry surge rework (2026-12-27, the user: "we need to rework completely, she's basically inmortal"; the workshop's
    # picks): Regeneration stops at 60 percent, and G-Virus gets her up with a quarter of her health and her surge full.
    perk('sherry_regeneration', 'Regeneration', 'Sherry. After 5 seconds unhurt, she heals 2 percent a second up to 60 percent. Heals are half as strong.',
         'style', [], ['sherry'], tags=['heal'],
         build={'regen': {'after_seconds': 5, 'per_second': 0.02, 'cap': 0.6}, 'heal_mult': 0.5}),
    perk('sherry_g_virus', 'G-Virus', 'Sherry. Once per arena she gets up from a lethal hit at 25 percent, her surge full. 80 percent health.',
         'style', [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.25, 'fill_skill': 1}], ['sherry'], cost=200, rarity='epic',
         tags=['survival'], build={'max_health_mult': 0.8}),
    perk('sherry_dso_agent', 'DSO Agent', 'Sherry. 15 percent of her hits are critical for double damage, handgun rounds stack twice as high.',
         'style', [{'kind': 'crit', 'chance': 0.15, 'multiplier': 2.0}], ['sherry'], cost=150, rarity='rare', tags=['crit'],
         build={'stack_mult': {hex(HANDGUN_AMMO_ITEM): 2}}),
    perk('sherry_stun_rod', 'Stun Rod', 'Sherry starts with a stun rod.', 'supply', [item_start(0x0122)], ['sherry'], cost=150,
         rarity='rare', tags=['weapon']),
]
# ---- Skin traits: a skin's perk (granted by the skin, never listed). Skins with a build (BUILDS below,
# ROADMAP M8) lose their old small trait; the remaining ones go as their builds land. ----
skin_traits = {
    'leon_dsc_trait': ('Lucky Rookie', 'Once per arena Leon survives a lethal hit with 30 percent health.',
                       [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.3}]),
    'chris_stars_trait': ('S.T.A.R.S. Restock', 'S.T.A.R.S. Chris restocks a first aid spray on every arena clear.',
                          [{'kind': 'item_on_arena_clear', 'game_item': 0x0304, 'amount': 1}]),
    # Its 20 arrows and 10 an arena were 0x020B, not the longbow's (it takes no ammo item): gone 2026-11-24.
    'sheva_tribal_trait': ('Quiver', 'Tribal Sheva: each kill heals 1.5 percent.',
                           [{'kind': 'heal_on_kill', 'amount_fraction_of_max': 0.015}]),
}
# Excella's Ambition (the user, 2026-11-11: "excella is too powerful"): the caps of 2026-11-07 less 10
# percent, and a pace by run length. Killing every enemy by melee on the smallest arenas a run can
# draw (the safer route of every layer: 20, 20, 28 enemies, a boss, then tier 3's 34 plus 2 an arena
# from arena 5: 36, 38, 40, a boss, 44, 46), every stat is full by mid arena 3 of a short run
# (20 + 20 + 14), the start of arena 7 of a long one (20 + 20 + 28 + 36 + 38) and mid arena 10 of a
# marathon (that, 40 + 44, and 23). tests/test_builds.cpp works these out from routes.json and the
# ladder. Each stat takes its share of the kills as its gains, shared as the old steps did (cap over step).
EXCELLA_STEPS = {'damage': 0.06, 'defense': 0.045, 'max_health': 0.075, 'crit': 0.03, 'move_speed': 0.045,
                 'heal': 0.075, 'supplies': 0.06}
EXCELLA_CAPS = {'damage': 0.9, 'defense': 0.63, 'max_health': 0.9, 'crit': 0.27, 'move_speed': 0.54, 'heal': 0.45,
                'supplies': 0.45}
# The pace's shares come from those caps; supplies then caps at +20 percent, not +45 (2026-11-11,
# the supply generators: an all-melee marathon of hers with her supply perks came to over 6 guns
# built all the way, scripts/economy_math.py), so only its gains are smaller.
EXCELLA_SUPPLIES_CAP = 0.2
EXCELLA_FULL_AFTER = {'short': 54, 'long': 142, 'marathon': 249}


def excella_pace():
    """Per run length, the gains that fill each stat: the kills shared by cap / step (largest remainders)."""
    weight = {s: round(EXCELLA_CAPS[s] / EXCELLA_STEPS[s], 6) for s in EXCELLA_STEPS}
    total = sum(weight.values())
    pace = {}
    for length, kills in EXCELLA_FULL_AFTER.items():
        share = {s: kills * w / total for s, w in weight.items()}
        gains = {s: int(share[s]) for s in share}
        order = sorted(share, key=lambda s: (gains[s] - share[s], list(share).index(s)))
        for s in order[:kills - sum(gains.values())]:
            gains[s] += 1
        assert sum(gains.values()) == kills, (length, gains)
        pace[length] = gains
    return pace


# ---- Skin builds (characters.json skin "build", core/include/rm/characters.h SkinBuild). ----
BUILDS = {
    'lady_hunk_v3': {
        'name': 'Lady Death', 'icon': 'crosshair', 'pistol_in_hand': True,
        'summary': '20 kills without losing health make every hit critical for 20 seconds. The count carries over.',
    },
    'jill_fairytale': {
        'name': "Grandma's Basket", 'icon': 'egg', 'starting_items': {'0x013e': 5},
        'summary': '5 gold eggs, 1 per S or better. Each adds 20 percent damage up to 100. Special 2 eats one at full HP.',
    },
    # Grenades only become bombs, wherever they come from (drops, chests, the shop, rewards, perks); ammo and the
    # rest stay (the user, 2026-11-23: "safari chris should pick only change mines from grenades and stuff, also when
    # bought from shop or given by chest, but should get ammo"; "the blast should be bigger").
    'chris_safari': {
        'name': 'Mine Layer', 'icon': 'mine',
        # A bomb every 8 kills, explosions hurt him half, his guns a quarter weaker (the user, 2026-11-23: "he should
        # also get less damage from explosions and some way to generate mines, also he should deal less damage from
        # other weapon types").
        'summary': 'Grenades become stronger mines, one per 8 kills, up to 10. Guns x0.75. Half damage from blasts. Health x1.25.',
        'items_as': {hex(HAND): hex(PROXIMITY), hex(INCENDIARY): hex(PROXIMITY), hex(FLASH): hex(PROXIMITY)},
        'stack_max': {'0x010A': 10}, 'mine_damage': 0.5, 'mine_blast_m': 2.5, 'mine_blast_fraction': 0.6, 'max_health_mult': 1.25,
        'kill_item': hex(PROXIMITY), 'kill_item_every': 8, 'explosion_damage_mult': 0.5,
        'category_damage': {c: -0.25 for c in ('handgun', 'shotgun', 'smg', 'machine_gun', 'rifle', 'magnum', 'bow', 'launcher', 'flamethrower')},
    },
    'chris_stars': {
        'name': 'Field Kit', 'icon': 'medkit',
        'summary': 'A first aid spray on every arena clear.',
    },
    'chris_heavy_metal': {
        'name': 'Heavy Gunner', 'icon': 'gatling',
        'summary': 'Every shop sells the Gatling gun for 10,000 Naira until he has it. Ammo stacks three times as high.',
        'extra_weapons': ['gatling'], 'ammo_stack_mult': 3, 'shop_weapon': 'gatling', 'shop_weapon_price': 10000,
    },
    'sheva_tribal': {
        'name': 'Hunter', 'icon': 'bow',
        'summary': 'Only her longbow, at level 2. Arrows hit 50 percent harder.',
        'starting_weapon': 'longbow', 'extra_weapons': ['longbow'], 'category_damage': {'bow': 0.5},
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon_level': 2, 'only_build_weapons': True,
    },
    'jill_bsaa': {
        'name': 'Locksmith', 'icon': 'key',
        'summary': 'Opens every chest without a key, and finds three more chests in every arena.',
        'chest_keys_exempt': True, 'extra_chests': 3,
    },
    # Twin Fury rebuilt (the workshop, 2026-12-14; the user: "what if we add more with independent cooldowns that work in
    # diferent ways? Spin would be the ultimate and works with killing enemies, slide (with 2 charges and a small cooldown in
    # between) and sweep are on time cooldown and forward stream is killing and tied to spin, so it takes charges from spin"):
    # four of the boss Jill's moves, each bullet from a barrel (power: its damage). The spin's meter fills one of 4 every 5
    # kills and the spin takes all 4, the stream 2; the sweep is ready 20 s after it ends, each kill 1 s sooner; the slide
    # holds 2, each back 12 s after it is used. duration_seconds: the longest each plays (the spin three turns, 7 s, since the
    # user's playtest of 2026-12-14: "make jill spin more times (longer)"; the stream on LB + B and V since then, A and 1
    # were the game's reload, quick turn and first inventory slot).
    'jill_battle_suit': {
        'name': 'Twin Fury', 'icon': 'dual_smg',
        'summary': 'Four moves with two submachine guns. Hold LB and press RB to spin, R3 to sweep, L3 to slide, B for a stream.',
        'special': {'kind': 'smg_spin', 'name': 'Spin', 'icon': 'smg_spin', 'cooldown_seconds': 1, 'power': 450,
                    'duration_seconds': 7.5, 'charge': {'kind': 'stock', 'stock': 4, 'kills': 5, 'cost': 4},
                    'text': 'Turns three full circles, both guns firing all around. 20 kills fill it.'},
        'special_2': {'kind': 'dual_smg', 'name': 'Sweep', 'icon': 'dual_smg', 'cooldown_seconds': 20, 'power': 70,
                      'duration_seconds': 2.5, 'charge': {'kind': 'long', 'seconds_per_kill': 1},
                      'text': 'Both guns from her sides to the front. 20 s, each kill 1 s sooner.'},
        'special_3': {'kind': 'smg_slide', 'name': 'Slide', 'icon': 'smg_slide', 'cooldown_seconds': 1.5, 'power': 60,
                      'duration_seconds': 2, 'charge': {'kind': 'charges', 'stock': 2, 'seconds': 12},
                      'text': 'Slides ahead on her back, firing. Two charges, each back in 12 s.'},
        'special_4': {'kind': 'smg_stream', 'name': 'Stream', 'icon': 'smg_stream', 'cooldown_seconds': 1, 'power': 60,
                      'duration_seconds': 2.5, 'charge': {'kind': 'shared', 'from': 0, 'cost': 2},
                      'text': 'Both guns straight ahead; the stick aims it. Half the spin\'s meter.'},
    },
    'wesker_midnight': {
        'name': 'Uroboros Speed', 'icon': 'dash',
        'summary': 'A level 2 H and K P8. Hold LB, then RB dash, R3 burst, L3 transform. Dodges a blow every 6 s. Health x0.7.',
        'max_health_mult': 0.7,
        # The boss Wesker's own dodge (the Wesker and Uroboros Wesker workshop, 2026-12-28, "a dodge of his own": "the next
        # blow, shot or grab is dodged, and 6 s later he can dodge again"; every third answered with his Successive Kick).
        'dodge_seconds': 6,
        # 7 m (2026-12-29, the user's test of the boss's whole shift: "Dash works fine, although it should be a bit longer"; 5 m
        # before).
        'special': {'kind': 'dash', 'name': 'Dash', 'icon': 'dash', 'cooldown_seconds': 2, 'power': 7,
                    'duration_seconds': 0.5, 'text': 'Dashes through enemies, or lunges at the one ahead.'},
        'special_2': {'kind': 'burst', 'name': 'Burst', 'icon': 'shockwave', 'cooldown_seconds': 5, 'power': 350,
                      'duration_seconds': 0.4, 'text': 'Knocks down everyone close by.'},
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon': 'h_and_k_p8', 'starting_weapon_level': 2, 'starting_items': {'0x0201': 50},
    },
    'rebecca_stars': {
        'name': 'Field Surgeon', 'icon': 'heal',
        'summary': 'A spray and 2 herbs. Heals x1.3. A spray or mixed herb gives 4 s of invulnerability and 12 s of x1.3 damage.',
        'heal_mult': 1.3, 'heal_buff_fraction': 0.6, 'heal_invulnerable_seconds': 4, 'heal_damage_bonus': 0.3,
        'heal_damage_seconds': 12,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_items': {'0x0304': 1, '0x0305': 2},
    },
    'josh_bsaa': {
        'name': 'Call for Backup', 'icon': 'radio',
        'summary': 'An Uncommon level 2 SIG 556 and 80 rounds. His special calls in Sheva for one arena, every two arenas.',
        'special': {'kind': 'backup', 'name': 'Backup', 'icon': 'radio', 'every_arenas': 2,
                    'text': 'Sheva fights beside him for an arena, every two arenas.'},
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon': 'sig556', 'starting_weapon_rarity': 'uncommon', 'starting_weapon_level': 2,
        'starting_items': {'0x0202': 80},
    },
    'excella_dress': {
        'name': 'Ambition', 'icon': 'crown',
        'summary': 'Every melee kill raises one of seven stats for the run, each up to a cap. Shorter runs fill them faster.',
        # The steps: x1.5 (the user, 2026-11-07: 49 melee kills gave +20 percent damage, +60 percent
        # health and felt weak), now only for a run without a length; the lengths' pace above.
        'melee_kill_stats': EXCELLA_STEPS,
        'melee_kill_caps': {**EXCELLA_CAPS, 'supplies': EXCELLA_SUPPLIES_CAP},
        'melee_kill_gains_by_length': excella_pace(),
    },
    'chris_warrior': {
        'name': 'Brute Force', 'icon': 'shotgun',
        'summary': 'An Uncommon Ithaca M37 and 20 shells, no pistol. Only shotguns, handguns and magnums, all 25 percent harder.',
        'offered_weapons': {'categories': ['shotgun', 'handgun', 'magnum']},
        'category_damage': {'shotgun': 0.25, 'handgun': 0.25, 'magnum': 0.25},
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon': 'ithaca_m37', 'starting_weapon_rarity': 'uncommon', 'starting_items': {'0x0203': 20},
        'only_build_weapons': True,
    },
    'sheva_clubbin': {
        'name': 'Night Shopper', 'icon': 'supplies',
        'summary': '200 Naira to start, Naira x1.2. A free shop reroll. Her Fidelity Card makes every third chest a weapon.',
        'supplies_mult': 1.2, 'free_shop_rerolls': 1,  # 1.5 until 2026-11-11 (the economy by the numbers)
        'charms': [FIDELITY_CARD],  # the Perk Workshop, 2026-11-24
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_supplies': 200,
    },
    'sheva_business': {
        'name': 'Expense Account', 'icon': 'credits',
        # Her own VZ61 from the start: the build is about submachine guns (the user, 2026-11-28: "shouldn't she start with an
        # smg? seen that, that is what she can upgrade").
        'summary': 'An Uncommon level 2 VZ61 and 80 rounds, no pistol. Better loot. SMGs hit x1.3 and upgrade without limit.',
        'starting_weapon': 'vz61',
        # The user, 2026-11-30: "sheva business starts with a horrible pistol and the worst VZ ever, get her a better kickstart
        # and more ammo for the smg, she should only start with the SMG by default, but an upgraded one for starters".
        'starting_weapon_rarity': 'uncommon', 'starting_weapon_level': 2, 'starting_items': {'0x0202': 80},
        'only_build_weapons': True,
        'rarity_shift': 0.8, 'category_damage': {'smg': 0.3}, 'uncapped_upgrades': {'categories': ['smg']},
        # Her costume (Mercenaries slot 15) starts with a gun other than a handgun in her hands, which the run's start cannot
        # take away (the hands' gun stays, StripToPistol): the hands take a pistol (the user, 2026-11-28: "Sheva business
        # take out bow").
        'pistol_in_hand': True,
    },
    # The supported mods' skins (MOD_SKINS below), from their looks (the user, 2026-11-08: "make a
    # nice perk for both based on the vibes and the names"): Excella in a lab suit tries a new
    # compound on her guns every arena; Sheva in Hound Wolf Squad gear carries a flamethrower.
    'excella_experimenter': {
        'name': 'Field Trials', 'icon': 'syringe',
        'summary': 'Every arena her guns carry a random element. Every shop refines a gun at half price. Health x0.8.',
        'arena_element': True, 'refine_every_shop': True, 'refine_price_mult': 0.5, 'max_health_mult': 0.8,
    },
    'sheva_hound_wolf': {
        'name': 'Scorched Earth', 'icon': 'wolf',
        # Fuel x1.5, not x2, on the base refuel halved (2026-11-11, the user: "flamethrower need to be nerfed").
        # A rare flamethrower and a pistol in hand, not her costume's M3 (2026-11-11, the user: "get sheva's
        # mod skin a better flamethrower, make it be rare from the beggining", "she also starts with an M3,
        # make her start with a pistol").
        # Incendiary only on her flamethrower and launchers (the user, 2026-11-24: "only their category"); her other guns
        # keep the element they rolled.
        'summary': 'A pistol and a rare flamethrower that refuels faster. Flamethrower and launcher hits burn. Naira x0.75.',
        'starting_weapon': 'flamethrower', 'starting_weapon_rarity': 'rare', 'pistol_in_hand': True,
        'fuel_regen_mult': 1.5, 'gun_elements': ['incendiary'], 'gun_elements_categories': ['flamethrower', 'launcher'],
        'supplies_mult': 0.75,
    },
    # Jill in her Raccoon City clothes (Jill HDR Casual): RE3's Last Escape. Reworked (the user, 2026-11-24: "jill classic has
    # multiple elements and her style feels uninspired for her"; their pick: the dodge and the launcher rounds): RE3's two
    # signatures, the Perfect Dodge and the gunpowder (the Reloading Tool's rounds), in place of three elements on every
    # gun; RE3's arsenal (handguns, shotguns, the grenade launcher).
    'jill_classic': {
        'name': 'Last Escape', 'icon': 'launcher',
        'summary': 'Her timed dodge freezes enemies nearby and her next 3 shots crit. Her Reloading Tool makes launcher rounds.',
        'starting_weapon': 'grenade_launcher',
        'offered_weapons': {'categories': ['handgun', 'shotgun', 'launcher']},
        'usable_weapons': {'categories': ['handgun', 'shotgun', 'launcher']},
        'max_health_mult': 0.9,
        'special': {'kind': 'perfect_dodge', 'name': 'Perfect Dodge', 'icon': 'dash', 'cooldown_seconds': 4,
                    'duration_seconds': 0.7, 'power': 3, 'text': 'Dodging a blow freezes enemies nearby. Next 3 shots crit.'},
        'charms': [RELOADING_TOOL],
    },
    # Leon's two (Leon Definitive Edition): Darkside Chronicles' rookie, RE4's jacket and its merchant.
    'leon_dsc': {
        'name': 'Lucky Rookie', 'icon': 'badge',
        'summary': 'A level 2 M92F, 50 rounds. Once an arena he survives a lethal hit at 30 percent health. Handguns x1.25.',
        'category_damage': {'handgun': 0.25}, 'max_health_mult': 0.85,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon': 'm92f', 'starting_weapon_level': 2, 'starting_items': {'0x0201': 50},
    },
    'leon_jacket': {
        'name': 'Best Customer', 'icon': 'credits',
        'summary': '200 Naira to start. Every shop has a half-price refine and a free RESTOCK. Better rarities. Naira x0.8.',
        'refine_every_shop': True, 'refine_price_mult': 0.5, 'free_shop_rerolls': 1, 'rarity_shift': 0.3, 'supplies_mult': 0.8,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_supplies': 200,
    },
    # Ada's three (the Ada Bundle in Sheva's Default, Clubbin and Tribal slots, 2026-11-17): a red-topped
    # agent with her network, RE4's Assignment Ada in black, and RE4's red dress (Separate Ways) with the
    # semi-auto rifle she covers Leon with there (no bow: the user, 2026-11-23, "ada with the "crossbow" or
    # whatever, drop it, make something else"). A slot whose costume holds another gun hands her its pistol
    # (pistol_in_hand).
    'ada_agent': {
        'name': 'Intel Network', 'icon': 'radio',
        # The Px4, held her way (the bundle's uWp1f: the game's Px4, with new hand movements for it).
        'summary': 'Her own Px4. Every shop has a free RESTOCK and better rarities. Handgun damage x1.25. Naira x0.85.',
        'starting_weapon': 'px4', 'free_shop_rerolls': 1, 'rarity_shift': 0.2, 'category_damage': {'handgun': 0.25},
        'supplies_mult': 0.85, 'pistol_in_hand': True,
    },
    'ada_assignment': {
        'name': 'Assignment', 'icon': 'smg',
        'summary': 'Starts with a rare MP5. SMGs and rifles hit 25 percent harder. Health x0.9.',
        'starting_weapon': 'h_and_k_mp5', 'starting_weapon_rarity': 'rare', 'category_damage': {'smg': 0.25, 'rifle': 0.25},
        'max_health_mult': 0.9, 'pistol_in_hand': True,
    },
    'ada_red_dress': {
        'name': 'Separate Ways', 'icon': 'rifle',
        # Its pickups-into-ammo rule went (the user's pick, 2026-11-24: headshot refunds).
        'summary': 'Only a rare PSG-1 and 20 rounds. Rifles hit 40 percent harder, and a rifle headshot gives its round back.',
        'starting_weapon': 'psg1', 'starting_weapon_rarity': 'rare', 'category_damage': {'rifle': 0.4},
        'headshot_refund': {'rifle': 1.0},
        'pistol_in_hand': True,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_items': {'0x0204': 20}, 'only_build_weapons': True,
    },
    # The tester (the user, 2026-11-22: "can you give me a character just for me, who has infinite
    # rocket launcher and infinite machinegun to test bosses and stuff myself"): both never run out
    # (the adapter marks them the way the game's own Infinite Ammo bonus does).
    # Every machine gun (RE5's own class: the AK-74 and SIG 556; the Gatling never uses rounds anyway,
    # weapon table +0x14) and the rocket launcher, which is otherwise thrown away after its one shot.
    # 2026-11-22, the user: "make my tester character have only the flamethrower and let me select
    # what element my gun has from the special menu": the flamethrower alone (the pistol goes:
    # only_build_weapons), and its special opens a screen of every element and its evolution for the
    # gun in hand. The fuel is not made infinite: the adapter tells the game's flame is firing by its
    # fuel going down (it refills by itself).
    'tester_kit': {
        'name': 'Test Kit', 'icon': 'fire',
        'summary': 'Starts with the flamethrower only. Its special picks the gun, its level and its element. For testing.',
        'more_starting_weapons': ['flamethrower'], 'only_build_weapons': True,
        'special': {'kind': 'element_pick', 'name': 'Element', 'icon': 'flash'},
    },
    # Rebecca in winter gear (Winter Outfit by Angeltitilxyz, 2026-11-10, the user: "give it the whole
    # ordeal"): a medic out in the cold, her rounds freezing what they hit. Cryo freezes on a tenth
    # of the hits and the next hit shatters (weapons.json elements).
    'rebecca_winter': {
        'name': 'Cold Snap', 'icon': 'snowflake',
        # Cryo only on her rifles and handguns (the user, 2026-11-24: "only their category").
        'summary': 'An Uncommon PSG-1 and 20 rounds. Rifles and handguns are Cryo. Rifle damage x1.25. Heals x0.8.',
        'gun_elements': ['cryo'], 'gun_elements_categories': ['rifle', 'handgun'], 'category_damage': {'rifle': 0.25},
        'heal_mult': 0.8,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_weapon': 'psg1', 'starting_weapon_rarity': 'uncommon', 'starting_items': {'0x0204': 20},
    },
    'sheva_fairy_tale': {
        'name': 'Enchanted Arms', 'icon': 'star',
        'summary': 'Only a legendary M3 and 30 shells. The M3 upgrades without limit.',
        'starting_weapon': 'm3', 'starting_weapon_rarity': 'legendary', 'uncapped_upgrades': {'ids': ['m3']},
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_items': {'0x0203': 30}, 'only_build_weapons': True,
    },
    'wesker_stars': {
        'name': 'Iron Fist', 'icon': 'fist',
        # Only his own three guns: the S and W M500 (Midnight Wesker's) sat sideways on his body
        # and fired from there, never in his hand (user playtest 2026-11-07); his model holds
        # what the game gives him.
        'summary': 'His melee hits three times as hard. He can only use his own Samurai Edge, Lightning Hawk and Hydra.',
        'usable_weapons': {'ids': ['samurai_edge', 'l_hawk', 'hydra']}, 'melee_damage': 2.0,
    },
    # Wesker in his RE4 clothes (the Albert Wesker (RE4) mod, 2026-11-17, the user: "add it to the Wesker
    # Skins menu and make all the perks and stuff for him"): RE4's Mercenaries Wesker, a silenced magnum
    # handgun (the Killer7) and his palm strike. The mod stands in for S.T.A.R.S. Wesker, whose model
    # holds only his own three guns (see wesker_stars), so his are those.
    'wesker_re4': {
        'name': 'Mastermind', 'icon': 'shades',
        'summary': 'A rare Lightning Hawk. Magnum damage x1.3, melee x2. Only his Samurai Edge, Lightning Hawk and Hydra.',
        'usable_weapons': {'ids': ['samurai_edge', 'l_hawk', 'hydra']},
        'starting_weapon': 'l_hawk', 'starting_weapon_rarity': 'rare',
        'category_damage': {'magnum': 0.3}, 'melee_damage': 1.0,
    },
    # ---- Skins round 1 (the user's Skin Workshop picks, 2026-11-30) ----
    # HUNK, RE2 Remake: RE2's fourth survivor, his MP5 alone ("Fourth Survivor").
    'hunk_re2r': {
        'name': 'Fourth Survivor', 'icon': 'smg',
        'summary': 'Only an MP5 and 90 rounds. Each kill has a 1 in 4 chance to refill a third of its magazine. Health x0.9.',
        'starting_weapon': 'h_and_k_mp5', 'only_build_weapons': True, 'starting_items': {'0x0202': 90},
        'kill_refill': {'chance': 0.25, 'fraction': 0.34}, 'max_health_mult': 0.9,
    },
    # HUNK, Mr. Death: Grim Reaper, and the user's note "Kill chains get him goodies, the more he chains the better it is".
    # Each melee kill raises one of four stats (Excella's Ambition's rule, smaller caps: ten gains each).
    'hunk_death': {
        'name': 'Grim Reaper', 'icon': 'skull',
        'summary': 'Melee kills raise his damage, defence, health or crit, up to a cap. Kill chains earn items. Heals x0.75.',
        'melee_kill_stats': {'damage': 0.05, 'defense': 0.035, 'max_health': 0.05, 'crit': 0.015},
        'melee_kill_caps': {'damage': 0.5, 'defense': 0.35, 'max_health': 0.5, 'crit': 0.15},
        'heal_mult': 0.75,
        'chain_items': [{'at': 5, 'item': hex(HAND), 'amount': 1}, {'at': 10, 'item': hex(GREEN_HERB_ITEM), 'amount': 1},
                        {'at': 15, 'item': hex(INCENDIARY), 'amount': 2}, {'at': 20, 'item': hex(SPRAY), 'amount': 1},
                        {'at': 30, 'item': hex(HAND), 'amount': 3}],
    },
    # Claire: Degeneration's Harvardville; Ultimate's two looks, Rockfort Island and Shotgun Rush. Each starts with the gun
    # its rule is about (my addition: the picks name the rule, not the gun; the user, 2026-11-30, on Claire: "We need to
    # refine and find something more fun and imaginative than this").
    # Each with a twist on her charge (the rework): Harvardville's kills bring it sooner, Rockfort's sets them burning,
    # Shotgun Rush's makes the next shots critical.
    'claire_degeneration': {
        'name': 'Harvardville', 'icon': 'handgun',
        'summary': 'A level 2 M92F. Handgun damage x1.3, ammo capacity x2. Each kill brings her charge 1 s sooner. Shotguns x0.8.',
        'starting_weapon': 'm92f', 'starting_weapon_level': 2,
        'category_damage': {'handgun': 0.3, 'shotgun': -0.2}, 'stack_mult': {hex(HANDGUN_AMMO_ITEM): 2},
        'special_refund_per_kill': 1.0,
    },
    'claire_ultimate': {
        'name': 'Rockfort Island', 'icon': 'fire',
        'summary': 'A grenade launcher whose hits burn, plus a flame round every 8 kills. Her charge burns too. Health x0.9.',
        'starting_weapon': 'grenade_launcher', 'gun_elements': ['incendiary'], 'gun_elements_categories': ['launcher'],
        'kill_item': '0x020E', 'kill_item_every': 8, 'max_health_mult': 0.9, 'special_burns': True,
    },
    'claire_ultimate_two': {
        'name': 'Shotgun Rush', 'icon': 'shotgun',
        'summary': 'An Ithaca M37 and 12 shells. Shotguns hit 30 percent harder. After her charge, 3 shots crit. Handguns x0.8.',
        'starting_weapon': 'ithaca_m37', 'starting_items': {'0x0203': 12},
        'category_damage': {'shotgun': 0.3, 'handgun': -0.2},
        'kill_refill': {'chance': 0.5, 'fraction': 0.05, 'categories': ['shotgun']}, 'special_sure_crits': 3,
    },
    # Krauser: Soldier of Fortune, with his bow and arrows (the user: "Use his bow, and add arrows, right now bows are
    # infinite, check that, so he needs arrows to play and he can get them back also by kiling melee (including mutated
    # arm)"). The game's longbow never uses a round (its weapon record's flag, research/re5-engine-map.md); his does.
    'krauser_face_paint': {
        'name': 'Soldier of Fortune', 'icon': 'credits',
        'summary': 'A laser longbow and 20 arrows, more from melee kills and clears. 50 Naira a kill, prices x0.8. Health x0.9.',
        'starting_weapon': 'longbow', 'extra_weapons': ['longbow'],
        # The user, 2026-11-30: "make his bow have a laser".
        'bow_laser': True,
        # Tighter (the user's pick, 2026-11-30; it was 30, 60, 2 and 10).
        'bow_arrows': {'start': 20, 'max': 40, 'per_melee_kill': 1, 'per_clear': 6},
        'kill_supplies': 50, 'shop_price_mult': 0.8, 'max_health_mult': 0.9,
    },
    # Piers (the Piers Nivans Pack over Barry since 2026-12-02; Super Piers over S.T.A.R.S. Wesker before): Anti-Materiel, a dash
    # (the mod's own move) as his special. Every look of the pack has it (PIERS_LOOKS below).
    'piers_asia': {
        'name': 'Anti-Materiel', 'icon': 'rifle',
        'summary': 'Only a rare PSG-1 and 20 rounds. His special is a dash. Health x0.9.',
        'starting_weapon': 'psg1', 'starting_weapon_rarity': 'rare', 'only_build_weapons': True, 'starting_items': {'0x0204': 20},
        'special': {'kind': 'dash', 'name': 'Dash', 'icon': 'dash', 'cooldown_seconds': 2, 'power': 5, 'duration_seconds': 0.5,
                    'text': 'Dashes through enemies, or lunges at the one ahead.'},
        'max_health_mult': 0.9,
    },
    # Ada, Damnation (over Fairy Tale Sheva, whose costume holds the M3: a pistol in hand).
    'ada_damnation': {
        'name': 'Femme Fatale', 'icon': 'star',
        'summary': 'Melee hits twice as hard, and a melee kill heals 5 percent. Health x0.85.',
        'melee_damage': 1.0, 'melee_kill_heal': 0.05, 'max_health_mult': 0.85, 'pistol_in_hand': True,
    },
    # Chris, Western Gunslinger (over Safari Chris): High Noon. The user's note: "we need to find more magnum or whatever
    # revolver models to be able to add to the game".
    'chris_gunslinger': {
        'name': 'High Noon', 'icon': 'magnum',
        'summary': 'A level 2 S and W M29 and 12 rounds. Only handguns and magnums. A headshot gives its round back.',
        'starting_weapon': 'm29', 'starting_weapon_level': 2, 'starting_items': {hex(MAGNUM_AMMO_ITEM): 12},
        'offered_weapons': {'categories': ['handgun', 'magnum']}, 'usable_weapons': {'categories': ['handgun', 'magnum']},
        'headshot_refund': {'handgun': 1.0, 'magnum': 1.0},
    },
    # Chris, RE6 (over S.T.A.R.S. Chris): Alpha Team.
    'chris_re6': {
        'name': 'Alpha Team', 'icon': 'flag',
        'summary': 'An Uncommon SIG 556 and 60 rounds. Machine guns hit 25 percent harder. A grenade every clear. Handguns x0.8.',
        'starting_weapon': 'sig556', 'starting_weapon_rarity': 'uncommon', 'starting_items': {hex(MG_AMMO_ITEM): 60},
        'category_damage': {'smg': 0.25, 'machine_gun': 0.25, 'handgun': -0.2}, 'clear_items': {hex(HAND): 1},
    },
    # Sheva, National Defence Force (over BSAA Sheva, the no-camouflage file: the user's "Use plain"): Home Guard.
    'sheva_andf': {
        'name': 'Home Guard', 'icon': 'shield',
        'summary': 'An Uncommon AK-74 and 60 rounds. Machine gun ammo stacks 50 percent higher. Handguns x0.8.',
        'starting_weapon': 'ak74', 'starting_weapon_rarity': 'uncommon', 'starting_items': {hex(MG_AMMO_ITEM): 60},
        'stack_mult': {hex(MG_AMMO_ITEM): 1.5}, 'category_damage': {'handgun': -0.2},
    },
    # Sherry's three looks (the forum's Sherry (RE6) by -IronSoul-, one download each): her builds are mine, the user picked
    # her trait and unlock.
    'sherry_asia': {
        'name': 'Field Agent', 'icon': 'handgun',
        'summary': 'A level 2 Px4 and 50 rounds. Handguns hit 25 percent harder. Health x0.9.',
        'starting_weapon': 'px4', 'starting_weapon_level': 2, 'starting_items': {hex(HANDGUN_AMMO_ITEM): 50},
        'category_damage': {'handgun': 0.25}, 'max_health_mult': 0.9,
    },
    'sherry_edonia': {
        'name': 'Edonia Breakout', 'icon': 'smg',
        'summary': 'An Uncommon MP5 and 60 rounds. Machine guns hit 20 percent harder. A flash grenade every clear.',
        'starting_weapon': 'h_and_k_mp5', 'starting_weapon_rarity': 'uncommon', 'starting_items': {hex(MG_AMMO_ITEM): 60},
        'category_damage': {'smg': 0.2, 'machine_gun': 0.2}, 'clear_items': {hex(FLASH): 1},
    },
    'sherry_schoolgirl': {
        'name': 'Hall Pass', 'icon': 'flash',
        'summary': 'A flash grenade every 4 kills. Her flashes also stun masked Majini, and 3 s longer. Gun damage x0.9.',
        'kill_item': hex(FLASH), 'kill_item_every': 4, 'flash_masked': True, 'flash_extra_seconds': 3,
        'category_damage': {g: -0.1 for g in GUNS},
    },
    'sherry_monitor': {
        'name': 'Under Watch', 'icon': 'medkit',
        'summary': 'Heals x1.3. A spray or mixed herb makes her invulnerable for 3 seconds. Health x0.9.',
        'heal_mult': 1.3, 'heal_buff_fraction': 0.6, 'heal_invulnerable_seconds': 3, 'max_health_mult': 0.9,
    },
    'barry_stars': {
        'name': 'Old Reliable', 'icon': 'magnum',
        'summary': 'An S and W M29 that upgrades without limit, and 12 more rounds. Health x1.5.',
        'starting_weapon': 'm29', 'uncapped_upgrades': {'ids': ['m29']}, 'max_health_mult': 1.5,
    # The better starts (the user, 2026-11-30, the Character Workshop's picks).
        'starting_items': {'0x0209': 12},
    },
}
for pid, (name, desc, effects) in skin_traits.items():
    perks.append(perk(pid, name, desc, 'skin', effects, tags=['skin']))
# ---- Curses: a "?" stop's price or bad luck (configs/stops.json; the user's Run Events Workshop answers, 2026-12-02:
# Frailty "When you shoot it deals damage to you, but when you kill you heal more, and you don't use ammo anymore"; Dull
# Blades "A specific weapon type deal less damage"; Empty Pockets "Your weapons use naira to shoot, the more damage it deals
# the more naira it uses"; Marked and Shaky Hands kept as drawn). Routes' curse_chance stays 0. Frailty and Empty Pockets
# reworked 2026-12-20 (the Frailty Rework workshop: endless ammo and a heal on every kill made them the way to arena 80 and
# 210): Frailty "Shooting takes your blood" at half a percent of the full health for every 1,000 damage the guns deal, Empty
# Pockets 10 Naira for every 100; both by the health the hits take off (a miss and the damage past a kill are free), guns
# use their ammo as always and kills heal nothing. ----
def dull(category, label):
    return perk('curse_dull_' + category, 'Dull Blades: ' + label, 'Curse. Your ' + label.lower() + ' deal 30 percent less damage.', 'curse',
                [{'kind': 'outgoing_damage_mult', 'value': -0.30, 'condition': {'type': 'weapon_category', 'category': category}}], tags=['curse'])


perks += [
    perk('curse_frailty', 'Frailty', 'Curse. Every 1,000 damage your guns deal costs half a percent of your health.',
         'curse', [{'kind': 'health_per_1000_damage', 'fraction': 0.005}], tags=['curse']),
    perk('curse_dull_blades', 'Dull Blades: Handguns', 'Curse. Your handguns deal 30 percent less damage.', 'curse',
         [{'kind': 'outgoing_damage_mult', 'value': -0.30, 'condition': {'type': 'weapon_category', 'category': 'handgun'}}], tags=['curse']),
    dull('shotgun', 'Shotguns'),
    dull('smg', 'Machine Pistols'),
    dull('rifle', 'Rifles'),
    dull('magnum', 'Magnums'),
    perk('curse_empty_pockets', 'Empty Pockets', 'Curse. Every 100 damage your guns deal costs 10 Naira.',
         'curse', [{'kind': 'supplies_per_damage', 'value': 0.1}], tags=['curse']),
    perk('curse_marked', 'Marked', 'Curse. A big one breaks into every arena.', 'curse', [{'kind': 'break_in_each_arena'}], tags=['curse']),
    perk('curse_shaky_hands', 'Shaky Hands', 'Curse. No critical hits.', 'curse', [{'kind': 'no_crits'}], tags=['curse']),
]

# ---- A "?" stop's perks: only a stop gives them, for the rest of the run (never listed, sold or kept; the user's picks on
# the Run Events Workshop: Blood Money, Last Breath, Clean Hands, Hot Streak, Thick Skin, Brawler, Executioner, Uroboros
# Strain kept; Adrenaline to change, "No already existing perks, we should see this as artifacts, perks that are not
# already in the game": Black Card in its place). ----
stop_perks = [
    perk('stop_blood_money', 'Blood Money', 'Kills pay 60 percent more Naira. You take 10 percent more damage.', 'support',
         [{'kind': 'supplies_kill_mult', 'value': 0.6}, {'kind': 'incoming_damage_mult', 'value': 0.1}], rarity='uncommon', tags=['supplies']),
    perk('stop_last_breath', 'Last Breath', 'Once an arena, a killing blow leaves you at a quarter of your health.', 'support',
         [{'kind': 'cheat_death', 'per_arena': 1, 'leave_hp_fraction': 0.25}], rarity='epic', tags=['defense']),
    perk('stop_clean_hands', 'Clean Hands', 'An arena cleared without a hit pays 3,000 Naira.', 'support',
         [{'kind': 'supplies_on_arena_clear', 'amount': 3000, 'require_no_damage': True}], rarity='uncommon', tags=['supplies']),
    perk('stop_hot_streak', 'Hot Streak', 'Each kill within 5 seconds of the last adds 4 percent damage, up to 40.', 'support',
         [{'kind': 'outgoing_damage_mult', 'condition': {'type': 'kill_streak', 'window_seconds': 5, 'per_kill': 0.04, 'max_bonus': 0.4}}],
         rarity='rare', tags=['damage']),
    perk('stop_thick_skin', 'Thick Skin', 'You take 12 percent less damage.', 'support',
         [{'kind': 'incoming_damage_mult', 'value': -0.12}], rarity='uncommon', tags=['defense']),
    perk('stop_brawler', 'Brawler', '35 percent more damage for 4 seconds after a melee hit.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.35, 'condition': {'type': 'after_melee', 'window_seconds': 4}}], rarity='uncommon',
         tags=['damage']),
    perk('stop_executioner', 'Executioner', '40 percent more damage to enemies under a quarter of their health.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.4, 'condition': {'type': 'target_hp_below', 'fraction': 0.25}}], rarity='rare',
         tags=['damage']),
    perk('stop_uroboros_strain', 'Uroboros Strain', '25 percent more damage. A fifth less max health.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.25}, {'kind': 'max_health_mult', 'value': -0.2}], rarity='epic', tags=['damage']),
    perk('stop_black_card', 'Black Card', 'A Tricell executive card. Everything in the shop costs a quarter less.', 'support',
         [{'kind': 'shop_discount', 'value': 0.25}], rarity='rare', tags=['supplies']),
    # The Ammo on Bosses workshop (2026-12-10, the user's pick B for "where": "Boss fights for everyone, plus a new run-only
    # perk you can find that makes it work in every arena"; "it should be rare").
    # Normal arenas keep the crates as they were (the Better Resupply on Bosses workshop, 2026-12-25, quick pick: do): a boss's
    # are bigger and come sooner, so "as on a boss" went from the text.
    perk('stop_supply_line', 'Supply Line', 'Run dry in any arena and a supply crate drops for you.', 'support',
         [{'kind': 'supply_crates_everywhere'}], rarity='rare', tags=['items']),
    # Wesker's Test's prize (the Next Improvements workshop, 2026-12-10, "Prove him wrong": "a new run-only perk, Wesker's
    # Approval (a melee kill reloads the gun in your hands)"): only his test gives it (stop_prize), never a random one.
    perk('stop_weskers_approval', "Wesker's Approval", 'A melee kill reloads the gun in your hands, free.', 'support',
         [{'kind': 'reload_on_melee_kill'}], rarity='epic', tags=['ammo']),
    # The Signal Flare's crate (the Next Improvements workshop, 2026-12-10: "The crate: a gun upgrade, full health plus 25 max
    # health for the run, or a rare item. You pick one."): only the crate offers it (stop_prize); taken, it heals in full.
    perk('stop_field_medkit', 'Field Medkit', 'A quarter more max health for the rest of the run, and a full heal the first time you are hurt.', 'support',
         [{'kind': 'max_health_mult', 'value': 0.25}], rarity='rare', tags=['defense']),
    # MrPatriot's perks (Discord #suggestions "Perk Ideas:", 2026-12-11; the Perk ideas workshop, 2026-12-14: "run-only
    # perks found at the ? stops", his names kept). Lazy Killer "6 s, as written"; The Merchant: "everything sells at half,
    # we can make a perk that sells stuff at 75%"; Dog Whisperer "x1.5 on every beast"; Unionized on the bosses and the
    # champion fights. The co-op two (Healthy Relationship, Combo Master) wait for the team perks.
    perk('stop_lazy_killer', 'Lazy Killer', 'A kill keeps your chain going for 6 seconds, not 3.5.', 'support',
         [{'kind': 'chain_seconds', 'value': 6}], rarity='common', tags=['score']),
    perk('stop_merchant', 'The Merchant', 'Everything you sell pays three quarters of its price, not half.', 'support',
         [{'kind': 'sale_fraction', 'value': 0.75}], rarity='rare', tags=['supplies']),
    perk('stop_dog_whisperer', 'Dog Whisperer', 'Dogs, Bui Kichwa and Kipepeo take 50 percent more damage.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.5, 'condition': {'type': 'target_class', 'classes': ['uEm30', 'uEm0b', 'uEm0c']}}],
         rarity='common', tags=['damage']),
    perk('stop_unionized', 'Unionized', 'Bosses and champions take 50 percent more damage.', 'support',
         [{'kind': 'outgoing_damage_mult', 'value': 0.5, 'condition': {'type': 'target_boss'}}], rarity='rare', tags=['damage']),
]
for sp in stop_perks:
    sp['run_only'] = True
    if sp['id'] in ('stop_weskers_approval', 'stop_field_medkit'):
        sp['stop_prize'] = True
    if sp['id'] == 'stop_field_medkit':
        sp['heal_on_take'] = 1.0
perks += stop_perks

# Icons the menus show next to each listed perk (configs/icons/<icon>.png, drawn by scripts/make_icons.py).
ICONS = {
    'chris_veteran': 'medal', 'chris_pocket_grenades': 'grenade', 'sheva_field_training': 'heal',
    'sheva_flash_tactics': 'flash', 'jill_battle_instinct': 'crosshair', 'wesker_firestarter': 'syringe',
    'josh_squad_tactics': 'supplies', 'barry_demolition_man': 'explosion', 'rebecca_combat_medic': 'medkit',
    'excella_executive_bonus': 'supplies', 'supply_grenades': 'grenade', 'supply_flash': 'flash',
    'supply_incendiary': 'fire', 'supply_spray': 'medkit', 'supply_ammo': 'ammo', 'chris_shotgun': 'shotgun',
    'sheva_smg': 'smg', 'jill_smg': 'smg', 'wesker_magnum': 'magnum', 'josh_magnum': 'magnum', 'barry_smg': 'smg',
    'rebecca_rifle': 'rifle', 'excella_rifle': 'rifle', 'second_wind': 'second_wind', 'last_stand': 'last_stand',
    'adrenaline_shield': 'shield', 'field_medic': 'heal', 'clean_sweep': 'supplies',
    'chris_boulder_puncher': 'fist', 'chris_iron_grip': 'chain', 'sheva_scavenger': 'ammo', 'sheva_sharpshooter': 'rifle',
    'jill_weapon_expert': 'handgun', 'jill_finisher': 'skull', 'wesker_superior_being': 'shades', 'wesker_predator': 'lunge',
    'josh_field_commander': 'flag', 'josh_point_man': 'smg', 'barry_magnum_specialist': 'magnum', 'barry_trap_setter': 'mine',
    'rebecca_chemist': 'herb', 'rebecca_steady_nerves': 'rifle', 'excella_hostile_takeover': 'credits',
    'excella_golden_parachute': 'parachute',
    'leon_roundhouse': 'boot', 'leon_suplex': 'fist', 'leon_agent_training': 'crosshair', 'leon_matilda': 'handgun',
    'ada_butterfly': 'star', 'ada_grapple': 'chain', 'ada_double_agent': 'credits', 'ada_assassin': 'crosshair', 'ada_bowgun': 'smg',
    'lady_survivor': 'second_wind', 'lady_funding': 'ammo', 'lady_training': 'bolt', 'lady_breaker': 'shotgun',
    'hunk_neck_snap': 'fist', 'hunk_sole_survivor': 'second_wind', 'hunk_umbrella_cleaner': 'grenade', 'hunk_rocket': 'rocket',
    'claire_redfield_grit': 'last_stand', 'claire_biker': 'dash', 'claire_survivor_kit': 'herb', 'claire_escape_artist': 'key', 'claire_launcher': 'launcher',
    'krauser_mutated_arm': 'lunge', 'krauser_knife_master': 'fist', 'krauser_plaga_hunter': 'bow', 'krauser_quiver': 'ammo',
    'piers_overcharge': 'bolt', 'piers_marksman': 'crosshair', 'piers_mutation': 'bolt', 'piers_rifle': 'rifle',
    'sherry_regeneration': 'heal', 'sherry_g_virus': 'syringe', 'sherry_dso_agent': 'crosshair', 'sherry_stun_rod': 'bolt',
    'stop_blood_money': 'supplies', 'stop_last_breath': 'second_wind', 'stop_clean_hands': 'supplies', 'stop_hot_streak': 'fire',
    'stop_thick_skin': 'shield', 'stop_brawler': 'fist', 'stop_executioner': 'skull', 'stop_uroboros_strain': 'syringe',
    'stop_black_card': 'credits', 'stop_supply_line': 'ammo', 'stop_weskers_approval': 'shades', 'stop_field_medkit': 'medkit',
    'stop_lazy_killer': 'clock', 'stop_merchant': 'credits', 'stop_dog_whisperer': 'wolf', 'stop_unionized': 'crown', 'curse_frailty': 'skull', 'curse_dull_blades': 'skull', 'curse_dull_shotgun': 'skull',
    'curse_dull_smg': 'skull', 'curse_dull_rifle': 'skull', 'curse_dull_magnum': 'skull', 'curse_empty_pockets': 'skull',
    'curse_marked': 'skull', 'curse_shaky_hands': 'skull',
}
for p in perks:
    if p['id'] in ICONS:
        p['icon'] = ICONS[p['id']]

doc = {
    '_comment': ("Perks are per character and come only from the mod menu. category: style = the character's way of playing "
                 "(no plain stat perks), supply = what you start with (item_on_start puts game_item into the inventory at the first "
                 "arena; generic ones plus one per character), support = bad situations (low health, lethal hits), skin = a perk a "
                 "skin grants through its starting_passive (never listed; most skins are builds, see characters.json), curse = route modifiers. "
                 "A menu perk's 'build' adds into the run's build (characters.h ApplyPerkBuild: damage by weapon category, melee damage, "
                 "health, heals, supplies, stack sizes, weapons never offered, drops as ammo for the gun in hand, items swapped on pickup, "
                 "grabs broken). Not yet possible: move speed. Item ids: 0x0106 hand grenade, "
                 "0x0107 incendiary, 0x0108 flash, 0x0304 first aid spray, 0x0201 handgun ammo, 0x0102 M92F, 0x0104 Ithaca M37, "
                 "0x0113 MP5, 0x011A L.Hawk."),
    'schema_version': 1,
    'perks': perks,
}
# The run's money is Naira (the user, 2026-11-28: "maybe change to naira"): every text a player reads says so; keys, tags
# and icons keep "supplies".
import re as _re
_NAIRA = _re.compile(r'(?<![_A-Za-z])[Ss]upplies(?![_A-Za-z])')


def naira(obj):
    if isinstance(obj, dict):
        for k, v in obj.items():
            if k in ('description', 'summary', 'name', 'unlock_text', 'text') and isinstance(v, str):
                obj[k] = _NAIRA.sub('Naira', v)
            else:
                naira(v)
    elif isinstance(obj, list):
        for v in obj:
            naira(v)
    return obj


naira(perks)
json.dump(doc, open('configs/perks.json', 'w'), indent=2)
open('configs/perks.json', 'a').write('\n')

# characters.json: a pistol first for everyone, skins carry only their trait, skill pools list the character's perks.
c = json.load(open('configs/characters.json'))
pools = {
    'chris': ['chris_pocket_grenades', 'chris_boulder_puncher', 'chris_iron_grip', 'chris_shotgun'],
    'sheva': ['sheva_flash_tactics', 'sheva_scavenger', 'sheva_sharpshooter', 'sheva_smg'],
    'jill': ['jill_weapon_expert', 'jill_finisher', 'jill_smg'],
    'wesker': ['wesker_superior_being', 'wesker_predator', 'wesker_magnum'],
    'josh': ['josh_field_commander', 'josh_point_man', 'josh_magnum'],
    'barry': ['barry_magnum_specialist', 'barry_trap_setter', 'barry_smg'],
    'rebecca': ['rebecca_chemist', 'rebecca_steady_nerves', 'rebecca_rifle'],
    'excella': ['excella_hostile_takeover', 'excella_golden_parachute', 'excella_rifle'],
    'leon': ['leon_suplex', 'leon_agent_training', 'leon_matilda'],
    'ada': ['ada_grapple', 'ada_double_agent', 'ada_assassin', 'ada_bowgun'],
    'ladyhunk': ['lady_funding', 'lady_training', 'lady_breaker'],
    'hunk': ['hunk_sole_survivor', 'hunk_umbrella_cleaner', 'hunk_rocket'],
    'claire': ['claire_redfield_grit', 'claire_survivor_kit', 'claire_escape_artist', 'claire_launcher'],
    'krauser': ['krauser_knife_master', 'krauser_plaga_hunter', 'krauser_quiver'],
    'piers': ['piers_marksman', 'piers_mutation', 'piers_rifle'],
    'sherry': ['sherry_g_virus', 'sherry_dso_agent', 'sherry_stun_rod'],
}
passives = {'ladyhunk': 'lady_survivor', 'chris': 'chris_veteran', 'sheva': 'sheva_field_training', 'jill': 'jill_battle_instinct', 'wesker': 'wesker_firestarter',
            'josh': 'josh_squad_tactics', 'barry': 'barry_demolition_man', 'rebecca': 'rebecca_combat_medic', 'excella': 'excella_executive_bonus',
            'leon': 'leon_roundhouse', 'ada': 'ada_butterfly', 'hunk': 'hunk_neck_snap', 'claire': 'claire_redfield_grit',
            'krauser': 'krauser_mutated_arm', 'piers': 'piers_overcharge', 'sherry': 'sherry_regeneration'}
passives['claire'] = 'claire_biker'  # the Raccoon City Biker (her rework, 2026-11-30)


def help_lines(text, width=54):
    # The native menu's help line (adapters/re5/src/native_menu.cpp Wrap): two lines of 54.
    lines, line = [], ''
    for word in text.split(' '):
        if line and len(line) + 1 + len(word) > width:
            lines.append(line)
            line = ''
        line = (line + ' ' if line else '') + word
    return lines + ([line] if line else [])


for key, build in BUILDS.items():
    assert len(help_lines(build['summary'])) <= 2, (key, help_lines(build['summary']))
    # The same font, and whole sentences: the menus turned colons and semicolons into commas, and the clipped lists that
    # made read as broken English (Discord, 2026-12-08, "Gramatical errors in some descriptions"). Multipliers are
    # written "Health x0.9", never "+30 percent" or "half again as much".
    assert all(ch.isalnum() or ch in ' ,.-' for ch in build['summary']), (key, build['summary'])
# The PERKS menu shows a perk's description as its help, in the game font (letters, digits,
# space, comma, period, hyphen: no percent sign, plus, colon or slash).
for p in perks:
    if p['category'] in ('style', 'supply', 'support'):
        assert len(help_lines(p['description'])) <= 2, (p['id'], help_lines(p['description']))
        assert all(ch.isalnum() or ch in ' ,.-' for ch in p['description']), (p['id'], p['description'])

# Midnight Wesker opens with the boss Wesker beaten, S.T.A.R.S. Wesker with Uroboros Wesker (the user's
# ladder, 2026-11-07); until one of them is beaten Wesker himself is locked.
SKIN_BOSS_UNLOCKS = {'wesker_midnight': 'boss:uEm81', 'wesker_stars': 'boss:uEm82'}
# Everything but the two base characters is earned (the user, 2026-11-08: "except Sheva base and
# Chris base all the other characters should be unlocked via meta achievements"). A character's first
# skin comes with it; every other skin has its own. Progress is the profile's lifetime stats, shown as
# "2 of 5 done" while locked. unlock_text is drawn by the game font (the menus add the full stop).
def _runs_as(who, name, n):
    text = f'Complete a run as {name}' if n == 1 else f'Complete {n} runs as {name}'
    return {'unlock_kind': 'runs_completed_as', 'unlock_character': who, 'unlock_count': n, 'unlock_text': text}
def _stat(kind, n, text):
    return {'unlock_kind': kind, 'unlock_count': n, 'unlock_text': text}
def _boss(key, text):
    return {'unlock_kind': 'boss_beaten', 'unlock_boss': key, 'unlock_count': 1, 'unlock_text': text}
CHARACTER_UNLOCKS = {
    'ladyhunk': _stat('s_plus_arenas', 10, 'Earn 10 S plus ratings with any character'),
    'jill': _runs_as('chris', 'Chris', 1),
    'josh': _runs_as('sheva', 'Sheva', 1),
    'barry': _stat('total_kills', 500, 'Kill 500 enemies in total'),
    'rebecca': _stat('no_damage_arenas', 5, 'Clear 5 arenas without taking damage'),
    'excella': _stat('credits_earned', 1500, 'Earn 1500 credits in total'),
    'leon': _boss('boss:uEm41', 'Beat Uroboros Mkono'),
    'ada': _boss('boss:uEm84', 'Beat Jill'),
    # Skins round 1 (the user's picks).
    'hunk': _stat('total_kills', 1000, 'Kill 1000 enemies in total'),
    'claire': _runs_as('chris', 'Chris', 3),
    'krauser': _boss('boss:uEm42', 'Beat Uroboros Aheri'),
    'piers': _runs_as('chris', 'Chris', 5),
    'sherry': _stat('total_kills', 1000, 'Kill 1000 enemies in total'),
}
SKIN_UNLOCKS = {
    'jill_fairytale': _stat('jill_mirror', 1, 'An old fight, from the other side'),
    'chris_safari': _runs_as('chris', 'Chris', 2),
    'chris_stars': _stat('s_rank_arenas', 3, 'Earn an S rating in 3 arenas'),
    'chris_warrior': _runs_as('chris', 'Chris', 5),
    'chris_heavy_metal': _stat('total_kills', 1500, 'Kill 1500 enemies in total'),
    'sheva_clubbin': _runs_as('sheva', 'Sheva', 2),
    'sheva_tribal': _stat('total_kills', 250, 'Kill 250 enemies in total'),
    'sheva_business': _stat('credits_earned', 750, 'Earn 750 credits in total'),
    'sheva_fairy_tale': _runs_as('sheva', 'Sheva', 5),
    'sheva_hound_wolf': _stat('best_arena', 8, 'Clear 8 arenas in one run'),
    'jill_battle_suit': _runs_as('jill', 'Jill', 1),
    'jill_classic': _boss('boss:uEm43', 'Beat U-8'),
    'excella_experimenter': _runs_as('excella', 'Excella', 3),
    'leon_jacket': _runs_as('leon', 'Leon', 3),
    'rebecca_winter': _runs_as('rebecca', 'Rebecca', 3),
    'wesker_re4': _runs_as('wesker', 'Wesker', 3),
    'ada_assignment': _runs_as('ada', 'Ada', 2),
    'ada_red_dress': _runs_as('ada', 'Ada', 4),
    # Skins round 1: Mr. Death after 3 runs as HUNK (the page's card); Claire's Ultimate looks after 2 and 4 runs as her (mine:
    # the page did not ask); Western Gunslinger after 4 runs as Chris and RE6 after 5 (the user's); Damnation Ada and the
    # National Defence Force Sheva with their character (the user's).
    'hunk_death': _runs_as('hunk', 'HUNK', 3),
    'claire_ultimate': _runs_as('claire', 'Claire', 2),
    'claire_ultimate_two': _runs_as('claire', 'Claire', 4),
    'chris_gunslinger': _runs_as('chris', 'Chris', 4),
    'chris_re6': _runs_as('chris', 'Chris', 5),
    # Piers's other looks (mine), a run as him apart.
    'piers_driver_blue': _runs_as('piers', 'Piers', 2),
    'piers_driver_yellow': _runs_as('piers', 'Piers', 3),
    'piers_driver_elza': _runs_as('piers', 'Piers', 4),
    'piers_injured': _runs_as('piers', 'Piers', 5),
    'piers_retro': _runs_as('piers', 'Piers', 6),
    # Sherry's other two looks (mine).
    'sherry_edonia': _runs_as('sherry', 'Sherry', 2),
    'sherry_monitor': _runs_as('sherry', 'Sherry', 4),
    'sherry_schoolgirl': _runs_as('sherry', 'Sherry', 6),
}
UNLOCK_FIELDS = ('unlock_kind', 'unlock_count', 'unlock_character', 'unlock_boss', 'unlock_text')
# Supported third-party mods (2026-11-08, the user's list: "not mandatory", "you need to go to the
# original creators mod page and get it to endorse it"). Each is a skin that stands in for a costume
# (its build and trait are that skin's); the player unzips the mod into RogueMercenaries\mods and the
# adapter reads the listed archives from there (adapters/re5/src/file_redirect.cpp). Never shipped
# with this mod. Sizes are of the version checked in game (scripts/test_skin_mod.sh).
# The Piers Nivans Pack's looks: id, name, its folder and picture, its Custom Melee and Default Melee files' sizes.
PIERS_LOOKS = [
    ('piers_asia', 'Asia', 'Piers Asia', '20210326144459_1.jpg', [17070682, 17015878]),
    ('piers_driver_blue', 'Driver Blue', 'Piers Driver (Blue)', '20210326144536_1.jpg', [24598223, 24543423]),
    ('piers_driver_yellow', 'Driver Yellow', 'Piers Driver (Yellow)', '20210326144527_1.jpg', [23648700, 23593900]),
    ('piers_driver_elza', 'Driver Elza Walker', 'Piers Driver (Elza Walker)', '20210326144545_1.jpg', [23129053, 23074253]),
    ('piers_injured', 'Injured', 'Piers Injured', '20210326144519_1.jpg', [25120933, 25066133]),
    ('piers_retro', 'Retro', 'Piers Retro', '20210326144554_1.jpg', [14133938, 14106500]),
]
# Every look plays as Asia's (else a mod skin wears its base's build: Barry's).
for _sid, *_rest in PIERS_LOOKS[1:]:
    BUILDS[_sid] = BUILDS['piers_asia']
MOD_SKINS = [
    {'character': 'excella', 'base': 'excella_dress', 'id': 'excella_experimenter', 'name': 'Experimenter',
     'mod': {'name': 'Excella the Experimenter', 'author': 'TheGrimrose',
             'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/387',
             'files': [{'name': 'uPl05ExcellaNormal.arc', 'size': 13847141}],
             # The costume's emo_vo_1e_e names 24 loose voice clips here, including e_60 and e_51.
             'folders': ['sound\\grimrose\\excella_it'],
             # Its own character select bust, in its copy of the game's Mercenaries archive.
             'portrait': {'file': 'Merce2Resource.arc', 'entry': 'id\\jpn\\merce_dc\\versus_22_360_NOMIP_BM'}}},
    {'character': 'sheva', 'base': 'sheva_fairy_tale', 'id': 'sheva_hound_wolf', 'name': 'Hound Wolf Squad',
     'mod': {'name': 'Hound Wolf Squad Sheva', 'author': 'Angeltitilxyz',
             'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/1177',
             'files': [{'name': 'uPl01ShebaCos4.arc', 'size': 66242900}],
             # Its preview picture, the standing Sheva with the flamethrower.
             'portrait': {'file': 'A.jpg', 'crop': [560, 50, 540, 540]}}},
]
MOD_SKINS.append(
    {'character': 'jill', 'base': 'jill_bsaa', 'id': 'jill_classic', 'name': 'Classic',
     'mod': {'name': 'Jill HDR Casual', 'author': 'kai_e39',
             'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/135',
             # Its four variants of her BSAA outfit's file (gear or not, gloves or not): any one.
             'files': [{'name': 'uPl02JillCos1.arc', 'sizes': [35058761, 34773905, 34708493, 34423428]}],
             # Its preview: the "Gear, Gloves" panel, below its title.
             'portrait': {'file': 'preview.jpg', 'crop': [1250, 180, 416, 416]}}})
# Leon S. Kennedy: a character of his own, worn in Chris's costumes (Leon Definitive Edition by
# kreed and izacky, 2026-11-08, the user: "this has to be his own character with his own perks").
# His voice lines are new files the costumes ask for: their folder is read from the mod too.
if not any(x['id'] == 'leon' for x in c['characters']):
    c['characters'].append({'id': 'leon', 'name': 'Leon S. Kennedy', 'enabled': True, 'starting_weapons': ['m92f', 'm3'],
                            'exclusive_mechanic': '', 'unlock_cost_credits': 0, 'costume_index': 0, 'skins': []})
LEON_MOD = {'name': 'Leon Definitive Edition', 'author': 'kreed, izacky',
            'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/223',
            'folders': ['sound\\bgm\\oto\\emo_voice\\mod\\leon']}
MOD_SKINS += [
    {'character': 'leon', 'base': 'chris_bsaa', 'id': 'leon_dsc', 'name': 'Darkside Chronicles',
     'mod': dict(LEON_MOD, files=[{'name': 'uPl00ChrisNormal.arc', 'size': 60420703}],
                 portrait={'file': 'Leon dsc\\kreedpic.jpg', 'crop': [2020, 0, 900, 900]})},
    # Its archive names its motion sounds as DSC's do (the Normal slot's se_pl00), where the Cos2 class asks for se_pl0006:
    # the class read the game's loose file instead, the one way its sounds differ from DSC's, whose voice is right, and Leon
    # spoke with Chris's voice (2026-12-18, Discord "Jacket Leon has the wrong voice", brody). The game reads a copy with the
    # entry renamed (rm::SkinModFile::rename), as the game's own Cos2 archive names it.
    {'character': 'leon', 'base': 'chris_stars', 'id': 'leon_jacket', 'name': 'Jacket',
     'mod': dict(LEON_MOD, files=[{'name': 'uPl00ChrisCos2.arc', 'size': 90341329,
                                   'rename': [{'from': 'sound\\se\\pl\\se_pl00', 'type': 'rSoundMotionSe',
                                               'to': 'sound\\se\\pl\\se_pl0006'}]}],
                 portrait={'file': 'Leon jacket\\kreedpic.jpg', 'crop': [80, 0, 1200, 1200]})},
]
# Rebecca's Winter (Winter Outfit by Angeltitilxyz, 2026-11-10): her one costume's file, so it stands in
# for S.T.A.R.S. (slot 17), which keeps its own look. Its page: Nexus mod 690 (the user, 2026-11-22).
MOD_SKINS.append(
    {'character': 'rebecca', 'base': 'rebecca_stars', 'id': 'rebecca_winter', 'name': 'Winter',
     'mod': {'name': 'Winter Outfit Rebecca', 'author': 'Angeltitilxyz',
             'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/690',
             'files': [{'name': 'uPl07RebeccaNormal.arc', 'size': 46621903}],
             # Its preview: her bust on black.
             'portrait': {'file': 'screenshot.jpg', 'crop': [490, 0, 940, 940]}}})
# Wesker in his RE4 clothes (Albert Wesker (RE4) (STARS), 2026-11-17): S.T.A.R.S. Wesker's file
# (slot 9, uPl03WeskerCos2.arc; Midnight's is Cos1, adapter.log 2026-11-11), with new voice lines its
# costume asks for (emo_voice\w4, not in the game). Its page: RE4 Wesker Reimagined, the reworked RE4
# Wesker by izacky and kreed that stands in for S.T.A.R.S. Wesker with voice lines (the user's copy
# names izacky, kreed, Freyr95, Cixon64, DimensionalBoy and nealktorce).
MOD_SKINS.append(
    {'character': 'wesker', 'base': 'wesker_stars', 'id': 'wesker_re4', 'name': 'RE4',
     'mod': {'name': 'Albert Wesker (RE4)', 'author': 'izacky, kreed, Freyr95, Cixon64, DimensionalBoy, nealktorce',
             'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/1019',
             'files': [{'name': 'uPl03WeskerCos2.arc', 'size': 38051508}],
             'folders': ['sound\\bgm\\oto\\emo_voice\\w4'],
             # Its preview (a picture 4096 square): his bust, the pistol in his hand.
             'portrait': {'file': 'screenshot.jpg', 'crop': [1040, 80, 1920, 1920]}}})
# Ada Wong: a character of her own, worn in Sheva's outfits (CHAR | Ada Bundle - Sheva, version 3, by
# Cond3mned, Kreed, Nealktorce, Yumiko, Freyr95 and Cixon, 2026-11-17, the user: "do the same thing with
# the new character ADA, that uses Sheva as base"; its page from the user). It replaces Sheva's Default
# (slot 3, uPl01ShebaNormal), Clubbin (4, Cos1) and Tribal (5, Cos2), the Px4's archive (uWp1f: against the
# game's, the same model, textures, sounds and effects; only Jill's Px4 and Chris's M93R hand movements differ)
# and brings her voice lines (emo_voice\mod\adaw). No preview of its own: the user's busts (official
# renders, cut out and cropped 2026-11-17) in the mod's folder as ada_agent.png and so on; without them
# SKINS shows Sheva's bust.
if not any(x['id'] == 'ada' for x in c['characters']):
    c['characters'].append({'id': 'ada', 'name': 'Ada Wong', 'enabled': True, 'starting_weapons': ['m92f'],
                            'exclusive_mechanic': '', 'unlock_cost_credits': 0, 'costume_index': 3, 'skins': []})
# Her rolled pistol is any (the slot's own handgun takes its place in her hands); her Px4 comes as a
# build's gun of its own (Agent), which no swap of the starting pistol takes away.
next(x for x in c['characters'] if x['id'] == 'ada')['starting_weapons'] = ['m92f']
ADA_MOD = {'name': 'Ada Bundle', 'author': 'Cond3mned, Kreed, Nealktorce, Yumiko, Freyr95, Cixon',
           'url': 'https://www.nexusmods.com/residentevil5goldedition/mods/1091',
           'folders': ['sound\\bgm\\oto\\emo_voice\\mod\\adaw']}
ADA_GUN = {'name': 'uWp1f.arc', 'size': 1035170}
MOD_SKINS += [
    {'character': 'ada', 'base': 'sheva_bsaa', 'id': 'ada_agent', 'name': 'Agent',
     'mod': dict(ADA_MOD, files=[{'name': 'uPl01ShebaNormal.arc', 'size': 21215645}, ADA_GUN], portrait={'file': 'ada_agent.png'})},
    # Sheva's slot 4 (Clubbin') loads uPl01ShebaCos2 and slot 5 (Tribal) Cos1: the bundle's Cos1 is
    # Assignment, its Cos2 the red dress (seen in game 2026-11-21).
    {'character': 'ada', 'base': 'sheva_tribal', 'id': 'ada_assignment', 'name': 'Assignment',
     'mod': dict(ADA_MOD, files=[{'name': 'uPl01ShebaCos1.arc', 'size': 100704300}, ADA_GUN], portrait={'file': 'ada_assignment.png'})},
    {'character': 'ada', 'base': 'sheva_clubbin', 'id': 'ada_red_dress', 'name': 'Red Dress',
     'mod': dict(ADA_MOD, files=[{'name': 'uPl01ShebaCos2.arc', 'size': 25572120}, ADA_GUN], portrait={'file': 'ada_red_dress.png'})},
]
# Skins round 1 (the user's Skin Workshop answers, 2026-11-30): four characters of their own in the game's costumes, and four
# more skins. Archive names, sizes and voice folders are from each mod's Nexus file listing (2026-11-30); nothing of a mod
# ships. Pictures for the SKINS screen wait until the mods are in the user's mods folder (their files' crops).
NX = 'https://www.nexusmods.com/residentevil5goldedition/mods/'
ROUND1_CHARACTERS = [
    {'id': 'hunk', 'name': 'HUNK', 'starting_weapons': ['m92f'], 'costume_index': 2},
    {'id': 'claire', 'name': 'Claire Redfield', 'starting_weapons': ['m92f'], 'costume_index': 3},
    {'id': 'krauser', 'name': 'Jack Krauser', 'starting_weapons': ['h_and_k_p8'], 'costume_index': 5},
    {'id': 'piers', 'name': 'Piers Nivans', 'starting_weapons': ['samurai_edge'], 'costume_index': 16},  # Barry's since 2026-12-02
    {'id': 'sherry', 'name': 'Sherry Birkin', 'starting_weapons': ['px4'], 'costume_index': 6},
    {'id': 'ladyhunk', 'name': 'Lady HUNK', 'starting_weapons': ['m92f'], 'costume_index': 11},
]
for rc in ROUND1_CHARACTERS:
    if not any(x['id'] == rc['id'] for x in c['characters']):
        c['characters'].append({'id': rc['id'], 'name': rc['name'], 'enabled': True, 'starting_weapons': rc['starting_weapons'],
                                'exclusive_mechanic': '', 'unlock_cost_credits': 0, 'costume_index': rc['costume_index'],
                                'skins': []})
    else:
        next(x for x in c['characters'] if x['id'] == rc['id'])['costume_index'] = rc['costume_index']
SHERRY_MOD = {'name': 'Sherry RE6', 'author': '-IronSoul-',
              'url': 'https://residentevilmodding.boards.net/thread/11134/completed-sherry-asia-edonia-monitor'}
# Pictures for the downloads that bring none (the user, 2026-11-30: "portraits for krauser claire sherry are not in"; their
# go to download the mod pages' previews and to ship them, as Ada's): square busts cut from each mod's Nexus preview, in
# configs/portraits (shown once the mod is found). Claire Ultimate's preview shows three of its four looks: uPl02JillCos1's
# textures are the red vest and jeans (the left one), uPl02JillCos2's the black top and straps (the middle one).
CLAIRE_ULTIMATE = {'name': 'Claire Redfield Ultimate', 'author': 'Youmekko, IronSoul, JMM', 'url': NX + '131',
                   'folders': ['sound\\dlc_characters\\clredfield']}
MOD_SKINS += [
    # HUNK: RE2 Remake over S.T.A.R.S. Chris (slot 2), Mr. Death over Warrior Chris (slot 14; its Mr. Death or its retexture,
    # each with 149 voice lines of new names in the game's own voice folder, which the mod's folder reads first).
    {'character': 'hunk', 'base': 'chris_stars', 'id': 'hunk_re2r', 'name': 'RE2 Remake',
     'mod': {'name': 'HUNK RE2 Remake', 'author': 'Ricardo Somoza', 'url': NX + '24',
             'files': [{'name': 'uPl00ChrisCos2.arc', 'size': 12244277}],
             # Its screenshot (1280 x 720): HUNK in front, Sheva behind.
             'portrait': {'file': 'Screenshot.png', 'crop': [260, 210, 330, 330]}}},
    {'character': 'hunk', 'base': 'chris_warrior', 'id': 'hunk_death', 'name': 'Mr. Death',
     'mod': {'name': 'Mr. Death and Lady Hunk', 'author': 'Ironsoul, Cond3mned, Deere, Yumiko, Izacky, Freyr95', 'url': NX + '616',
             'files': [{'name': 'uPl00ChrisCos3.arc', 'sizes': [10141543, 10269463, 19558000]}],
             'folders': ['sound\\bgm\\oto\\emo_voice'],
             # Its second screenshot (1100 x 793): the reaper facing us on his plinth.
             'portrait': {'file': 'screenshot2.png', 'crop': [290, 140, 360, 360]}}},
    # Claire: Degeneration over BSAA Sheva (slot 3); Ultimate's two looks that a Mercenaries costume loads, over BSAA Jill
    # (slot 6) and Battle Suit Jill (slot 7), with her voice (its other two sit over Jill's story outfits).
    {'character': 'claire', 'base': 'sheva_bsaa', 'id': 'claire_degeneration', 'name': 'Degeneration',
     'mod': {'name': 'Claire Redfield Degeneration', 'author': 'Stevebg23, Drawnyel', 'url': NX + '73',
             'files': [{'name': 'uPl01ShebaNormal.arc', 'size': 30732563}],
             'portrait': {'file': 'claire_degeneration.png'}}},
    {'character': 'claire', 'base': 'jill_bsaa', 'id': 'claire_ultimate', 'name': 'Ultimate',
     'mod': dict(CLAIRE_ULTIMATE, files=[{'name': 'uPl02JillCos1.arc', 'size': 30230715}], portrait={'file': 'claire_ultimate.png'})},
    {'character': 'claire', 'base': 'jill_battle_suit', 'id': 'claire_ultimate_two', 'name': 'Ultimate II',
     # Its archive also holds a leftover model, pl2100x, whose textures are Sheva Business's (pawn\pl\pl21): loaded without
     # them, the game stopped on "Failed open file ... pl0f00_33uphair_BM.tex" (2026-12-01). The game reads a copy without it.
     'mod': dict(CLAIRE_ULTIMATE, files=[{'name': 'uPl02JillCos2.arc', 'size': 28805647,
                                          'drop': ['pawn\\pl\\pl14\\model\\pl2100x', 'pawn\\pl\\pl14\\model\\pl2100x.mod']}],
                 portrait={'file': 'claire_ultimate_two.png'})},
    # Krauser: the face paint and beret version over Tribal Sheva (slot 5; its 1.05 file and the one before), his knife
    # (Sheva's, uWp0e) and his bow over the longbow (uWp0f), and his sounds from that version's own folder.
    {'character': 'krauser', 'base': 'sheva_tribal', 'id': 'krauser_face_paint', 'name': 'Face Paint',
     'mod': {'name': 'Jack Krauser Reimagined', 'author': 'Knabsi, izacky, Alister', 'url': NX + '112',
             'files': [{'name': 'uPl01ShebaCos1.arc', 'sizes': [52204007, 52203751]}, {'name': 'uWp0e.arc', 'size': 6095220},
                       {'name': 'uWp0f.arc', 'size': 2787799}],
             'folders': ['sound\\dlc_characters\\krauser'],
             # The user's picture of this version (the beret and face paint), from the mod's page.
             'portrait': {'file': 'krauser_face_paint.png'}}},
    # Piers: the Piers Nivans Pack over Barry (slot 16; the user, 2026-12-02: "change piers nivans model with" the forum's
    # pack, in place of Super Piers over S.T.A.R.S. Wesker). Six looks, each its Custom Melee file or its Default one; his
    # voice lines over Barry's (the pack's Piers Voice folder) with the voices' list it says must replace the game's
    # (sound\bgm_dc\emo_vo_1c_b.stq): both read from the download while he is worn, nothing of the game's changed.
    *[{'character': 'piers', 'base': 'barry_stars', 'id': sid, 'name': name,
       'mod': {'name': 'Piers Nivans Pack', 'author': 'Yumiko, Wolfyyy, Kernelzilla, xZombieAlix',
               'url': 'https://residentevilmodding.boards.net/thread/15434/piers-nivans-pack',
               'files': [{'name': 'uPl06BarryNormal.arc', 'sizes': sizes}],
               'folders': ['sound\\bgm_dc\\oto\\emo_voice=Piers Voice', 'sound\\bgm_dc=STQ MUST REPLACE'],
               # The look's own figure viewer shot (1280 x 720): his bust.
               'portrait': {'file': folder + '\\' + shot, 'crop': [440, 60, 400, 400]}}}
      for sid, name, folder, shot, sizes in PIERS_LOOKS],
    # Ada's fourth: Damnation over Fairy Tale Sheva (slot 11), with her own 210 voice lines. Its download has no picture:
    # a bust cut from the mod's Nexus preview (2026-11-30, the user: "Ada Damnation doesn't have portrait"; their go to
    # download it, with Chris RE6's and Sheva Defence Force's).
    {'character': 'ada', 'base': 'sheva_fairy_tale', 'id': 'ada_damnation', 'name': 'Damnation',
     'mod': {'name': 'Ada Wong Damnation Inspired Outfit', 'author': 'IronSoul', 'url': NX + '245',
             'files': [{'name': 'uPl01ShebaCos4.arc', 'size': 78571440}],
             'folders': ['sound\\dlc_characters\\adawong'],
             'portrait': {'file': 'ada_damnation.png'}}},
    # Chris: Western Gunslinger over Safari Chris (slot 1; version 1.1.2 or 1.0), RE6 over S.T.A.R.S. Chris (slot 2).
    {'character': 'chris', 'base': 'chris_safari', 'id': 'chris_gunslinger', 'name': 'Western Gunslinger',
     'mod': {'name': 'Chris Western Gunslinger', 'author': 'A Knight', 'url': NX + '148',
             'files': [{'name': 'uPl00ChrisCos1.arc', 'sizes': [10267411, 10267413]}],
             # Its screenshot (1280 x 720, letterboxed): Chris tipping his hat.
             'portrait': {'file': 'screenshot.jpg', 'crop': [650, 88, 400, 400]}}},
    {'character': 'chris', 'base': 'chris_stars', 'id': 'chris_re6', 'name': 'RE6',
     'mod': {'name': 'Chris RE6 with other colors', 'author': 'Kalvin', 'url': NX + '90',
             'files': [{'name': 'uPl00ChrisCos2.arc', 'size': 31573734}],
             # A bust from its Nexus preview's front view (its download has none; 2026-11-30).
             'portrait': {'file': 'chris_re6.png'}}},
    # Sherry: the forum's four looks (Asia, Edonia, Monitor, SchoolGirl Blue; each download covers all four of Jill's
    # outfits): Asia over BSAA Jill (slot 6), Edonia over Battle Suit Jill (slot 7), Monitor over BSAA Jill, SchoolGirl over
    # Battle Suit Jill. No voice lines. Their pictures are the user's (figure viewer shots they saved, 2026-11-30), told
    # apart by each archive's textures: Asia the white shirt with straps (and her blue scarf), Edonia the fur-collared coat,
    # Monitor the gown.
    {'character': 'sherry', 'base': 'jill_bsaa', 'id': 'sherry_asia', 'name': 'Asia',
     'mod': dict(SHERRY_MOD, files=[{'name': 'uPl02JillCos1.arc', 'size': 15533987}], portrait={'file': 'sherry_asia.png'})},
    {'character': 'sherry', 'base': 'jill_battle_suit', 'id': 'sherry_edonia', 'name': 'Edonia',
     'mod': dict(SHERRY_MOD, files=[{'name': 'uPl02JillCos2.arc', 'size': 17840725}], portrait={'file': 'sherry_edonia.png'})},
    {'character': 'sherry', 'base': 'jill_bsaa', 'id': 'sherry_monitor', 'name': 'Monitor',
     'mod': dict(SHERRY_MOD, files=[{'name': 'uPl02JillCos1.arc', 'size': 20139390}], portrait={'file': 'sherry_monitor.png'})},
    {'character': 'sherry', 'base': 'jill_battle_suit', 'id': 'sherry_schoolgirl', 'name': 'Schoolgirl',
     'mod': dict(SHERRY_MOD, files=[{'name': 'uPl02JillCos2.arc', 'size': 13569666}], portrait={'file': 'sherry_schoolgirl.png'})},
    # Sheva: National Defence Force over BSAA Sheva (slot 3), its file without camouflage (the user: "Use plain").
    {'character': 'sheva', 'base': 'sheva_bsaa', 'id': 'sheva_andf', 'name': 'Defence Force',
     'mod': {'name': 'Sheva African National Defence Force', 'author': 'KalvinCK', 'url': NX + '49',
             'files': [{'name': 'uPl01ShebaNormal.arc', 'size': 9321471}],
             # A bust from its Nexus preview's plain one (the left: no camouflage; its download has none; 2026-11-30).
             'portrait': {'file': 'sheva_andf.png'}}},
]
# V3 has separate costume and voice folders for the two characters. Never mount GameResource_e.arc.
MOD_SKINS += [
    {'character': 'ladyhunk', 'base': 'sheva_fairy_tale', 'id': 'lady_hunk_v3', 'name': 'Lady HUNK',
     'mod': {'name': 'Mr. Death and Lady Hunk Reimagined', 'author': 'Freyr95 and team', 'url': NX + '1094',
             'files': [{'name': 'uPl01ShebaCos4.arc', 'size': 29062279}],
             'folders': [r'sound\dlc_characters\bertha'], 'portrait': {'file': 'lady_hunk_v3.png'}}},
    {'character': 'jill', 'base': 'jill_battle_suit', 'id': 'jill_fairytale', 'name': 'Fairytale',
     'mod': {'name': 'Red Riding Hood Jill', 'author': 'pipp', 'url': NX + '519',
             'files': [{'name': 'uPl02JillCos2.arc', 'size': 18032713}], 'portrait': {'file': 'jill_fairytale.png'}}},
]
# The tester: listed only on an install whose adapter.json says "test_character": true (never shipped
# on); Heavy Metal Chris's slot, whose back carries the Gatling. Last in the list.
TESTER = {'id': 'tester', 'name': 'Tester', 'enabled': True, 'tester_only': True, 'starting_weapons': ['m92f'],
          'exclusive_mechanic': '', 'unlock_cost_credits': 0, 'costume_index': 10,
          'skins': [{'id': 'tester_kit', 'name': 'Test Kit', 'costume_index': 10}]}
c['characters'] = [x for x in c['characters'] if x['id'] != 'tester'] + [TESTER]
# The file to get from each mod's page, with its version (the user, 2026-12-01: "people download the incorrect version of
# mods sometimes, can we specify?"): the Nexus download names in the PC's mods folder ("<title>-<mod id>-<version>-<time>",
# scratchpad modversions/find_downloads.py). The mods whose download was renamed are left with their main file.
SKIN_DOWNLOADS = {
    'lady_hunk_v3': 'Mr Death And Lady Hunk Reimagined Chris Sheva V3',
    'jill_fairytale': 'red riding hood jill mercs',
    'chris_gunslinger': 'Chris Western Gunslinger, version 1.1.2 (1.0 works too)',
    'chris_re6': 'Chris RE6, version 1.0.0',
    'sheva_andf': 'NAtional Defence No camufle, version 2.0',
    'excella_experimenter': 'Excella the Experimenter, version 1.1',
    'leon_dsc': 'Leon Definitive Edition by kreed, version 1.2',
    'leon_jacket': 'Leon Definitive Edition by kreed, version 1.2',
    'ada_damnation': 'Ada Wong Damnation - 0.5 over Sheva FairyTale, version 0.5',
    'hunk_re2r': 'HUNK RE2 Remake - Compatible With Fluffy Manager 5000',
    'hunk_death': 'Mr. Death, version 1 or Nexus 1094 Chris Sheva V3',
    'claire_degeneration': 'Claire Redfield Degeneration Costume, version 1.5',
    'claire_ultimate': 'Claire Over Jill, version 1',
    'claire_ultimate_two': 'Claire Over Jill, version 1',
    'krauser_face_paint': 'Jack Krauser Reimagined, version 1.05',
    **{sid: 'Piers Nivans Pack' for sid, *_ in PIERS_LOOKS},
    'sherry_asia': 'Sherry over Jill [Asia + Multi Replacement]',
    'sherry_edonia': 'Sherry over Jill [Edonia + Multi Replacement]',
    'sherry_monitor': 'Sherry over Jill [Monitor + Multi Replacement]',
    'sherry_schoolgirl': 'Sherry over Jill [SchoolGirl Blue + Multi Replacement]',
}
# The folder the package makes for each download, under RogueMercenaries\mods\Skins (the user, 2026-12-01: "a clear way for
# people to add the mods, the weapon ones too, maybe with already created directories where they only have to drop the zips?
# and some info"; scripts/mod_folders.py writes the note in each). Skins that share a download share its folder.
SKIN_DROP_FOLDERS = {
    'lady_hunk_v3': 'Lady HUNK',
    'jill_fairytale': 'Jill - Fairytale',
    'chris_gunslinger': 'Chris - Western Gunslinger',
    'chris_re6': 'Chris - RE6',
    'sheva_hound_wolf': 'Sheva - Hound Wolf Squad',
    'sheva_andf': 'Sheva - Defence Force',
    'jill_classic': 'Jill - Classic',
    'rebecca_winter': 'Rebecca - Winter',
    'excella_experimenter': 'Excella - Experimenter',
    'wesker_re4': 'Wesker - RE4',
    'leon_dsc': 'Leon - Darkside Chronicles and Jacket',
    'leon_jacket': 'Leon - Darkside Chronicles and Jacket',
    'ada_agent': 'Ada - Agent, Assignment and Red Dress',
    'ada_assignment': 'Ada - Agent, Assignment and Red Dress',
    'ada_red_dress': 'Ada - Agent, Assignment and Red Dress',
    'ada_damnation': 'Ada - Damnation',
    'hunk_re2r': 'HUNK - RE2 Remake',
    'hunk_death': 'HUNK - Mr. Death',
    'claire_degeneration': 'Claire - Degeneration',
    'claire_ultimate': 'Claire - Ultimate and Ultimate II',
    'claire_ultimate_two': 'Claire - Ultimate and Ultimate II',
    'krauser_face_paint': 'Krauser - Face Paint',
    **{sid: 'Piers - Nivans Pack' for sid, *_ in PIERS_LOOKS},
    'sherry_asia': 'Sherry - Asia',
    'sherry_edonia': 'Sherry - Edonia',
    'sherry_monitor': 'Sherry - Monitor',
    'sherry_schoolgirl': 'Sherry - Schoolgirl',
}
# MrPatriot's portraits (2026-12-07, the user: "you have portraits made by MrPatriot (credit him for the portraits from now
# on)"): a square bust on transparency for every mod skin but Ada's Agent and Claire's Degeneration, shipped in
# configs/portraits as <skin id>.png (scripts/mrpatriot_portraits.py) in place of the crops of each download's preview.
# A picture of that name in the mod's own folder is still shown first. Credited in configs/credits.json.
MRPATRIOT_PORTRAITS = [
    'ada_assignment', 'ada_damnation', 'ada_red_dress', 'wesker_re4', 'chris_re6', 'chris_gunslinger', 'claire_ultimate',
    'claire_ultimate_two', 'excella_experimenter', 'hunk_death', 'hunk_re2r', 'krauser_face_paint', 'jill_classic',
    'leon_dsc', 'leon_jacket', *[sid for sid, *_ in PIERS_LOOKS], 'rebecca_winter', 'sherry_asia', 'sherry_edonia',
    'sherry_monitor', 'sherry_schoolgirl', 'sheva_andf', 'sheva_hound_wolf',
]
assert len(MRPATRIOT_PORTRAITS) == 28 and {m['id'] for m in MOD_SKINS} >= set(MRPATRIOT_PORTRAITS)
for m in MOD_SKINS:
    if m['id'] in MRPATRIOT_PORTRAITS:
        m['mod'] = dict(m['mod'], portrait={'file': m['id'] + '.png'})
MOD_BASE = {m['id']: m['base'] for m in MOD_SKINS}
for m in MOD_SKINS:
    if m['id'] in SKIN_DOWNLOADS:
        m['mod'] = dict(m['mod'], download=SKIN_DOWNLOADS[m['id']])
    m['mod'] = dict(m['mod'], drop_folder=SKIN_DROP_FOLDERS[m['id']])
    ch = next(x for x in c['characters'] if x['id'] == m['character'])
    base = next(s for x in c['characters'] for s in x['skins'] if s['id'] == m['base'])  # Leon's are Chris's
    entry = next((x for x in ch['skins'] if x['id'] == m['id']), None)
    if entry is None:
        entry = {'id': m['id']}
        ch['skins'].append(entry)
    entry['name'] = m['name']
    entry['costume_index'] = base['costume_index']
    entry['mod'] = m['mod']
# A mod skin no longer listed goes (Super Piers, 2026-12-02: the Piers Nivans Pack took his place).
_listed = {m['id'] for m in MOD_SKINS}
for ch in c['characters']:
    ch['skins'] = [x for x in ch['skins'] if 'mod' not in x or x['id'] in _listed]
# The rows' short names and pronouns (core/perks/supply_gifts.cpp: "STARS Wesker starts with a Lightning Hawk ...", "RE4
# Wesker starts with his Lightning Hawk made Epic ..."; the Wesker Supply Perk workshop, 2026-12-09).
SHORT_NAMES = {'chris': 'Chris', 'sheva': 'Sheva', 'jill': 'Jill', 'josh': 'Josh', 'barry': 'Barry', 'rebecca': 'Rebecca',
               'excella': 'Excella', 'wesker': 'Wesker', 'leon': 'Leon', 'ada': 'Ada', 'hunk': 'HUNK', 'claire': 'Claire',
               'krauser': 'Krauser', 'piers': 'Piers', 'sherry': 'Sherry', 'ladyhunk': 'Lady HUNK', 'tester': 'Tester'}
POSSESSIVES = {'chris': 'his', 'sheva': 'her', 'jill': 'her', 'josh': 'his', 'barry': 'his', 'rebecca': 'her', 'excella': 'her',
               'wesker': 'his', 'leon': 'his', 'ada': 'her', 'hunk': 'his', 'claire': 'her', 'krauser': 'his', 'piers': 'his',
               'sherry': 'her', 'ladyhunk': 'her', 'tester': 'their'}
for ch in c['characters']:
    ch['short_name'] = SHORT_NAMES[ch['id']]
    ch['possessive'] = POSSESSIVES[ch['id']]
    if ch['id'] in passives:
        ch['starting_passive'] = passives[ch['id']]
    else:
        ch.pop('starting_passive', None)  # the tester: no trait, no perks of its own
    ch['skill_pool'] = pools.get(ch['id'], [])
    for field in UNLOCK_FIELDS:
        ch.pop(field, None)
    ch.update(CHARACTER_UNLOCKS.get(ch['id'], {}))
    for s in ch.get('skins', []):
        own = s['id'] if s['id'] in BUILDS else MOD_BASE.get(s['id'], s['id'])  # a mod skin without its own build wears its base's
        trait = own + '_trait'
        if trait in skin_traits:
            s['starting_passive'] = trait
        else:
            s.pop('starting_passive', None)
        if own in BUILDS:
            s['build'] = BUILDS[own]
        else:
            s.pop('build', None)
        # Skins a boss unlocks (the user's ladder, 2026-11-07: "once you get midnight wesker you unlock
        # him", the description not saying how). The menus add the full stop.
        for field in UNLOCK_FIELDS:
            s.pop(field, None)
        s.update(SKIN_UNLOCKS.get(s['id'], {}))
        if s['id'] in SKIN_BOSS_UNLOCKS:
            s['unlock_kind'] = 'boss_beaten'
            s['unlock_boss'] = SKIN_BOSS_UNLOCKS[s['id']]
            s['unlock_count'] = 1
            s['unlock_text'] = 'Locked'
c['_comment'] = ("Playable characters. Chris and Sheva and their first skins are open from the start; every other character and skin "
                 "is earned (unlock_kind/unlock_count/unlock_text/unlock_character/unlock_boss, see core/include/rm/characters.h; a "
                 "character's first skin comes with it). starting_weapons: the first entry is "
                 "the pistol every run starts with (the adapter strips the game's own Mercenaries loadout down to it); other weapons come "
                 "from supply perks, rewards and the shop. starting_passive is the character's free style trait; skill_pool lists the perks "
                 "the character can unlock. A skin is a build (ROADMAP M8, written by scripts/write_perks.py): 'build' holds its rules "
                 "(weapon filters, damage by weapon category, supplies, free shop rerolls, rarity, uncapped upgrades, a starting weapon, "
                 "max health), and a skin without one yet keeps a small trait (a 'skin' perk). costume_index is the class and the model each "
                 "slot loads, checked in game: 0..2 and 10 Heavy Metal, 14 Warrior Chris; 3 and 11 Fairy Tale, 15 Business Sheva; 9 Wesker "
                 "S.T.A.R.S.; 12 Josh, 13 Excella, 16 Barry, 17 Rebecca. Text shown by the game font: letters, digits, space, comma and "
                 "period only. A skin with 'mod' wears a third-party mod's look (name, author, url: its page; files: the archives "
                 "read from RogueMercenaries\\mods instead of the game's, with the size checked); without the mod it is listed but "
                 "not selectable. A character with tester_only is listed only on an install whose adapter.json says "
                 "\"test_character\": true (the tester).")
naira(c)
json.dump(c, open('configs/characters.json', 'w'), indent=2)
open('configs/characters.json', 'a').write('\n')

# loadouts.json: no roll (pistol only); the equipment list stays the shop/reward catalog.
l = json.load(open('configs/loadouts.json'))
l['budget'] = 0
CATALOG_EXTRA = [
    {'id': 'proximity_bomb', 'name': 'Proximity Bomb', 'cost': 15, 'max': 2, 'game_item': 0x010A, 'price': 20, 'bundle': 2},
    # The grenade launcher's explosive rounds, offered while the run holds it (the launcher is one
    # game item per round type loaded; acid and nitrogen rounds would change it).
    {'id': 'explosive_rounds', 'name': 'Explosive Rounds', 'cost': 10, 'max': 2, 'game_item': 0x0206, 'price': 1200, 'bundle': 3,
     'for_weapons': ['grenade_launcher']},
]
for extra in CATALOG_EXTRA:
    if not any(e['id'] == extra['id'] for e in l['equipment']):
        l['equipment'].append(extra)
# What one unit is worth in Naira (the user, 2026-12-07: "they are weird, like the rotten egg is 0, the heal spray is cheaper
# then a mixed herb... do the same with all the other items"). The game's shop table (0x0112C4E8: item, gold, chapter) where
# it makes sense: ammo by the round, the grenades. Heals by what they heal (the game's item records, float +0x18: green herb
# 250 of 1000, G+G 600, G+R 1000, spray 1000; eggs 200, 500, 1000; the rotten egg -500, it is thrown), 4 Naira a point from
# the game's own green herb (1000 for 250): a red herb is what it adds to a green one (750), a mix costs what its two herbs
# do, the spray (the full heal in one press, the shop's own) 1000 over the G+R mix. The game's table priced the spray at
# 1000, its herbs at 1000/2000/4000/5000 and the rotten egg at 20000; the proximity bomb at 300 (a hand grenade's blast you
# set: 1500 here). Catalog price = unit x bundle.
UNIT_PRICE = {
    'hand_grenade': 2500, 'flash_grenade': 1000, 'incendiary_grenade': 2000, 'proximity_bomb': 1500,
    'first_aid_spray': 5000, 'green_herb': 1000, 'red_herb': 3000, 'mixed_herb': 4000,
    'handgun_ammo': 20, 'shotgun_shells': 50, 'machine_gun_ammo': 10, 'rifle_ammo': 60, 'magnum_ammo': 200,
    'explosive_rounds': 400,
}
for e in l['equipment']:
    if e['id'] in UNIT_PRICE:
        e['price'] = UNIT_PRICE[e['id']] * e.get('bundle', 1)
# Items a run can hold that the shop never sells: what a unit is worth (a sale pays half, as for the catalog's).
l['values'] = [
    {'game_item': 0x0136, 'name': 'Rotten Egg', 'price': 2500},       # thrown like a grenade (eaten: -500)
    {'game_item': 0x013C, 'name': 'White Egg', 'price': 800},         # 200 health
    {'game_item': 0x013D, 'name': 'Brown Egg', 'price': 2000},        # 500
    {'game_item': 0x013E, 'name': 'Gold Egg', 'price': 4000},         # 1000, as the G+R mix
    {'game_item': 0x0307, 'name': 'Herb (G and G)', 'price': 2000},   # two green herbs (600 health); the font has no +
    {'game_item': 0x0301, 'name': 'Green Herb', 'price': 1000},       # the herbs as the world holds them
    {'game_item': 0x0302, 'name': 'Red Herb', 'price': 3000},
    {'game_item': 0x0207, 'name': 'Acid Rounds', 'price': 200},       # the launcher's other rounds: the game's
    {'game_item': 0x0208, 'name': 'Nitrogen Rounds', 'price': 400},
    {'game_item': 0x020E, 'name': 'Flame Rounds', 'price': 200},
    {'game_item': 0x020F, 'name': 'Flash Rounds', 'price': 50},
    {'game_item': 0x0210, 'name': 'Electric Rounds', 'price': 100},
]
l['_comment'] = ("Item catalog for the shop and the rewards (price in Naira for the bundle: a unit's worth times the bundle; "
                 "bundle = units per reward) and the starting loadout roll. A unit's worth (scripts/write_perks.py UNIT_PRICE): "
                 "ammo and grenades at the game's own gold price (its shop table at 0x0112C4E8), heals by the health they give "
                 "back (4 Naira a point, the game's green herb: 1000 for 250; a mix costs what its herbs do; the spray 1000 over "
                 "the G+R mix). values: what a unit of an item the shop never sells is worth (eggs, the G+G mix, the launcher's "
                 "other rounds); selling pays half, as for the catalog's. "
                 "budget is 0: every run starts with the character's pistol only (supply perks add items and weapons through "
                 "item_on_start); set a budget to roll equipment from this list again (max_items caps distinct entries, the RE5 "
                 "inventory has nine slots). game_item is the RE5 inventory id ((category << 8) | index).")
json.dump(l, open('configs/loadouts.json', 'w'), indent=2)
open('configs/loadouts.json', 'a').write('\n')

# weapons.json: the game item id where known (the adapter creates/keeps the weapon in the inventory).
w = json.load(open('configs/weapons.json'))
ids = {'m92f': 0x0102, 'vz61': 0x0103, 'ithaca_m37': 0x0104, 's75': 0x0105, 'sig556': 0x0109, 'm29': 0x010B,
       'h_and_k_p8': 0x0110, 'sig_p226': 0x0111, 'h_and_k_mp5': 0x0113, 'm3': 0x0116, 'jail_breaker': 0x0117,
       'hydra': 0x0119, 'l_hawk': 0x011A, 'm500': 0x011B, 'psg1': 0x011C, 'ak74': 0x011D, 'px4': 0x011F,
       'dragunov': 0x0120, 'samurai_edge': 0x0129, 'gatling': 0x0115, 'longbow': 0x010F,
       'm93r': 0x011E, 'stun_rod': 0x0122, 'grenade_launcher': 0x0125, 'rocket_launcher': 0x010D, 'flamethrower': 0x0121}
WEAPON_EXTRA = [
    # Heavy Metal's own gun: every shop of his sells it with no unlock (the build's shop_weapon; user playtest
    # 2026-11-04). Elsewhere (his rewards and boxes) it waits for its Credits like the rest (the user's pick on the
    # Loot Box Workshop, 2026-12-01).
    {'id': 'gatling', 'name': 'Gatling Gun', 'category': 'machine_gun', 'base_damage_mult': 1.0, 'build_only': True,
     'unlock_cost_credits': 600},
    {'id': 'longbow', 'name': 'Longbow', 'category': 'bow', 'base_damage_mult': 1.0, 'build_only': True},
    # The rest of RE5's arsenal (2026-11-04, the user's go), unlocked in CREDITS. The grenade
    # launcher is its explosive-round item (0x0125); the rocket launcher holds one rocket and the
    # game has no rockets to sell; the flamethrower is a campaign area's item (no Organize record).
    {'id': 'm93r', 'name': 'M93R', 'category': 'handgun', 'base_damage_mult': 1.0, 'unlock_cost_credits': 150},
    {'id': 'stun_rod', 'name': 'Stun Rod', 'category': 'melee', 'base_damage_mult': 1.0, 'unlock_cost_credits': 100},
    {'id': 'grenade_launcher', 'name': 'Grenade Launcher', 'category': 'launcher', 'base_damage_mult': 1.0, 'unlock_cost_credits': 350},
    {'id': 'rocket_launcher', 'name': 'Rocket Launcher', 'category': 'launcher', 'base_damage_mult': 1.0, 'unlock_cost_credits': 400},
    {'id': 'flamethrower', 'name': 'Flamethrower', 'category': 'flamethrower', 'base_damage_mult': 1.0, 'unlock_cost_credits': 300},
]
for extra in WEAPON_EXTRA:
    known = [wd for wd in w['weapons'] if wd['id'] == extra['id']]
    if not known:
        w['weapons'].append(extra)
    elif 'unlock_cost_credits' not in extra:
        known[0].pop('unlock_cost_credits', None)
    else:
        known[0]['unlock_cost_credits'] = extra['unlock_cost_credits']
# Guns kept out of the arsenal. The flamethrower was (2026-11-07: only its pilot light showed) until
# 2026-11-08 showed the test only tapped the trigger ("lclick+ms" is a tap and a wait): held, it
# flames on a Mercenaries stage and sets Majini burning (scripts/test_flamethrower.sh).
WEAPON_OFF = set()
for wd in w['weapons']:
    if wd['id'] in WEAPON_OFF:
        wd['enabled'] = False
    else:
        wd.pop('enabled', None)
for wd in w['weapons']:
    if wd['id'] in ids:
        wd['game_item'] = ids[wd['id']]
# Each gun's own price in the game (its shop table, 0x0112C4E8; the user, 2026-11-28: "values based on the games values too, so it
# makes sense"): the shop's prices scale with it (rm::WeaponPrice). The Px4, the Samurai Edge and the flamethrower have none
# there: a handgun's and a launcher's.
GAME_PRICE = {'m92f': 2000, 'h_and_k_p8': 4000, 'sig_p226': 4000, 'm93r': 30000, 'ithaca_m37': 2000, 'm3': 4000,
              'jail_breaker': 4000, 'hydra': 30000, 'vz61': 2000, 'ak74': 4000, 'h_and_k_mp5': 2000, 'sig556': 4000, 's75': 2000,
              'dragunov': 4000, 'psg1': 4000, 'm29': 4000, 'l_hawk': 5000, 'm500': 30000, 'grenade_launcher': 10000,
              'rocket_launcher': 10000, 'stun_rod': 3000, 'gatling': 50000, 'longbow': 50000, 'px4': 4000, 'samurai_edge': 4000,
              'flamethrower': 10000}
for wd in w['weapons']:
    if wd['id'] in GAME_PRICE:
        wd['game_price'] = GAME_PRICE[wd['id']]
# The named guns (the user's round-1 pick on the Content Roadmap, 2026-11-30: "Named legendaries ... each with a trait"; my
# eight of the round-2 card): legendary rolls of their base with a name and a trait, rarely among the rewards, mostly after a
# boss or a champion (economy.json rewards.named); never sold in the shop, never online yet. The names of the first six are
# RE4's guns.
# Their looks and the pack (the user's picks on the Weapon Workshop, 2026-12-01: "I don't want to overwrite the weapons, it
# would be useless, make uniques with their stats, new weapon as a pack. if they don't have the mods, they can't have them, the
# mod shouldn't break without them either, just have less weapons and uniques without new models"): each a weapon mod's
# archive of its base gun, read from RogueMercenaries\mods while a run holds it (the game's own gun untouched). The eight
# keep coming without their mod (their base gun's look); the pack uniques (needs_mod) come only with theirs. Each its own
# stats (affixes: fixed regular affixes; the user: "more variety of guns with different stats so you can play around").
NEXUS_GE = 'https://www.nexusmods.com/residentevil5goldedition/mods/'
WEAPON_MODS = {
    # 'download': the file on its page's Files tab and its version, as the user's downloads name them (each look is found by
    # its exact size: another version of the file is not taken).
    # 'drop_folder': the folder the package makes for its download under RogueMercenaries\mods\Weapons (SKIN_DROP_FOLDERS).
    're4vr': {'name': 'RE4 VR Weapon Pack', 'author': 'kreed', 'url': NEXUS_GE + '196',
              'download': 'RE4 VR Weapons Project, version 1.0', 'drop_folder': 'RE4 VR Weapon Pack'},
    'super': {'name': 'Super Weapon Pack And Sounds', 'author': 'Angeltitilxyz', 'url': NEXUS_GE + '572',
              'download': 'Super Weapon Pack, version 1.0', 'drop_folder': 'Super Weapon Pack'},
    'nutelcio': {'name': 'CUSTOM WEAPONS PACK by Nutelcio', 'author': 'Nutelcio', 'url': NEXUS_GE + '770',
                 'download': 'separated weapons, version 1', 'drop_folder': 'Custom Weapons Pack by Nutelcio'},
    'rev': {'name': 'REVELATIONS LEGENDARY WEAPONS PACK', 'author': 'doguin23', 'url': NEXUS_GE + '1206',
            'download': 'REVlegendary, version 1', 'drop_folder': 'Revelations Legendary Weapons Pack'},
    'awp': {'name': 'MOD Weapon IMI desert Eagle and AWP Costume', 'author': 'Sumintomoto', 'url': NEXUS_GE + '320',
            'download': 'AWP Csotume, version 1', 'drop_folder': 'AWP Costume'},
    'm1911': {'name': 'M1911 Silenced', 'author': 'Knabsi', 'url': NEXUS_GE + '109', 'download': 'M1911-Silenced, version 1.0',
              'drop_folder': 'M1911 Silenced'},
    'cond3mned': {'name': 'Cond3mned and verdugo7 Gun Pack', 'author': 'Cond3mned, Izacky, verdugo7', 'url': NEXUS_GE + '772',
                  'download': 'Cond3mned and verdugo7 Gun Pack, version 1.0', 'drop_folder': 'Cond3mned and verdugo7 Gun Pack'},
}


# A gun's own picture (the user, 2026-12-01: "the mod guns need to have their own icons ... in the worst case scenario I need
# you to get the model on blender and make an icon out of it, in the same manner as the base game"). The packs that bring
# their own item picture sheet (cp05, in their ShopResource.arc: RE4 VR's and REVelations') give theirs: the base gun's cut of
# it, read from the player's copy (MOD_SHEET). The others' pictures are the mod's renders of their models (configs\guns, made
# by scripts/gun_pictures: Albam into Blender, in the pose and tone of the base gun's own picture).
MOD_SHEET = {'file': 'ShopResource.arc', 'entry': 'id\\jpn\\cockpit\\cp05_360_NOMIP_BM'}


def weapon_look(mod, archive, size, sheet=False):
    """A gun's look: one archive of the mod (its base gun's uWp unit) at its size (a list: the mod's variants of it); sheet:
    the mod's own item picture sheet sits beside it (MOD_SHEET)."""
    entry = {'name': archive}
    if isinstance(size, list):
        entry['sizes'] = size
    else:
        entry['size'] = size
    look = dict(WEAPON_MODS[mod], files=[entry])
    if sheet:
        look['portrait'] = dict(MOD_SHEET)
    return look


w['named'] = [
    # The RE4 VR pack's Red9 is its SIG P226 (uWp11.arc: textures wep0300_*, and the pack's own item picture of the P226 is the
    # broom-handle Mauser); its M92F (uWp02.arc, wep_002_handGun_*) is RE4's plain Handgun (the user, 2026-12-07: "are you sure the
    # red9 is the red9? It looks nothing like the red9 to me").
    {'id': 'red9', 'name': 'Red9', 'base': 'sig_p226', 'pierce_pct': 60, 'pierce_count': 1,
     'description': 'Its shots go through one enemy into the next, at 60 percent.',
     'mod': weapon_look('re4vr', 'uWp11.arc', 2484832, sheet=True)},
    {'id': 'broken_butterfly', 'name': 'Broken Butterfly', 'base': 'm29', 'knockdown': True,
     'description': 'Every hit knocks a regular enemy down.',
     'picture': 'broken_butterfly.png', 'mod': weapon_look('super', 'uWp0b.arc', 4060426)},
    {'id': 'striker', 'name': 'Striker', 'base': 'jail_breaker', 'magazine': 8, 'reload_on_kill': 1,
     'description': '8 more shells; a kill loads one back.',
     'mod': weapon_look('re4vr', 'uWp17.arc', 2639293, sheet=True)},
    {'id': 'killer7', 'name': 'Killer7', 'base': 'l_hawk', 'headshot_kill': True,
     'description': 'A headshot kills any regular enemy.',
     'mod': weapon_look('re4vr', 'uWp1a.arc', 7483806, sheet=True)},
    {'id': 'blacktail', 'name': 'Blacktail', 'base': 'h_and_k_p8', 'uniques': ['bloodthirst'],
     'description': 'Each kill heals 3 percent of your health.',
     'mod': weapon_look('re4vr', 'uWp10.arc', 1804712, sheet=True)},
    # The RE4 VR pack's Thompson over the AK-74 (the user, 2026-12-02: "the weapon model was the UMP45? not the thompson"):
    # 770's uWp13.arc, from its "H&K MP5A3" folder, is a UMP-45; the pack's own item picture of the AK-74 is the Thompson too.
    {'id': 'chicago_typewriter', 'name': 'Chicago Typewriter', 'base': 'ak74', 'infinite_ammo': True, 'damage_pct': -25,
     'description': 'It never runs out; 25 percent less damage.',
     'mod': weapon_look('re4vr', 'uWp1d.arc', 2065406, sheet=True)},
    {'id': 'longshot', 'name': 'Longshot', 'base': 'psg1', 'pierce_pct': 100, 'pierce_count': 6,
     'description': 'Its round goes through everyone in line.',
     'picture': 'longshot.png', 'mod': weapon_look('super', 'uWp1c.arc', 7266134)},
    {'id': 'thunderclap', 'name': 'Thunderclap', 'base': 'grenade_launcher', 'bomblets': 4, 'bomblet_fraction': 0.35,
     'bomblet_radius_m': 3,
     'description': 'Every blast lets out four bomblets.',
     'picture': 'thunderclap.png', 'mod': weapon_look('super', 'uWp25.arc', 1732867)},
    # The pack: only with their mod. The user's names where given (Matilda, High Roller, Drake, Pale Rider, Muramasa, AWP);
    # the others after their looks (the SG-09 R, RE4 Remake's handgun; the Shorty, The Last of Us's short shotgun).
    {'id': 'matilda', 'name': 'Matilda', 'base': 'm93r', 'magazine': 12, 'reload_on_kill': 2, 'needs_mod': True,
     'description': '12 more rounds; a kill loads two back.',
     'mod': weapon_look('re4vr', 'uWp1e.arc', 6876439, sheet=True)},
    {'id': 'high_roller', 'name': 'High Roller', 'base': 'ak74', 'damage_pct': 10, 'needs_mod': True,
     'affixes': [{'kind': 'supplies_on_kill', 'value': 150}],
     'description': 'Every kill pays 150 more Naira; 10 percent harder.',
     'mod': weapon_look('rev', 'uWp1d.arc', 1032809, sheet=True)},
    {'id': 'drake', 'name': 'Drake', 'base': 'hydra', 'knockdown': True, 'pierce_pct': 50, 'pierce_count': 2, 'needs_mod': True,
     'description': 'Every blast knocks down, and half of it carries into two more behind.',
     'mod': weapon_look('rev', 'uWp19.arc', 1123374, sheet=True)},
    {'id': 'pale_rider', 'name': 'Pale Rider', 'base': 'm500', 'uniques': ['executioner_rounds'], 'reload_on_kill': 1, 'needs_mod': True,
     'description': 'Finishes off any enemy below 20 percent health; a kill loads a round back.',
     'mod': weapon_look('rev', 'uWp1b.arc', 1270881, sheet=True)},
    {'id': 'muramasa', 'name': 'Muramasa', 'base': 's75', 'uniques': ['overkill'], 'needs_mod': True,
     'affixes': [{'kind': 'crit_chance', 'value': 0.15}],
     'description': 'Damage past a kill cuts into the nearest enemy; 15 percent more crits.',
     'mod': weapon_look('rev', 'uWp05.arc', 1250964, sheet=True)},
    {'id': 'awp', 'name': 'AWP', 'base': 'dragunov', 'headshot_kill': True, 'damage_pct': 25, 'needs_mod': True,
     'description': 'A headshot kills any regular enemy; 25 percent harder.',
     'picture': 'awp.png', 'mod': weapon_look('awp', 'uWp20.arc', 13134028)},
    {'id': 'sg09r', 'name': 'SG-09 R', 'base': 'm92f', 'magazine': 5, 'needs_mod': True,
     'affixes': [{'kind': 'crit_chance', 'value': 0.2}, {'kind': 'crit_mult_pct', 'value': 50}],
     'description': '20 percent more crits, each half again as hard; 5 more rounds.',
     'picture': 'sg09r.png', 'mod': weapon_look('super', 'uWp02.arc', 7003678)},
    {'id': 'rev_handgun', 'name': 'Revelations Handgun', 'base': 'h_and_k_p8', 'uniques': ['bottomless'], 'needs_mod': True,
     'description': 'A kill refills its magazine.',
     'picture': 'rev_handgun.png', 'mod': weapon_look('super', 'uWp10.arc', 2064728)},
    {'id': 'shorty', 'name': 'Shorty', 'base': 'ithaca_m37', 'knockdown': True, 'damage_pct': 40, 'needs_mod': True,
     'description': 'Every blast knocks down; 40 percent harder.',
     'picture': 'shorty.png', 'mod': weapon_look('super', 'uWp04.arc', 1387959)},  # the plain one (its 'Custom ANimations' variant left out)
    {'id': 'm1911_silenced', 'name': 'M1911 Silenced', 'base': 'sig_p226', 'uniques': ['last_word'], 'magazine': 4, 'needs_mod': True,
     'description': 'The last round of a magazine kills any enemy; 4 more rounds.',
     'picture': 'm1911_silenced.png', 'mod': weapon_look('m1911', 'uWp11.arc', 2209630)},
    # 772's SIG P226 look (the user's "this gun" pick, downloaded 2026-12-01): a Colt with a laser sight, its textures say
    # (Cond3mned_Colt, Cond3mned_Laser); named after them, and the user kept the name and stats (2026-12-01).
    {'id': 'laser_colt', 'name': 'Laser Colt', 'base': 'sig_p226', 'magazine': 3, 'needs_mod': True,
     'affixes': [{'kind': 'low_hp_target_damage_pct', 'value': 60, 'threshold': 0.5}, {'kind': 'crit_chance', 'value': 0.1}],
     'description': '60 percent more damage to enemies under half health; 10 percent more crits; 3 more rounds.',
     'picture': 'laser_colt.png', 'mod': weapon_look('cond3mned', 'uWp11.arc', 6575285)},
]
# The sheet guns' pictures shipped too (the user, 2026-12-27: "Chicago typewritter doesn't have the correct icon, I still see
# the AK-47 one"): Rogue Launcher hands out a pack's gun archives only, never its ShopResource.arc, so a pack from the launcher
# brought no sheet and its guns wore their base guns' pictures. Each one's cut of its pack's own sheet is in configs/guns
# (scripts/pack_sheet_pictures.py), taken when the player's copy of the sheet is not found.
for i, n in enumerate(w['named']):
    if n['mod'].get('portrait'):
        w['named'][i] = {k: v for k, v in n.items() if k != 'mod'} | {'picture': n['id'] + '.png', 'mod': n['mod']}
json.dump(w, open('configs/weapons.json', 'w'), indent=2)
open('configs/weapons.json', 'a').write('\n')
# economy.json: chest keys (M8; Jill BSAA's build opens chests without them). 8 percent of Majini
# kills: at 15 two sessions dropped 50 keys for 17 chests (the user, 2026-11-07: too many).
e = json.load(open('configs/economy.json'))
e_before = json.loads(json.dumps(e))
e['keys'] = {
    '_comment': 'A key opens one chest. Few, so a chest is a choice (the user, 2026-11-28: "make keys less easy to get, as you can see '
                'I end up with a bunch of them, it should be a choice to open chests"): a kill of a listed class drops one by '
                'drop_chance while fewer than max are carried.',
    'enabled': True, 'drop_chance': 0.025, 'classes': ['uEm1'], 'start': 0, 'max': 3}
# The ladder (the user, 2026-11-07): 4 arenas ending on Uroboros; beating him adds U-8 (s304) and
# Popokarimu (s108, the user 2026-11-19: "popokarimu as option for 4 stage boss") as a choice;
# beating one of them opens 8 arenas, then 12, then the 13th arena against Wesker; later arenas
# harder a step each from the fifth. The names are the game's (2026-11-19, its creature list
# mes_system 1478-1484 runs in class order uEm40..uEm46: Uroboros, Mkono, Aheri, U-8, Popokarimu,
# Ndesu, Irving); before that s308's boss was called Aheri, s511's Mkono and s304's a giant Uroboros.
e['ladder'] = {
    '_comment': 'Run lengths (EconomyConfig::Ladder, written by scripts/write_perks.py). A length ends on its easy boss until it is beaten, then on a choice of easy or hard; beating a hard one opens the length whose unlocked_by names it. Endless has no last arena: a boss every boss_every arenas, the bosses of the open lengths in turn, boss_hp_per_round stronger each time round; past scramble_after each boss arena draws its bosses at random from every open one, as many as scramble_choices says (then its last count on). A boss scaled past boss_hp_cap (health is 16-bit in the game) has the cap and takes the player\'s damage divided by how far past it was. A run also fights every shorter length\'s boss at that length\'s arena. The finale is one more arena after its after length\'s boss in a run that beat a hard boss of every length in needs_hard. From growth_from_arena on, each arena adds budget_per_arena enemies, incoming_per_arena damage taken and toughness_per_arena (the player\'s damage divided by 1 + it) per step.',
    'enabled': True,
    'lengths': [
        {'id': 'short', 'name': 'Short', 'arenas': 4, 'easy_boss': 103, 'hard_boss': [304, 108]},
        # The user's ladder (2026-11-08: "4 - uroboros, 4 alternate giant uroboros, 8 - Aheri, 8
        # alternate - Mkono, 12 - uroboros wesker, 13 midnight wesker"; then Jill as the 8's other
        # alternate: "8: Mkono or Jill"), said with the mod's names of then: the 8's easy boss is
        # s308's (the game's Uroboros Mkono), its alternates s511's (Uroboros Aheri) and Jill.
        {'id': 'long', 'name': 'Long', 'arenas': 8, 'easy_boss': 308, 'hard_boss': [511, 309],
         'unlocked_by': 'short:hard', 'boss_hp_mult': 1.3},
        {'id': 'marathon', 'name': 'Marathon', 'arenas': 12, 'easy_boss': 508,
         'unlocked_by': 'long:hard', 'boss_hp_mult': 1.5},
    ],
    # A longer run fights every shorter length's boss on its way (the user, 2026-11-08: "you get 1 on
    # 4 one on 8 and one on 12"). The 13th arena: Midnight Wesker, after the 12's boss in a run that
    # took the alternates on 4 and 8 ("except if you take both alternate routes, then you get 13th
    # stage").
    'finale': {'boss': 506, 'after': 'marathon', 'needs_hard': ['short', 'long'], 'boss_hp_mult': 1.0},
    # Endless (the user, 2026-11-19: "add endless mode"; a player's "arenas will go on until death"):
    # opened by an 8-arena run's boss; a boss every 4 arenas, the open lengths' in turn (then the
    # finale's once won), 25 percent stronger each time round; rewards and refines paced as the
    # 12-arena run's.
    # Past the 13th arena (the user, 2026-12-04: "after 13th stage we should just scramble them, and you get less and less
    # options and they are selected at random"): each boss arena draws from every open boss, 3 to choose from, then 2,
    # then 1 from then on, each with its own length's boss_hp_mult and 25 percent more each time round.
    'endless': {'id': 'endless', 'name': 'Endless', 'unlocked_by': 'long:easy', 'boss_every': 4,
                'boss_hp_per_round': 0.25, 'paced_as': 'marathon', 'scramble_after': 13, 'scramble_choices': [3, 2, 1]},
    'growth_from_arena': 5,
    'incoming_per_arena': 0.08,
    'toughness_per_arena': 0.05,
    'budget_per_arena': 2,
    # The game keeps health in 16 bits ("do they scale?", 2026-12-04): a boss scaled past 32767 has 32767 and takes the
    # player's damage divided by how far past it was.
    'boss_hp_cap': 32767,
}
if e != e_before:
    json.dump(e, open('configs/economy.json', 'w'), indent=2)
    open('configs/economy.json', 'a').write('\n')
print('perks', len(perks), 'written; characters, loadouts, weapons, economy aligned')
