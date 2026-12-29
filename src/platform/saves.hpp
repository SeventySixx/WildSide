// The files of the save slots, in a folder beside the program.
#pragma once

#include <string>

#include "sim/snapshot.hpp"

namespace ws {

// `folder` ends with its separator. Writing makes the folder, and replaces a slot only once the new file is whole.
bool store_save(const std::string& folder, int slot, const SaveGame& save);
// False for an empty slot or a file that cannot be read.
bool fetch_save(const std::string& folder, int slot, SaveGame& save);

// The player's own folder (on Windows under AppData\Roaming), made if missing; `fallback` if the system gives none. The
// first time, settings and saves found in `fallback` (where they were kept before) are copied there; the old ones stay.
std::string user_folder(const std::string& fallback);

}  // namespace ws
