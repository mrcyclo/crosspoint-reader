#pragma once

#include <cstdint>
#include <string>

namespace autosync {

// When a book last left the screen, kept in RTC memory: it survives deep sleep and silent
// restarts, not power loss. Both calls need a trusted clock; without one nothing counts as recent.
void noteReadingStopped(const std::string& bookPath);
bool bookReadRecently(const std::string& bookPath, uint32_t windowSeconds);

// The next open of `bookPath` skips Sync On Open once: the reader a silent restart reopens, and the one
// an AutoOpen session returns to without a restart, must not sync again. Any EPUB open takes the flag,
// even one that fails, so a later open of that book syncs.
void skipNextSyncOnOpen(const std::string& bookPath);
bool takeSkipNextSyncOnOpen(const std::string& bookPath);

// Sync On Open's gates for opening `bookPath`, and a battery below MIN_SYNC_BATTERY_PERCENT. A book
// without a saved position (its cache was cleared, as when Sync Books re-downloads it) opens at the
// start, so the skip window does not hold its sync back.
bool syncOnOpenWanted(bool skipOnce, const std::string& bookPath, bool hasPosition);

// Joins a saved network the way sleep does, for up to about 20 seconds plus a scan. Defined in main.cpp;
// on failure the caller turns Wi-Fi off. Reads the Wi-Fi store on SD: hold a RenderLock around the call.
bool joinSavedWifi();

}  // namespace autosync
