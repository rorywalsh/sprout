#include "export/plan.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>

namespace sprout::exporting {
namespace {

std::string trim(const std::string& value) {
  std::size_t begin = 0;
  while (begin < value.size() &&
         std::isspace(static_cast<unsigned char>(value[begin]))) {
    begin += 1;
  }
  std::size_t end = value.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(value[end - 1]))) {
    end -= 1;
  }
  return value.substr(begin, end - begin);
}

std::string lower(std::string value) {
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return value;
}

std::vector<std::string> tokens(const std::string& value) {
  std::vector<std::string> result;
  std::string current;

  for (const char character : value) {
    if (character == ',' || character == ';' ||
        std::isspace(static_cast<unsigned char>(character))) {
      if (!current.empty()) {
        result.push_back(current);
        current.clear();
      }
    } else {
      current.push_back(character);
    }
  }
  if (!current.empty()) result.push_back(current);
  return result;
}

}  // namespace

std::vector<std::string> selectBanks(const std::string& selection,
                                     const std::vector<BankChoice>& banks,
                                     std::string& error) {
  error.clear();
  std::vector<std::string> selected;

  const std::string trimmed = trim(selection);
  if (trimmed.empty()) {
    for (const auto& bank : banks) selected.push_back(bank.slug);
    return selected;
  }

  std::set<std::string> seen;
  for (const std::string& token : tokens(trimmed)) {
    const std::string needle = lower(token);
    std::vector<std::string> matches;

    for (const auto& bank : banks) {
      if (lower(bank.slug) == needle || lower(bank.name) == needle) {
        if (matches.empty() || matches.back() != bank.slug) matches.push_back(bank.slug);
      }
    }

    if (matches.empty()) {
      error = "unknown bank \"" + token + "\"";
      return {};
    }
    if (matches.size() > 1) {
      error = "bank \"" + token + "\" is ambiguous; use its slug";
      return {};
    }
    if (seen.insert(matches.front()).second) selected.push_back(matches.front());
  }

  return selected;
}

std::vector<ExportConflict> findConflicts(const std::filesystem::path& destinationRoot,
                                          const std::vector<std::string>& slugs) {
  std::vector<ExportConflict> conflicts;
  for (const auto& slug : slugs) {
    const std::filesystem::path destination = destinationRoot / slug;
    std::error_code code;
    if (std::filesystem::exists(destination, code)) {
      conflicts.push_back({slug, destination});
    }
  }
  return conflicts;
}

bool publishStagedBank(const std::filesystem::path& stagingRoot,
                       const std::filesystem::path& destinationRoot,
                       const std::string& slug, std::string& error) {
  error.clear();
  if (slug.empty()) {
    error = "bank slug is empty";
    return false;
  }

  const std::filesystem::path stagingAudio = stagingRoot / slug / "audio";
  std::error_code code;
  if (!std::filesystem::is_directory(stagingAudio, code)) {
    error = "staged bank has no audio directory: " + stagingAudio.string();
    return false;
  }

  const std::filesystem::path destination = destinationRoot / slug;
  std::filesystem::create_directories(destination, code);
  if (code) {
    error = "could not create " + destination.string() + ": " + code.message();
    return false;
  }

  const std::filesystem::path destinationAudio = destination / "audio";
  std::filesystem::remove_all(destinationAudio, code);
  if (code) {
    error = "could not replace " + destinationAudio.string() + ": " + code.message();
    return false;
  }
  std::filesystem::create_directories(destinationAudio, code);
  if (code) {
    error = "could not create " + destinationAudio.string() + ": " + code.message();
    return false;
  }

  for (const auto& entry : std::filesystem::directory_iterator(stagingAudio, code)) {
    if (code) break;
    std::filesystem::copy(entry.path(), destinationAudio / entry.path().filename(),
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          code);
    if (code) break;
  }
  if (code) {
    error = "could not copy staged audio: " + code.message();
    return false;
  }

  const std::filesystem::path stagingReport = stagingRoot / slug / "staging.txt";
  if (std::filesystem::is_regular_file(stagingReport, code)) {
    std::filesystem::copy_file(
        stagingReport, destination / "staging.txt",
        std::filesystem::copy_options::overwrite_existing, code);
    if (code) {
      error = "could not copy staging.txt: " + code.message();
      return false;
    }
  }

  const std::filesystem::path stagingManifest = stagingRoot / slug / "bank.json";
  if (std::filesystem::is_regular_file(stagingManifest, code)) {
    std::filesystem::copy_file(
        stagingManifest, destination / "bank.json",
        std::filesystem::copy_options::overwrite_existing, code);
    if (code) {
      error = "could not copy bank.json: " + code.message();
      return false;
    }
  }

  return true;
}

namespace {

bool isSproutEntry(const std::filesystem::path& path) {
  const std::string name = path.filename().string();
  return name == "audio" || name == "bank.json" || name == "staging.txt";
}

bool copyUnrelatedEntries(const std::filesystem::path& backup,
                          const std::filesystem::path& destination,
                          std::string& error) {
  std::error_code code;
  if (!std::filesystem::is_directory(backup, code)) return true;

  for (const auto& entry : std::filesystem::directory_iterator(backup, code)) {
    if (code) break;
    if (isSproutEntry(entry.path())) continue;
    std::filesystem::copy(entry.path(), destination / entry.path().filename(),
                          std::filesystem::copy_options::recursive |
                              std::filesystem::copy_options::overwrite_existing,
                          code);
    if (code) break;
  }
  if (code) {
    error = "could not preserve unrelated files: " + code.message();
    return false;
  }
  return true;
}

struct BackupEntry {
  std::string slug;
  std::filesystem::path path;
  bool existed = false;
};

}  // namespace

bool publishStagedSet(const std::filesystem::path& stagingRoot,
                      const std::filesystem::path& destinationRoot,
                      const std::vector<std::string>& slugs, std::string& error) {
  error.clear();
  if (slugs.empty()) {
    error = "no banks selected";
    return false;
  }

  std::set<std::string> unique;
  for (const auto& slug : slugs) {
    if (slug.empty()) {
      error = "bank slug is empty";
      return false;
    }
    if (!unique.insert(slug).second) {
      error = "duplicate bank slug \"" + slug + "\" in export set";
      return false;
    }
  }

  std::error_code code;
  for (const auto& slug : slugs) {
    if (!std::filesystem::is_directory(stagingRoot / slug / "audio", code)) {
      error = "staged bank \"" + slug + "\" has no audio; nothing published";
      return false;
    }
    if (!std::filesystem::is_regular_file(stagingRoot / slug / "bank.json", code)) {
      error = "staged bank \"" + slug + "\" has no bank.json; nothing published";
      return false;
    }
  }

  std::filesystem::create_directories(destinationRoot, code);
  if (code) {
    error = "could not create " + destinationRoot.string() + ": " + code.message();
    return false;
  }

  std::vector<BackupEntry> backups;
  int counter = 0;

  for (const auto& slug : slugs) {
    const std::filesystem::path destination = destinationRoot / slug;
    BackupEntry backup;
    backup.slug = slug;
    if (std::filesystem::exists(destination, code)) {
      std::filesystem::path candidate;
      do {
        counter += 1;
        candidate = destinationRoot /
                    (".sprout-backup-" + slug + "-" + std::to_string(counter));
      } while (std::filesystem::exists(candidate, code));

      std::filesystem::rename(destination, candidate, code);
      if (code) {
        error = "could not back up " + destination.string() + ": " + code.message();
        for (const auto& previous : backups) {
          if (previous.existed) {
            std::error_code restoreCode;
            std::filesystem::rename(previous.path,
                                    destinationRoot / previous.slug, restoreCode);
          }
        }
        return false;
      }
      backup.path = candidate;
      backup.existed = true;
    }
    backups.push_back(backup);
  }

  for (std::size_t index = 0; index < slugs.size(); index += 1) {
    if (!publishStagedBank(stagingRoot, destinationRoot, slugs[index], error)) {
      for (std::size_t published = 0; published <= index; published += 1) {
        std::error_code cleanup;
        std::filesystem::remove_all(destinationRoot / slugs[published], cleanup);
      }
      for (const auto& backup : backups) {
        if (!backup.existed) continue;
        std::error_code restoreCode;
        std::filesystem::rename(backup.path, destinationRoot / backup.slug, restoreCode);
      }
      error = "publish failed, previous set restored: " + error;
      return false;
    }
  }

  for (const auto& backup : backups) {
    if (!backup.existed) continue;
    if (!copyUnrelatedEntries(backup.path, destinationRoot / backup.slug, error)) {
      for (const auto& slug : slugs) {
        std::error_code cleanup;
        std::filesystem::remove_all(destinationRoot / slug, cleanup);
      }
      for (const auto& entry : backups) {
        if (!entry.existed) continue;
        std::error_code restoreCode;
        std::filesystem::rename(entry.path, destinationRoot / entry.slug, restoreCode);
      }
      error = "publish failed, previous set restored: " + error;
      return false;
    }
  }

  for (const auto& backup : backups) {
    if (!backup.existed) continue;
    std::error_code cleanup;
    std::filesystem::remove_all(backup.path, cleanup);
  }

  return true;
}

}  // namespace sprout::exporting
