// The rule files' fingerprints (rm/rule_files.h).
#include "rm/rule_files.h"

#include "rm/motion_edits.h"

namespace rm {

std::string CanonicalRuleText(std::string_view name, std::string_view text) {
    std::string out;
    out.reserve(text.size());
    if (text.substr(0, 3) == "\xEF\xBB\xBF") text.remove_prefix(3);
    for (const char c : text) {
        if (c != '\r') out += c;
    }
    if (name == "economy.json") {
        // The fan maps switch read as on (CMakeLists.txt's rm_rule_hashes.inc does the same).
        const std::size_t block = out.find("\"fan_maps\": {");
        if (block != std::string::npos) {
            const std::string key = "\"enabled\": ";
            const std::size_t at = out.find(key, block);
            if (at != std::string::npos && out.compare(at + key.size(), 5, "false") == 0) out.replace(at + key.size(), 5, "true");
        }
    }
    return out;
}

std::string RuleFileHash(std::string_view name, std::string_view text) {
    const std::string canonical = CanonicalRuleText(name, text);
    return motionedit::Hex(motionedit::Sha256(reinterpret_cast<const std::uint8_t*>(canonical.data()), canonical.size()), 16);
}

const std::vector<std::pair<std::string_view, std::string_view>>& ShippedRuleHashes() {
    static const std::vector<std::pair<std::string_view, std::string_view>> hashes = {
#include "rm_rule_hashes.inc"
    };
    return hashes;
}

std::vector<std::string> ChangedRuleFiles(const ContentSources& sources) {
    std::vector<std::string> changed;
    for (const ContentFile& f : ContentFiles()) {
        std::string_view shipped;
        for (const auto& [name, hash] : ShippedRuleHashes()) {
            if (name == f.name) shipped = hash;
        }
        if (shipped.empty()) continue;  // a file the build did not know
        if (RuleFileHash(f.name, sources.*f.field) != shipped) changed.emplace_back(f.name);
    }
    return changed;
}

}  // namespace rm
