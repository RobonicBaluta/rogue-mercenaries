// How an enemy shows an element's status (the Discord report "Poison Element Bug", MrPatriot, 2026-12-04: "it always gets
// the majini to make the 'burning' animation, and half of the time they don't even get the green color").
//
// Tints (DriveEnemyTints): a unit's own materials (its list +0xAC8, count +0xACC) take its status's colour. The tint took a
// unit of at most 128 materials, and the plain Majini's models have more: pawn\em\em10\model\em1000 136, em1000_low 149,
// em1001 147 (each model's MOD header, the game's archives, 2026-12-06; every other enemy model has 76 or fewer). So the
// commonest enemy never took a tint, burning, frozen, poisoned or an elite's, and nothing said so in the log. The game's own
// loops over that list have no bound (its ice look 0x009DAE90); kMaxMaterials only keeps a misread count from walking far.
//
// Poison's reaction: the game's acid reaction (cEm10ActDmgSulfate, start 0x00C24610) plays motion 0x564, the burning one
// (cEm10ActDmgFire's start 0x00C24320 plays the same motion from a random frame): a poisoned Majini looked set on fire.
// Poison staggers it now (cEm10ActDmgYoroke, whose start reads no hit: research/re5-engine-map.md "Stuns the mod starts"),
// and a poison that kills it blows it away (cEm10ActDmgFlyoff), not the acid's burning death.
#pragma once

namespace rmre5::elementlook {

inline constexpr int kMaxMaterials = 512;

/// True when a unit's material count can take a tint (each material is checked on its own after).
inline bool Tintable(int materials) { return materials > 0 && materials <= kMaxMaterials; }

}  // namespace rmre5::elementlook
