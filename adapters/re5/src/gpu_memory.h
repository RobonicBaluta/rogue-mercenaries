#pragma once

// The graphics card's memory and the PC's, for the logs. A tester's game stopped with "ERR08 : Memory overrun" on a
// stage's first frame with 2.5 GB of its 4 GB address space free (Discord "Sherry crash overrun" 1581746723901014047,
// 2026-12-13): the driver's Present said E_OUTOFMEMORY, and nothing in the log told how full the card or the PC was.
// address_space.h says what is left of the game's own addresses; this says the rest.

#include <string>

namespace rmre5::gpumem {

/// Once, on the mod's start-up thread: every hardware adapter through DXGI (Windows' dxgi.dll by its full path, loaded,
/// not linked; a laptop's two cards both), kept for Now(), and a line each, "gpu: card N <name> (vendor V device D), M MB
/// of its own; <its use>", then "gpu: N card(s); <the PC's memory>". Not under Wine/Proton, whose DXGI is DXVK's (a Vulkan
/// instance of its own for a log line): there the PC's memory alone.
void Init();

/// "this game uses 1830 of a 2900 MB budget on card 1 and 120 of 8000 MB shared; RAM 3.2 of 15.9 GB free, commit 7.1
/// of 20.4 GB free; on battery (63%), battery saver on" (a card's part for each card, only where Windows tells it:
/// IDXGIAdapter3, Windows 10 on; the power part only on a PC with a battery). May throw std::bad_alloc.
std::string Now();

}  // namespace rmre5::gpumem
