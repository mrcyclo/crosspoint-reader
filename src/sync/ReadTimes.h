#pragma once

#include <AutoSyncCore.h>

#include <optional>
#include <string>

namespace autosync {

// Per-book ReadTimes on the SD card; nullopt when the book has no readable record yet.
std::optional<ReadTimes> loadReadTimes(const std::string& bookPath);

// Keeps the record with a book that moved, as the reader does for finished books.
void readTimesMoved(const std::string& from, const std::string& to);

// The reader reports every saved position. The first one in a reading session is where the book
// opened; any later change is a page turn, stamped with the trusted clock (none without one) and
// kept in memory until flushPageTurn() writes it when the reader exits, sleep included.
void notePositionSaved(const std::string& bookPath, int spineIndex, int pageNumber);
void flushPageTurn();

// A sync pushed or applied a position the server stamped serverTs: the page turns so far are covered.
void noteSynced(const std::string& bookPath, int64_t serverTs);

}  // namespace autosync
