#pragma once

#include <cstdint>
#include <string>

namespace autosync {

// When a book last left the screen, kept in RTC memory: it survives deep sleep and silent
// restarts, not power loss. Both calls need a trusted clock; without one nothing counts as recent.
void noteReadingStopped(const std::string& bookPath);
bool bookReadRecently(const std::string& bookPath, uint32_t windowSeconds);

// The next reader open skips Sync On Open once: the reader a silent restart reopens, and the one an
// AutoOpen session returns to without a restart, must not sync again.
void skipNextSyncOnOpen();
bool takeSkipNextSyncOnOpen();

// Sync On Open's gates for opening `bookPath`. A book without a saved position (its cache was cleared,
// as when Sync Books re-downloads it) opens at the start, so the skip window does not hold its sync back.
bool syncOnOpenWanted(bool skipOnce, const std::string& bookPath, bool hasPosition);

}  // namespace autosync
