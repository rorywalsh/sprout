#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace sprout::exporting {

struct BankReport {
  std::string slug;
  std::string name;
  int events = 0;
  int actionEvents = 0;
  int timelineEvents = 0;
  int layers = 0;
  int variations = 0;
  int segments = 0;
  int voiceBudget = 0;
  int fxBaked = 0;
  int dedupedFiles = 0;
  std::uint64_t bytes = 0;
  std::uint64_t dedupedBytes = 0;
  std::string warning;
};

/** One audio file that appears in more than one bank of the export set. */
struct SharedAudio {
  std::string name;                // bundle-relative audio path
  std::vector<std::string> slugs;  // banks that contain this content
  std::uint64_t bytes = 0;         // size of one copy
};

/** Cross-bank duplication cost across a selected set (EXP-10, AC-55). */
struct CrossBankDuplication {
  std::vector<SharedAudio> shared;
  int duplicateCopies = 0;          // extra copies beyond the first
  std::uint64_t duplicateBytes = 0; // bytes of those extra copies
};

/**
 * Find identical staged audio across the selected banks. Bundles are
 * self-contained, so this cost is unavoidable; the report names it rather than
 * silently rendering copies.
 */
CrossBankDuplication measureCrossBankDuplication(
    const std::filesystem::path& stagingRoot, const std::vector<std::string>& slugs);

/** Write `sprout-export-report.txt` at the destination root. */
bool writeExportReport(const std::filesystem::path& destinationRoot,
                       const std::vector<BankReport>& banks,
                       const std::vector<std::string>& projectWarnings,
                       const std::string& toolVersion,
                       const CrossBankDuplication& duplication, std::string& reportPath,
                       std::string& error);

}  // namespace sprout::exporting
