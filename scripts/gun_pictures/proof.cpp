// Local verification only. Use the same crate wire, tile painter, texture compressor and archive builder as the adapter.
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <nlohmann/json.hpp>
#include "rm/effects.h"
#include "rm/crates.h"
#include "rm/gun_finish.h"

using namespace rm;
namespace fs = std::filesystem;
using Bytes = gunfinish::Bytes;

static Bytes Read(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("Can't read " + path.string());
    return Bytes(std::istreambuf_iterator<char>(in), {});
}
static void Write(const fs::path& path, const Bytes& data) {
    std::ofstream out(path, std::ios::binary);
    if (!out.write(reinterpret_cast<const char*>(data.data()), data.size())) throw std::runtime_error("Can't write " + path.string());
}

// Match gun_looks.cpp's CutPixels. Only whole 4x4 blocks inside the 102 px frame are read.
static std::vector<dxt::Rgba> Tile(const Bytes& sheet, const nlohmann::json& manifest, unsigned item) {
    char key[16];
    std::snprintf(key, sizeof key, "0x%04X", item);
    const auto box = manifest.at("pictures").at(key).get<std::array<unsigned,4>>();
    if (sheet.size() < 44 || sheet[20] != 'D' || sheet[23] != '5' || box[2]-box[0] != 102 || box[3]-box[1] != 102)
        throw std::runtime_error("Expected the game's DXT5 sheet");
    const auto width = static_cast<unsigned>(sheet[12]) + sheet[13]*256;
    const auto start = sheet[40] + 256u*sheet[41] + 65536u*sheet[42] + 16777216u*sheet[43];
    std::vector<dxt::Rgba> result(102*102);
    for (unsigned y=(box[1]+3)/4*4; y+4<=box[3]; y+=4) for (unsigned x=(box[0]+3)/4*4; x+4<=box[2]; x+=4) {
        const std::size_t offset = start + (static_cast<std::size_t>(y/4)*(width/4)+x/4)*16;
        if (offset+16>sheet.size()) throw std::runtime_error("Missing tile");
        const auto texels = dxt::DecodeDxt5(sheet.data()+offset);
        for (unsigned i=0; i<16; ++i) result[(y-box[1]+i/4)*102+x-box[0]+i%4] = texels[i];
    }
    return result;
}

int main(int argc, char** argv) try {
    if (argc != 3) throw std::runtime_error("usage: proof game_directory output_directory");
    const fs::path root = fs::path(argv[1]) / "nativePC_MT/Image/Archive", out = argv[2];
    const auto manifest = nlohmann::json::parse(Read("configs/item_pictures.json"));
    const auto sheet = fx::ReadArchiveEntry(Read(root / "ShopResource.arc"), manifest.at("texture").get<std::string>(), gunmodel::kTypeTexture);
    if (!sheet) throw std::runtime_error("Item sheet missing");
    const auto json = Read("configs/crates.json");
    const std::string text(json.begin(), json.end());
    std::string error;
    auto cat = crates::LoadCatalogue(text, &error);
    if (!cat) throw std::runtime_error(error);
    std::ofstream rolls(out / "rolls.txt");
    for (auto& f : cat->finishes) {
        if (!f.paint.design) continue;
        const auto* gun = cat->FindGun(f.guns.front());
        const auto arc = gunfinish::GameArchiveName(gun->model);
        const auto path = gunmodel::BaseModelPath(arc);
        const auto original = Read(root / arc);
        const auto tile = Tile(*sheet, manifest, gun->item);
        for (int wear = 0; wear < 3; ++wear) {
            const auto ink = f.paint.Fixed() ? f.id + "-" + crates::WearName(wear) : f.id;
            const auto bytes = Read(out / (ink + ".bgra"));
            f.layers[wear] = gunfinish::ReadInk(*f.paint.design, f.paint.Fixed()?720:1024, f.paint.Fixed()?300:512, bytes);
            if (!f.layers[wear]) throw std::runtime_error(ink);
            auto numbers = f.review;
            if (numbers.empty()) {
                if (f.id == "eclipse") numbers = {660,110,190,191};
                else numbers.push_back(f.paint.Fixed() ? 1 : 417);
            }
            for (int pattern : numbers) {
                if (!wear) rolls << f.id << " " << pattern << '\n';
                crates::Worn local, received;
                local.drops.push_back({gun->id,f.id,pattern,wear});
                if (!crates::ParseWornWire(crates::WornWire(local), &received)) throw std::runtime_error("Wire rejected");
                const auto partner = crates::Known(*cat, received);
                if (partner != local) throw std::runtime_error("Wire mismatch");
                const auto bake = [&](const crates::Worn::Drop& d) {
                    const auto id = gunfinish::FinishId(gun->model,crates::DropFinishKey(d.finish,d.pattern,d.wear));
                    auto paint = crates::DropPaint(*cat->FindFinish(d.finish),d.pattern,d.wear);
                    std::vector<std::string> log;
                    auto built = gunfinish::BuildFinishArchive(original,path,id,paint,&log);
                    if (!built) {
                        for (const auto& line : log) std::cerr << line << '\n';
                        throw std::runtime_error("Build failed for "+id);
                    }
                    return std::move(built->archive);
                };
                const auto self = bake(local.drops.front());
                const auto other = bake(partner.drops.front());
                if (self != other) throw std::runtime_error("Partner archive differs");
                const auto prefix = crates::DropFinishKey(f.id,pattern,wear);
                Write(out / (prefix + ".arc"), self);
                Write(out / (prefix + "-peer.arc"), other);
                auto pixels = tile;
                gunfinish::PaintPicture(pixels,102,102,crates::DropPaint(f,pattern,wear));
                Bytes result;
                for (const auto& pixel : pixels) result.insert(result.end(),{pixel.r,pixel.g,pixel.b,pixel.a});
                Write(out / (prefix + ".rgba"),result);
                std::cout << crates::WornWire(local) << "   " << self.size() << " bytes identical\n";
            }
        }
        f.layers = {};
    }
    return 0;
} catch(const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
