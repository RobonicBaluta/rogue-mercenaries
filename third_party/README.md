# Third-party code

Vendored, unmodified upstream release files. Do not edit them; update by downloading a new
release and recording it here. Project warning flags (`/W4 /WX`) are not applied to these files
(they are included as SYSTEM headers or compiled in separate targets).

| Component | Version | Files | Source URL | License | Used by |
|---|---|---|---|---|---|
| nlohmann/json | v3.11.3 | `nlohmann/include/nlohmann/json.hpp` (SHA-256 `9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`) | https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp | MIT (`nlohmann/LICENSE.MIT`, from https://raw.githubusercontent.com/nlohmann/json/v3.11.3/LICENSE.MIT) | `rm_core` (private), `rm_tests`, `rm_sim` |
| MinHook | v1.3.4 | `minhook/include`, `minhook/src` (release archive SHA-256 `172708123daa0c98d20d3a980b16a50be14af243dc95dee6f79c24193ad010e4`) | https://github.com/TsudaKageyu/minhook/archive/refs/tags/v1.3.4.zip | BSD-2-Clause (`minhook/LICENSE.txt`) | `rm_re5` (shipped inside `dinput8.dll`) |
| Dear ImGui | v1.91.9 | core sources plus `backends/imgui_impl_dx9.*`, `backends/imgui_impl_win32.*` (release archive SHA-256 `3fe9e93066e37c630cbbada821a45812cd86df0f21a476cf74c925e1b649878d`) | https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9.zip | MIT (`imgui/LICENSE.txt`) | `rm_re5` (shipped inside `dinput8.dll`) |
| Catch2 (amalgamated) | v3.7.1 | `catch2/catch_amalgamated.hpp` (SHA-256 `91d47e2ddfb2949df22ff582d6c292554184da743e11d3811dcdd06b5b0a159b`), `catch2/catch_amalgamated.cpp` (SHA-256 `450fc5f213a87668f0f48c91a2afa4f4226186fef453d36e6fa3bc184ccdb9ba`) | https://github.com/catchorg/Catch2/releases/download/v3.7.1/catch_amalgamated.hpp and `.../catch_amalgamated.cpp` | BSL-1.0 (`catch2/LICENSE.txt`, from https://raw.githubusercontent.com/catchorg/Catch2/v3.7.1/LICENSE.txt) | `rm_tests` only (not shipped) |
| UnRAR | 7.3.2 | `unrar/` (the whole source archive as released; SHA-256 of `unrarsrc-7.3.2.tar.gz` `f61a1160d6e2ebbda2ad353c8e82f62ab4312f97fde23c6c2c982d25e0014f99`) | https://www.rarlab.com/rar/unrarsrc-7.3.2.tar.gz | UnRAR licence (`unrar/license.txt`: freeware for handling RAR archives; never to make a RAR-compatible archiver; its paragraph 2 goes with the mod, in `installer/README.txt` and `adapters/re5/src/mod_extract.*`) | `rm_unrar` (its DLL project's sources with RARDLL, UNRAR, SILENT), shipped inside `dinput8.dll` |
| LZMA SDK | 26.06 (2026-11-06) | `lzma/C/`: the 7z example's decoder files and headers; `lzma/DOC/lzma-sdk.txt`, `7zC.txt`; `7zMain.example.c.txt` (the example, for reference) (SHA-256 of `lzma2606.7z` `1d9da340870b12712e9068be178a4436fbad785486b62aed6e2aa88ea1e3bb65`) | https://github.com/ip7z/7zip/releases/download/26.06/lzma2606.7z (linked from https://www.7-zip.org/sdk.html) | Public domain (`lzma/DOC/lzma-sdk.txt`) | `rm_lzma` (Z7_PPMD_SUPPORT, Z7_EXTRACT_ONLY), shipped inside `dinput8.dll` |
| stb_vorbis | v1.25 | `stb/stb_vorbis.c` (SHA-256 `97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764`) | https://raw.githubusercontent.com/nothings/stb/master/stb_vorbis.c | Public domain or MIT, either (its own last lines) | `rm_re5` (the Rogue soundtracks' jukebox and SHOP taste: decodes the albums' Ogg files), shipped inside `dinput8.dll` |

Downloaded 2026-10-27 with `curl -sSfL` from the URLs above; hashes from `sha256sum`. UnRAR and the LZMA SDK on 2026-12-02 (the user's
pick on the Mod Downloads Fix page), unpacked with Windows' tar. stb_vorbis on 2026-12-07 (the Rogue soundtracks).
