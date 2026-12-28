#pragma once

#include <AutoSyncCore.h>

#include <cstdint>
#include <optional>
#include <string>

class Section;

namespace autosync {

// Per-book ReadTimes, kept in the book's cache next to progress.bin: both describe the position on this
// device, so a cleared cache (a re-downloaded book, Clear Reading Cache) drops them together and a book
// moved with its cache keeps them. The reader's Delete Cache keeps the position but not this record;
// the next sync then decides once by the smart comparison. nullopt when the book has no readable record.
std::optional<ReadTimes> loadReadTimes(const std::string& bookPath);

// The reader found no usable saved position. When progress.bin exists, the page shown is only a fallback:
// drop the record, so the next sync compares positions instead of pushing the fallback over the real one
// on the server. Without the file the record stays: a sync on the first open writes it before any position.
void notePositionUnread(const std::string& bookPath);

// The reader reports every saved position. The first one in a reading session is where the book
// opened, or the first move when progress.bin exists but could not be read; any later page turn (see
// isPageTurn) is stamped with the reader's clock and kept in memory until flushPageTurn() writes it
// when the reader exits, sleep included. Without a clock the turn still counts, after every stamp
// recorded so far.
// `offset` is where the saved page's text begins; `section` is the chapter it is in, when loaded.
void notePositionSaved(const std::string& bookPath, int spineIndex, int page, std::optional<uint32_t> offset,
                       const Section* section);
void flushPageTurn();

// A sync pushed or applied a position the server stamped serverTs: the page turns so far are covered.
void noteSynced(const std::string& bookPath, int64_t serverTs);

}  // namespace autosync
