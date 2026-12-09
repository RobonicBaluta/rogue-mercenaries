// Browse Hosts' ping (2026-12-07, 20e6e18: "no more Runtime Error on going online"), the rules online_sessions.cpp follows,
// here so the tests pin them. Steam's networking utilities (ISteamNetworkingUtils004, 003 else) from steamclient's own
// CreateInterface. The virtual slots, as steamclient's vtable for 003/004 has them (each slot's `ret N` read from
// steamclient.dll, 2026-12-07):
//   0 AllocateMessage(int)            1 GetRelayNetworkStatus(status*)       2 GetLocalPingLocation(place&) -> float age
//   3 EstimatePingTimeBetweenTwoLocations(a&, b&)  4 EstimatePingTimeFromLocalHost(place&)  5 ConvertPingLocationToString(place&, text, size)
//   6 ParsePingLocationString(text, place&)        7 CheckPingDataUpToDate(float max age)
// InitRelayNetworkAccess is NOT virtual: Valve's header makes it an inline CheckPingDataUpToDate(1e10f). Treating slot 1 as
// InitRelayNetworkAccess called GetRelayNetworkStatus with a stack word as its pointer: steamclient faulted holding its
// 'NetworkAndCachedRoutes' lock, and RE5's next Steam call (create or search a lobby) aborted the game with "Runtime Error!".
#pragma once

namespace rmre5::steamping {

inline constexpr int kSlotRelayStatus = 1, kSlotLocalPing = 2, kSlotEstimateFromHere = 4, kSlotPingToText = 5, kSlotPingFromText = 6,
                     kSlotCheckPingData = 7;
// Valve's inline InitRelayNetworkAccess: CheckPingDataUpToDate with this age.
inline constexpr float kInitRelayMaxAge = 1e10f;

// ESteamNetworkingAvailability's values: anything else from slot 1 means the vtable is not the one above.
constexpr bool KnownAvailability(int value) {
    switch (value) {
        case -102: case -101: case -100: case -10: case 0: case 1: case 2: case 3: case 100: return true;
        default: return false;
    }
}

// Slot 1 returns the status's first field: both must be the same availability, and no Steam call may have faulted (a fault
// inside steamclient leaves its lock taken: no more ping calls that session), or the relay network is not started.
constexpr bool RelayStatusTrusted(bool faulted, int returned, int field) {
    return !faulted && returned == field && KnownAvailability(returned);
}

}  // namespace rmre5::steamping
