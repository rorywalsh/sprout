#include "export/gate.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <string>

#include "export/wav.h"
#include "model/model.h"

namespace sprout::exporting {

bool validateStagedBank(const std::filesystem::path& stagingRoot, const std::string& slug,
                        std::string& bankId, std::string& error) {
  bankId.clear();
  const std::filesystem::path bankJson = stagingRoot / slug / "bank.json";
  std::error_code code;
  if (!std::filesystem::is_regular_file(bankJson, code)) {
    error = "bank \"" + slug + "\" has no bank.json";
    return false;
  }

  model::Bank bank;
  std::string parseError;
  if (!model::loadBankFile(bankJson.string(), bank, parseError)) {
    error = "bank " + bankJson.string() + " is invalid: " + parseError;
    return false;
  }
  if (bank.events.empty()) {
    error = "bank \"" + slug + "\" has no events";
    return false;
  }

  int wavCount = 0;
  const std::filesystem::path audio = stagingRoot / slug / "audio";
  for (const auto& entry : std::filesystem::directory_iterator(audio, code)) {
    if (code) break;
    if (!entry.is_regular_file()) continue;
    if (entry.path().extension() != ".wav") continue;
    WavInfo info;
    if (!verifyWav(entry.path().string(), -1, 48000, info, error)) {
      return false;
    }
    wavCount += 1;
  }
  if (code) {
    error = "could not read staged audio for \"" + slug + "\": " + code.message();
    return false;
  }
  if (wavCount == 0) {
    error = "bank \"" + slug + "\" staged no WAV audio";
    return false;
  }

  bankId = bank.bankId;
  return true;
}

bool validateStagedSet(const std::filesystem::path& stagingRoot,
                       const std::vector<std::string>& slugs, std::string& error) {
  error.clear();
  if (slugs.empty()) {
    error = "no banks selected";
    return false;
  }

  std::set<std::string> caseInsensitiveSlugs;
  std::set<std::string> bankIds;

  for (const std::string& slug : slugs) {
    std::string lower = slug;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char character) {
      return static_cast<char>(std::tolower(character));
    });
    if (!caseInsensitiveSlugs.insert(lower).second) {
      error = "bank slug \"" + slug + "\" is not unique in the export set";
      return false;
    }

    std::string bankId;
    std::string bankError;
    if (!validateStagedBank(stagingRoot, slug, bankId, bankError)) {
      error = "bank \"" + slug + "\": " + bankError;
      return false;
    }
    if (bankId.empty()) {
      error = "bank \"" + slug + "\" has no bank id";
      return false;
    }
    if (!bankIds.insert(bankId).second) {
      error = "bank id \"" + bankId + "\" is used by more than one bank in the export set";
      return false;
    }
  }

  return true;
}

}  // namespace sprout::exporting
