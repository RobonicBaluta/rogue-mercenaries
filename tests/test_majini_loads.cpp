// What a Majini needs loaded besides its class and arm (majini_loads.h; the Deck's crashes of 2026-12-05).
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/majini_loads.h"

using namespace rmre5;

namespace {
bool Has(const std::vector<std::uint32_t>& forms, std::uint32_t id) { return std::find(forms.begin(), forms.end(), id) != forms.end(); }
}  // namespace

TEST_CASE("A Majini arm loads every form the game can turn it into, on any stage", "[resources]") {
    // The Deck's stage-202 arena: uEm12 armed with 0x7015F made a uWp6f (0x16F), never loaded there.
    const auto f15F = MajiniArmForms(0x7015F);
    CHECK(Has(f15F, 0x7015F));
    CHECK(Has(f15F, 0x7016F));
    CHECK(f15F.size() == 2);
    // 0x160: one-handed it is made a 0x15F; in chapter 3 a 0x163, whose own form is 0x16F.
    const auto f160 = MajiniArmForms(0x70160);
    for (const std::uint32_t id : {0x70160u, 0x7015Fu, 0x70163u, 0x7016Fu}) CHECK(Has(f160, id));
    CHECK(f160.size() == 4);
    CHECK(MajiniArmForms(0x70163) == std::vector<std::uint32_t>{0x70163, 0x7016F});
    CHECK(MajiniArmForms(0x70161) == std::vector<std::uint32_t>{0x70161, 0x70165});
    // Arms the game never changes stay alone; so do ids that are no arm.
    CHECK(MajiniArmForms(0x70151) == std::vector<std::uint32_t>{0x70151});
    CHECK(MajiniArmForms(0x70176) == std::vector<std::uint32_t>{0x70176});
    CHECK(MajiniArmForms(0x6015F) == std::vector<std::uint32_t>{0x6015F});
}

TEST_CASE("Every Majini class brings the objects its set records would", "[resources]") {
    // The Wesker arena's adds (uEm10, uEm11) died needing om1202.
    for (const char* name : {"uEm10", "uEm11", "uEm12", "uEm13", "uEm14", "uEm15", "uEm1d", "uEm1e", "uEm1f", "uEm21", "uEm92"}) {
        CHECK(IsMajiniClass(name));
    }
    for (const char* name : {"uEm16", "uEm20", "uEm22", "uEm30", "uEm81", "uOm1202", "", "uEm1"}) CHECK_FALSE(IsMajiniClass(name));
    CHECK(std::string_view(kMajiniArchives[0]) == "uOm1202");
    CHECK(std::string_view(kMajiniArchives[1]) == "uOm1203");
}
