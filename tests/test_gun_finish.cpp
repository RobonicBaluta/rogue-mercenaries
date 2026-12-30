// A season gun finish on the player's own gun (rm/gun_finish.h): the ramp, the patterns, a texture painted level by level
// (its blocks' kinds kept), the specular map's shine, and the finish's archive built from the gun's.
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/effects.h"
#include "rm/gun_finish.h"

using namespace rm;
using rm::dxt::Rgba;
using rm::gunfinish::Bytes;
using rm::gunfinish::Paint;
using rm::gunfinish::Pattern;

namespace {

void Put16(Bytes& b, std::size_t at, std::uint32_t v) {
    b[at] = static_cast<std::uint8_t>(v & 0xFF);
    b[at + 1] = static_cast<std::uint8_t>((v >> 8) & 0xFF);
}
void Put32(Bytes& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF);
}
std::uint16_t Get16(const Bytes& b, std::size_t at) { return static_cast<std::uint16_t>(b[at] | (b[at + 1] << 8)); }

std::uint16_t Rgb565(int r, int g, int b) { return static_cast<std::uint16_t>(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }

// A texture as the game's are laid out: "TEX\0", version 0x70, its level count at +8, one image, its size at +12, its fourcc
// at +20, the level table at +40, then each level's blocks. Every block of a level the same: `colour` (two 5:6:5 colours
// and the indices) after DXT5's alpha half.
Bytes Tex(bool dxt1, int width, int height, int levels, std::uint16_t c0, std::uint16_t c1, std::uint32_t indices) {
    const std::size_t blockBytes = dxt1 ? 8 : 16;
    std::vector<std::size_t> sizes;
    for (int m = 0; m < levels; ++m) {
        const std::size_t bw = std::max(1, ((width >> m) + 3) / 4), bh = std::max(1, ((height >> m) + 3) / 4);
        sizes.push_back(bw * bh * blockBytes);
    }
    std::size_t at = 40 + 4 * static_cast<std::size_t>(levels);
    Bytes t(at, 0);
    std::memcpy(t.data(), "TEX\0", 4);
    Put16(t, 4, 0x70);
    t[8] = static_cast<std::uint8_t>(levels);
    t[9] = 1;
    Put16(t, 12, static_cast<std::uint32_t>(width));
    Put16(t, 14, static_cast<std::uint32_t>(height));
    std::memcpy(t.data() + 20, dxt1 ? "DXT1" : "DXT5", 4);
    for (int m = 0; m < levels; ++m) {
        Put32(t, 40 + 4 * static_cast<std::size_t>(m), static_cast<std::uint32_t>(at));
        at += sizes[static_cast<std::size_t>(m)];
    }
    for (int m = 0; m < levels; ++m) {
        for (std::size_t b = 0; b < sizes[static_cast<std::size_t>(m)] / blockBytes; ++b) {
            Bytes block(blockBytes, 0);
            if (!dxt1) {
                block[0] = 200;  // alpha: its two ends and indices, left as they are
                block[1] = 40;
                for (int k = 2; k < 8; ++k) block[static_cast<std::size_t>(k)] = static_cast<std::uint8_t>(0x24 + k);
            }
            const std::size_t c = dxt1 ? 0 : 8;
            Put16(block, c, c0);
            Put16(block, c + 2, c1);
            Put32(block, c + 4, indices);
            t.insert(t.end(), block.begin(), block.end());
        }
    }
    return t;
}

Paint Gold() {
    Paint p;
    p.pattern = Pattern::Solid;
    p.ramp = {{0.0f, 0x6F5521}, {0.35f, 0xF3C865}, {0.7f, 0xFFEAA6}, {1.0f, 0xFFF9DD}};
    p.shine = 1.8f;
    p.seed = gunfinish::Seed("gold");
    return p;
}

Paint Arctic() {
    Paint p;
    p.pattern = Pattern::Camo;
    p.scale = 7.0f;
    p.ramp = {{0.0f, 0xE7ECF1}, {0.42f, 0xBFC8D1}, {0.58f, 0x8995A2}, {0.72f, 0xF3F6F9}};
    p.seed = gunfinish::Seed("arctic");
    return p;
}

Paint Veins() {
    Paint p;
    p.pattern = Pattern::Veins;
    p.scale = 5.0f;
    p.ramp = {{0.0f, 0x0D0A0A}, {0.47f, 0x19100D}, {0.5f, 0xD01810}, {0.53f, 0x19100D}};
    p.seed = gunfinish::Seed("uroboros");
    return p;
}

}  // namespace

TEST_CASE("a finish's ramp blends its stops in linear light; camo steps between them", "[gun-finish]") {
    const Paint gold = Gold();
    const Rgba at0 = gunfinish::RampAt(gold, 0.0f), at35 = gunfinish::RampAt(gold, 0.35f), at1 = gunfinish::RampAt(gold, 1.0f);
    CHECK((at0.r == 0x6F && at0.g == 0x55 && at0.b == 0x21));
    CHECK((at35.r == 0xF3 && at35.g == 0xC8 && at35.b == 0x65));
    CHECK((at1.r == 0xFF && at1.g == 0xF9 && at1.b == 0xDD));
    // Between two stops: between their colours, brighter than the plain sRGB average (linear light).
    const Rgba mid = gunfinish::RampAt(gold, 0.175f);
    CHECK(mid.r > 0x6F);
    CHECK(mid.r < 0xF3);
    CHECK(mid.g > (0x55 + 0xC8) / 2);
    // Past the ends: the ends.
    CHECK(gunfinish::RampAt(gold, -1.0f).r == at0.r);
    CHECK(gunfinish::RampAt(gold, 2.0f).b == at1.b);
    const Paint camo = Arctic();
    CHECK(gunfinish::RampAt(camo, 0.41f).r == 0xE7);
    CHECK(gunfinish::RampAt(camo, 0.43f).r == 0xBF);
    CHECK(gunfinish::RampAt(camo, 0.6f).r == 0x89);
    CHECK(gunfinish::RampAt(camo, 0.9f).r == 0xF3);
}

TEST_CASE("the patterns: the same on every PC, camo in all four colours, the veins a thin share", "[gun-finish]") {
    const Paint camo = Arctic();
    CHECK(gunfinish::PatternAt(camo, 0.3f, 0.7f) == gunfinish::PatternAt(camo, 0.3f, 0.7f));
    Paint other = camo;
    other.seed = gunfinish::Seed("desert");
    int differ = 0;
    int bands[4] = {0, 0, 0, 0};
    const int n = 200;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const float u = (x + 0.5f) / n, v = (y + 0.5f) / n;
            const float p = gunfinish::PatternAt(camo, u, v);
            REQUIRE(p >= 0.0f);
            REQUIRE(p <= 1.0f);
            if (std::abs(p - gunfinish::PatternAt(other, u, v)) > 0.05f) ++differ;
            ++bands[p < 0.42f ? 0 : p < 0.58f ? 1 : p < 0.72f ? 2 : 3];
        }
    }
    CHECK(differ > n * n / 4);  // another finish's seed draws another camo
    for (const int b : bands) CHECK(b > n * n / 50);  // every colour shows, each over 2 percent of the gun
    const Paint veins = Veins();
    int red = 0;
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x) {
            const float p = gunfinish::PatternAt(veins, (x + 0.5f) / n, (y + 0.5f) / n);
            if (p > 0.47f && p < 0.53f) ++red;
        }
    CHECK(red > n * n / 40);
    CHECK(red < n * n / 3);
    CHECK(gunfinish::PatternAt(Gold(), 0.1f, 0.9f) == 0.5f);
}

TEST_CASE("a texture's detail: its own brightness between its 5th and 95th percentiles", "[gun-finish]") {
    std::vector<Rgba> texels;
    for (int i = 0; i < 100; ++i) texels.push_back({static_cast<std::uint8_t>(i * 2), static_cast<std::uint8_t>(i * 2), static_cast<std::uint8_t>(i * 2), 255});
    for (int i = 0; i < 50; ++i) texels.push_back({255, 255, 255, 0});  // transparent: not counted
    const gunfinish::Levels l = gunfinish::LevelsOf(texels);
    CHECK(l.lo > 0.0f);
    CHECK(l.hi < 0.8f);
    CHECK(l.hi >= l.lo + 0.05f);
    CHECK(gunfinish::DetailOf({0, 0, 0, 255}, l) == 0.0f);
    CHECK(gunfinish::DetailOf({255, 255, 255, 255}, l) == 1.0f);
    // One flat colour: a range still (0.05 wide).
    const gunfinish::Levels flat = gunfinish::LevelsOf(std::vector<Rgba>(16, Rgba{90, 90, 90, 255}));
    CHECK(flat.hi == Catch::Approx(flat.lo + 0.05f));
}

TEST_CASE("a colour map painted gold, level by level; its blocks keep their kind; the alpha stays", "[gun-finish]") {
    // A grey gun: light and dark ends, four colours (the first greater), 16x8 with every level down to 1x1.
    Bytes tex = Tex(true, 16, 8, 5, Rgb565(200, 200, 200), Rgb565(40, 40, 40), 0xE4E4E4E4u);
    const Bytes before = tex;
    std::string why;
    REQUIRE(gunfinish::PaintTexture(tex, gunfinish::Role::Colour, Gold(), &why));
    REQUIRE(tex.size() == before.size());
    CHECK(std::equal(before.begin(), before.begin() + 60, tex.begin()));  // the header and the table
    const std::size_t first = 40 + 4 * 5;
    std::size_t blocks = 0;
    for (std::size_t at = first; at + 8 <= tex.size(); at += 8, ++blocks) {
        const auto ends = dxt::BlockEnds(tex.data() + at);
        CHECK(dxt::FourColours(tex.data() + at, true));
        CHECK(ends[0].r > ends[0].b + 20);  // warm: gold (the light end #FFF9DD)
        CHECK(ends[1].r > ends[1].b);
        CHECK(ends[0].g > ends[1].g);  // the light end stays the lighter
    }
    CHECK(blocks == 8 + 2 + 1 + 1 + 1);
    // A DXT1 block with transparent texels (the first not greater) keeps that kind.
    Bytes cut = Tex(true, 4, 4, 1, Rgb565(40, 40, 40), Rgb565(200, 200, 200), 0xFFFFFFFFu);
    REQUIRE(gunfinish::PaintTexture(cut, gunfinish::Role::Colour, Gold(), &why));
    CHECK_FALSE(dxt::FourColours(cut.data() + 44, true));
    CHECK(Get16(cut, 44 + 4) == 0xFFFF);  // its texels still transparent
    // DXT5: the alpha half untouched, a pattern's blocks encoded again.
    Bytes five = Tex(false, 32, 32, 3, Rgb565(220, 220, 220), Rgb565(30, 30, 30), 0x1B1B1B1Bu);
    const Bytes five0 = five;
    REQUIRE(gunfinish::PaintTexture(five, gunfinish::Role::Colour, Arctic(), &why));
    const std::size_t first5 = 40 + 4 * 3;
    bool changed = false;
    for (std::size_t at = first5; at + 16 <= five.size(); at += 16) {
        CHECK(std::equal(five0.begin() + static_cast<std::ptrdiff_t>(at), five0.begin() + static_cast<std::ptrdiff_t>(at + 8),
                         five.begin() + static_cast<std::ptrdiff_t>(at)));
        changed = changed || !std::equal(five0.begin() + static_cast<std::ptrdiff_t>(at + 8), five0.begin() + static_cast<std::ptrdiff_t>(at + 16),
                                         five.begin() + static_cast<std::ptrdiff_t>(at + 8));
        const auto ends = dxt::BlockEnds(five.data() + at + 8);
        CHECK(ends[0].b >= ends[0].r);  // arctic: cold
    }
    CHECK(changed);
}

TEST_CASE("a specular map takes the shine; normal maps and unreadable files stay as they are", "[gun-finish]") {
    Bytes mm = Tex(true, 8, 8, 1, Rgb565(100, 100, 100), Rgb565(50, 50, 50), 0);
    std::string why;
    REQUIRE(gunfinish::PaintTexture(mm, gunfinish::Role::Specular, Gold(), &why));  // 1.8 times
    CHECK(dxt::BlockEnds(mm.data() + 44)[0].g > 160);
    Paint dull = Gold();
    dull.shine = 0.5f;
    Bytes mm2 = Tex(true, 8, 8, 1, Rgb565(100, 100, 100), Rgb565(50, 50, 50), 0);
    REQUIRE(gunfinish::PaintTexture(mm2, gunfinish::Role::Specular, dull, &why));
    CHECK(dxt::BlockEnds(mm2.data() + 44)[0].g < 60);
    Bytes nm = Tex(true, 8, 8, 1, Rgb565(128, 128, 255), Rgb565(120, 130, 250), 0);
    const Bytes nm0 = nm;
    REQUIRE(gunfinish::PaintTexture(nm, gunfinish::Role::Other, Gold(), &why));
    CHECK(nm == nm0);
    Bytes bad = Tex(true, 8, 8, 1, 0, 0, 0);
    bad[4] = 0x99;  // another version
    const Bytes bad0 = bad;
    CHECK_FALSE(gunfinish::PaintTexture(bad, gunfinish::Role::Colour, Gold(), &why));
    CHECK(bad == bad0);
    CHECK_FALSE(why.empty());
    Bytes dxt3 = Tex(false, 8, 8, 1, 0, 0, 0);
    std::memcpy(dxt3.data() + 20, "DXT3", 4);
    CHECK_FALSE(gunfinish::PaintTexture(dxt3, gunfinish::Role::Colour, Gold(), &why));
    Bytes shortTable = Tex(true, 8, 8, 2, 0, 0, 0);
    shortTable.resize(shortTable.size() - 4);  // its last level runs past the end
    CHECK_FALSE(gunfinish::PaintTexture(shortTable, gunfinish::Role::Colour, Gold(), &why));
    CHECK(gunfinish::RoleOf("pawn\\wp\\wp02\\model\\wp0201_BM") == gunfinish::Role::Colour);
    CHECK(gunfinish::RoleOf("pawn\\wp\\wp02\\model\\wp0200_mm") == gunfinish::Role::Specular);
    CHECK(gunfinish::RoleOf("pawn\\wp\\wp02\\model\\wp0200_NM") == gunfinish::Role::Other);
}

TEST_CASE("an item picture painted: its shape kept, its colours the finish's", "[gun-finish]") {
    std::vector<Rgba> px(8 * 8, Rgba{0, 0, 0, 0});
    for (int i = 0; i < 32; ++i) px[static_cast<std::size_t>(i)] = {static_cast<std::uint8_t>(60 + i * 5), static_cast<std::uint8_t>(60 + i * 5),
                                                                   static_cast<std::uint8_t>(60 + i * 5), 255};
    gunfinish::PaintPicture(px, 8, 8, Gold());
    for (int i = 0; i < 32; ++i) {
        CHECK(px[static_cast<std::size_t>(i)].a == 255);
        CHECK(px[static_cast<std::size_t>(i)].r > px[static_cast<std::size_t>(i)].b);
    }
    for (int i = 32; i < 64; ++i) CHECK(px[static_cast<std::size_t>(i)].a == 0);
}

TEST_CASE("a gun in a finish: its own archive from the player's copy of the gun's, its colour map painted", "[gun-finish]") {
    CHECK(gunfinish::FinishId("wp02", "gold") == "fwp02gold");
    CHECK(gunfinish::FinishId("WP1D", "nightops") == "fwp1dnightops");
    CHECK(gunfinish::FinishArchiveName("fwp02gold") == "rmFinish_fwp02gold");
    CHECK(gunfinish::GameArchiveName("wp02") == "uWp02.arc");
    CHECK(gunfinish::GameArchiveName("wp1a") == "uWp1a.arc");
    CHECK(gunfinish::GameArchiveName("pl00").empty());
    CHECK(gunfinish::PatternOf("camo") == Pattern::Camo);
    CHECK(gunfinish::PatternOf("stripes") == Pattern::Stripes);  // the Credits crate's (2026-12-27)
    CHECK_FALSE(gunfinish::PatternOf("polka").has_value());
    const Bytes bm = Tex(true, 8, 8, 2, Rgb565(200, 200, 200), Rgb565(40, 40, 40), 0xE4E4E4E4u);
    const Bytes nm = Tex(true, 8, 8, 2, Rgb565(128, 128, 255), Rgb565(120, 130, 250), 0x1B1B1B1Bu);
    Bytes model(0x40 + 2 * 64 + 16, 0x11);
    std::memcpy(model.data(), "MOD\0", 4);
    model[4] = 0x9C;
    model[5] = 0x01;
    Put32(model, 0x20, 2);
    Put32(model, 0x34, 0x40);
    for (std::size_t i = 0; i < 2; ++i) {
        std::memset(model.data() + 0x40 + i * 64, 0, 64);
        const std::string path = i == 0 ? "pawn\\wp\\wp02\\model\\wp0200_BM" : "pawn\\wp\\wp02\\model\\wp0200_NM";
        std::memcpy(model.data() + 0x40 + i * 64, path.data(), path.size());
    }
    const Bytes archive = fx::WriteArchive({
        {"pawn\\wp\\wp02\\model\\wp0200_BM", gunmodel::kTypeTexture, bm},
        {"pawn\\wp\\wp02\\model\\wp0200_NM", gunmodel::kTypeTexture, nm},
        {"pawn\\wp\\wp02\\model\\wp0200", gunmodel::kTypeModel, model},
    });
    std::vector<std::string> log;
    const auto built = gunfinish::BuildFinishArchive(archive, "pawn\\wp\\wp02\\model\\wp0200", "fwp02gold", Gold(), &log);
    for (const std::string& line : log) UNSCOPED_INFO(line);
    REQUIRE(built.has_value());
    CHECK(built->model_path == "pawn\\wp\\rm\\fwp02gold\\wp0200");
    const auto paintedBm = fx::ReadArchiveEntry(built->archive, "pawn\\wp\\rm\\fwp02gold\\wp0200_BM", gunmodel::kTypeTexture);
    const auto keptNm = fx::ReadArchiveEntry(built->archive, "pawn\\wp\\rm\\fwp02gold\\wp0200_NM", gunmodel::kTypeTexture);
    REQUIRE(paintedBm.has_value());
    REQUIRE(keptNm.has_value());
    CHECK(*paintedBm != bm);
    CHECK(*keptNm == nm);
    CHECK(std::any_of(log.begin(), log.end(), [](const std::string& l) { return l.find("wp0200_BM painted") != std::string::npos; }));
}

TEST_CASE("an illustrated archive bakes the receiver across UVs and keeps a mip chain", "[gun-finish]") {
    // One MOD 156 side, two triangles in a strip, all on the same colour map.
    constexpr unsigned maps = 128, mat = maps+64, mesh = mat+160, vb = mesh+52, ib = vb+4*32;
    const std::string path = "pawn\\wp\\wp19\\model\\wp1900";
    const std::string name = path + "_BM";
    Bytes model(ib+8,0);
    std::memcpy(model.data(),"MOD\0",4);
    model[4] = 156;
    Put16(model,8,1); Put16(model,10,1);
    Put32(model,24,128); Put32(model,32,1);
    Put32(model,52,maps); Put32(model,56,mesh);
    Put32(model,60,vb); Put32(model,68,ib);
    Put32(model,112,0x3f800000); Put32(model,120,0x3f800000);
    std::memcpy(model.data()+maps,name.data(),name.size());
    Put32(model,mat+24,1);
    model[mesh+5]=1;
    model[mesh+8]=32;
    Put16(model,mesh+12,4); Put32(model,mesh+32,4);
    for (unsigned i=0; i<4; ++i) {
        const unsigned p=vb+i*32;
        Put16(model,p,(i&1)?0:32767);
        Put16(model,p+4,(i&2)?0:32767);
        model[p+17]=255;
        Put16(model,p+24,(i&1)?0x3c00:0);
        Put16(model,p+26,(i&2)?0x3c00:0);
        Put16(model,ib+i*2,i);
    }
    const auto bm = Tex(true,32,32,3,Rgb565(220,220,220),Rgb565(40,40,40),0);
    auto make = [&] {
        return fx::WriteArchive({{name,gunmodel::kTypeTexture,bm},{path,gunmodel::kTypeModel,model}});
    };
    auto paint = Gold();
    paint.design = gunfinish::DesignOf("specimen03");
    REQUIRE(paint.design);
    CHECK_FALSE(gunfinish::BuildFinishArchive(make(),path,"proof",paint,nullptr));
    Bytes pixels(720*300*4);
    for (int y=78; y<170; ++y) for (int x=231; x<323; ++x) {
        const auto i = static_cast<std::size_t>((y*720+x)*4);
        pixels[i+2]=240; pixels[i+3]=255;
    }
    paint.ink = gunfinish::ReadInk(*paint.design,720,300,pixels);
    const auto built = gunfinish::BuildFinishArchive(make(),path,"proof",paint,nullptr);
    REQUIRE(built);
    const auto tex = fx::ReadArchiveEntry(built->archive,built->model_path+"_BM",gunmodel::kTypeTexture);
    REQUIRE(tex);
    REQUIRE(Get16(*tex,12)==64);
    REQUIRE(Get16(*tex,14)==64);
    REQUIRE((*tex)[8]==4);
    const auto pixel = [&](unsigned mip, unsigned x, unsigned y) {
        const unsigned offset = Get16(*tex,40+4*mip);
        const unsigned start = offset + ((y/4)*(16>>mip) + x/4)*8;
        REQUIRE(start+8<=tex->size());
        return dxt::DecodeDxt1(tex->data()+start)[(y%4)*4+x%4];
    };
    CHECK(pixel(0,27,27).g<20);
    CHECK(pixel(0,27,27).r>210);
    CHECK(pixel(1,13,13).g<30);
    CHECK(pixel(0,4,4).g>50);
    Put32(model,mesh+32,0xffffffff);
    CHECK_FALSE(gunfinish::BuildFinishArchive(make(),path,"proof",paint,nullptr));
}
