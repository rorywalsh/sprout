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

  return true;
}

}  // namespace sprout::exporting
