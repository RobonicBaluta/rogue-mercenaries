# Reviewing Legendary Field Crate finishes

The Field Crate's `finishes` list in `configs/crates.json` controls the drops. The developer wardrobe can sample unreleased illustrated entries with a `review` list. Selecting a sample temporarily overrides that gun's appearance. It has no inventory serial, charge or save entry. Equipping another drop for that gun, toggling the sample off or quitting ends the preview.

For the first review use the Hydra and M29 on matching builds, with developer mode enabled on the wearer. Open **Wardrobe → Guns**, press **A** on a SAMPLE before starting an arena, and take the corresponding gun. Check the tile and both sides of the actual weapon in sun and shade. Match each row on the wearer's and observer's screens.

| Gun | Pattern | Check at Mint, Field and Battered |
| --- | --- | --- |
| Hydra | Fixed | The iris stays on the receiver. The tendons break up and steel shows through near the edges. |
| M29 | #660 | The disc covers the cylinder. |
| M29 | #110 | A near miss shifts the ring off centre. |
| M29 | #190 and #191 | The whole sky moves. Compare the moons on the barrel with the position of the disc. |

## Regenerating the private comparison page

Use the repository root, an installed copy of the game and the workshop's Finish Studio files. Set `STUDIO` to that directory if it is in another checkout. The gallery generator uses Node with `@napi-rs/canvas`. The shipped PNG layers are already baked. Only rerun `node scripts/gun_pictures/export_prints.cjs path/to/tools/skin-studio` after changing the original artwork.

After the usual Win32 build run the following in a shell with CMake on the path.

```powershell
cmake --build build/win32 --config Release --target rm_finish_proof
node scripts/gun_pictures/proof.cjs "G:/SteamLibrary/steamapps/common/Resident Evil 5" build/win32/Release/rm_finish_proof.exe
```

Open `build/review/Legends of the Field.html`. The page uses the game's 102 px item sheet and the compressed materials rebuilt from the co-op message. It stops building on a mismatch. Arena lighting, stance and what a partner actually sees still need an in-game check. Keep the output private. The `local` folder contains files derived from the installed game.

## After approval

Add only the approved IDs to the Field Crate list and remove their review numbers. Update the test expectations for the new active list. The code counts gun and finish pairs equally within the 1% Legendary roll. The two existing Molten pairs and two approved additions give 0.25% per pair. All eight additions would give 0.10% each. Check the contents list, opening, equip, reload and partner view again before release.
