// The rule files' fingerprints (the Cheaters workshop, 2026-12-17, "files": "Changed rule files: the run plays and pays Credits
// but doesn't rank or pay BOUNTY; the Play menu says so before you start"). The ten files the content is read from
// (ContentFiles: perks, weapons, characters, routes, economy, loadouts, maps, stops, missions, skills) are compared with the
// ones the build shipped; the menus' own files (hud.json, music.json, pictures) and the mods folder's additions (fan maps,
// custom guns, enemies) are not rules here.
#pragma once
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rm/content.h"

namespace rm {

/// A rule file's fingerprint: the first 16 hex digits of the SHA-256 of its text with every '\r' and a leading UTF-8 BOM
/// taken out, and economy.json's fan maps switch (its "fan_maps" block's first "enabled") read as on: the package turns it
/// off while fan maps are held back (scripts/package_release.ps1), and a player may switch them. The build's CMakeLists.txt
/// does the same to configs/ (rm_rule_hashes.inc).
std::string RuleFileHash(std::string_view name, std::string_view text);
/// The text as hashed (the CRs and BOM out, the fan maps switch on).
std::string CanonicalRuleText(std::string_view name, std::string_view text);
/// The shipped rule files' fingerprints, the build's, by file name.
const std::vector<std::pair<std::string_view, std::string_view>>& ShippedRuleHashes();
/// The rule files whose text is not the shipped one (one that is missing included), in ContentFiles' order.
std::vector<std::string> ChangedRuleFiles(const ContentSources& sources);

}  // namespace rm
