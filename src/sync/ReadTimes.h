#pragma once

#include <AutoSyncCore.h>

#include <optional>
#include <string>

namespace autosync {

// Per-book ReadTimes, kept in the book's cache next to progress.bin: both describe the position on this
// device, so a cleared cache (a re-downloaded book, Clear Reading Cache) drops them together and a book
// moved with its cache keeps them. The reader's Delete Cache keeps the position but not this record;
// the next sync then decides once by the smart comparison. nullopt when the book has no readable record.
std::optional<ReadTimes> loadReadTimes(const std::string& bookPath);

// The reader reports every saved position. The first one in a reading session is where the book
// opened; any later change is a page turn, stamped with the trusted clock (none without one) and
// kept in memory until flushPageTurn() writes it when the reader exits, sleep included.
void notePositionSaved(const std::string& bookPath, int spineIndex, int pageNumber);
void flushPageTurn();

// A sync pushed or applied a position the server stamped serverTs: the page turns so far are covered.
void noteSynced(const std::string& bookPath, int64_t serverTs);

}  // namespace autosync
