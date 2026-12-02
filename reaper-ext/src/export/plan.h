#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace sprout::exporting {

struct BankChoice {
  std::string slug;
  std::string name;
};

/**
 * Resolve a comma/semicolon/space separated bank list against slugs and names.
 * An empty list selects every bank. Unknown or ambiguous tokens are errors.
 */
std::vector<std::string> selectBanks(const std::string& selection,
                                     const std::vector<BankChoice>& banks,
                                     std::string& error);

struct ExportConflict {
  std::string slug;
  std::filesystem::path destination;
};

/** Existing `<root>/<slug>` directories that need overwrite confirmation. */
std::vector<ExportConflict> findConflicts(const std::filesystem::path& destinationRoot,
                                          const std::vector<std::string>& slugs);

/**
 * Copy a staged bank into `<destinationRoot>/<slug>`. Only Sprout-owned entries
 * (`audio/` and `staging.txt`) are replaced; unrelated files in the destination
 * directory are preserved.
 */
bool publishStagedBank(const std::filesystem::path& stagingRoot,
                       const std::filesystem::path& destinationRoot,
                       const std::string& slug, std::string& error);

/**
 * Publish several staged banks as one set. All staging bundles are checked
 * before any destination is touched; on failure the previous directories are
 * restored.
 */
bool publishStagedSet(const std::filesystem::path& stagingRoot,
                      const std::filesystem::path& destinationRoot,
                      const std::vector<std::string>& slugs, std::string& error);

}  // namespace sprout::exporting
