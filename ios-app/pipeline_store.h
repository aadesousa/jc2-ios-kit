// The Metal driver's store of shaders and pipeline descriptions, prepared before the driver opens
// it. The driver rebuilds everything in the store behind the start cover (see overlay_view.mm), so
// what is in it does not have to be built during play.
//
// Two things are added:
//   - a starting set, if the app was built with one (tools/pipeline_seed), once for each set and only
//     with the picture drawn in one piece, for which it was made;
//   - with the picture drawn in one piece, a copy without multisampling of every stored pipeline
//     that has it: a store from before that setting would otherwise be of no use.
//
// Entries are only ever added at the end, and a description only when both of its shaders are
// there. The driver checks each entry's hash and cuts a file off at the first bad one, so a write
// that is cut short costs entries but does no harm.
//
// The driver does not use the runtime's cache folder. It asks iOS for the Caches folder itself, and
// iOS may empty that one while the app is not running. So a copy is kept in a folder of the app's
// own, and an emptied store is filled from it.
#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace pipeline_store {

struct Result {
  std::size_t shaders_added = 0;
  std::size_t seeded = 0;          // descriptions out of the starting set
  std::size_t single_sampled = 0;  // copies without multisampling
  std::size_t before = 0;          // descriptions in the store as it was found
  std::size_t descriptions = 0;    // in the store now
  std::string note;                // why something was left out; empty when all went well
};

// Where the driver keeps the store: `caches` is the app's Library/Caches (NSCachesDirectory).
std::filesystem::path DriverStore(const std::filesystem::path& caches);

// Where the driver keeps what the phone compiled, in one file ("part") for each save.
std::filesystem::path DriverParts(const std::filesystem::path& caches);

struct Parts {
  std::size_t found = 0;
  std::size_t removed = 0;
};

// Before the driver starts. It saves a part every 20 seconds of play in which anything new was
// compiled, most with a handful of pipelines, and at a start that finds more than 64 parts it throws
// all of them away: everything is then compiled again behind the start cover. So when there are
// that many, the smallest go, down to 40. The driver compiles what was in those again at this
// start, a few seconds' work, and saves it as one part.
Parts TrimParts(const std::filesystem::path& parts);

// Before Prepare: when the store is missing or empty, takes it from the safe copy. True if it did.
bool Restore(const std::filesystem::path& store, const std::filesystem::path& safe);

// Renews the safe copy when the store has changed. Not while the starting set is unproven. May run
// while the driver adds to the store: an entry that is cut off is dropped when the copy is used.
// True if the copy was renewed.
bool Save(const std::filesystem::path& store, const std::filesystem::path& safe);

// Copies the two files to `folder`, for the player to send. A store the starting set was never
// added to holds only what this device drew, which is worth more: it is also kept once, in a
// folder of its own. True if there was something to copy and it was copied.
bool Export(const std::filesystem::path& store, const std::filesystem::path& folder);

// `store` is the folder with <title>.xsh and <title>.metal.xpso; it is made when it is missing.
// `seed` is the folder with seed.xsh and seed.xpso and may be missing.
Result Prepare(const std::filesystem::path& store, const std::filesystem::path& seed,
               bool one_piece);

// Call when the driver has built everything in the store. Until then the set counts as not proven:
// if the app ends three times before this is called, the set is taken out again.
void Built(const std::filesystem::path& store);

}  // namespace pipeline_store
