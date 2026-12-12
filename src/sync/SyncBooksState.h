#pragma once

#include <OpdsSyncFeed.h>

#include <optional>
#include <string>
#include <vector>

#include "OpdsServerStore.h"

namespace autosync {

// The books Sync Books keeps up to date, in SYNC_STATE_FILE: empty when there is no file, nullopt when
// it exists but cannot be read (writing then would drop every book it lists).
std::optional<std::vector<SyncedBook>> loadSyncState();
bool saveSyncState(const std::vector<SyncedBook>& books);

// The OPDS browser saved book `id` from `server` at `path`. Sync Books follows the first server, so
// only its books are recorded, with no date: the next sync adopts the copy. Knowing the path keeps a
// book findable when its name came from the server rather than from its author and title. The id must
// be the one the Sync Books feed lists; a server that answers the browser with OPDS 2.0 may give
// another, and that book is then found by its author and title only.
void rememberDownloadedBook(const OpdsServer& server, const std::string& id, const std::string& path);

}  // namespace autosync
