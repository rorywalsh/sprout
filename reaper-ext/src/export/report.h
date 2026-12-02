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

/** Write `sprout-export-report.txt` at the destination root. */
bool writeExportReport(const std::filesystem::path& destinationRoot,
                       const std::vector<BankReport>& banks,
                       const std::vector<std::string>& projectWarnings,
                       const std::string& toolVersion, std::string& reportPath,
                       std::string& error);

}  // namespace sprout::exporting
