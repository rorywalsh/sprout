#include "export/report.h"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

#include "export/wav.h"

namespace sprout::exporting {
namespace {

std::string formatBytes(std::uint64_t bytes) {
  std::ostringstream out;
  if (bytes < 1024) {
    out << bytes << " B";
  } else if (bytes < 1024ULL * 1024ULL) {
    out << std::fixed << std::setprecision(1)
        << (static_cast<double>(bytes) / 1024.0) << " KB";
  } else {
    out << std::fixed << std::setprecision(1)
        << (static_cast<double>(bytes) / (1024.0 * 1024.0)) << " MB";
  }
  return out.str();
}

std::string timestamp() {
  const auto now = std::chrono::system_clock::now();
  const std::time_t time = std::chrono::system_clock::to_time_t(now);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &time);
#else
  localtime_r(&time, &local);
#endif
  std::ostringstream out;
  out << std::put_time(&local, "%Y-%m-%d %H:%M:%S");
  return out.str();
}

void writeBank(std::ostream& out, const BankReport& bank) {
  out << "\nBank \"" << bank.slug << "\" - " << bank.name << "\n";
  out << "  events: " << bank.events << " (action " << bank.actionEvents
      << ", timeline " << bank.timelineEvents << ")\n";
  out << "  layers: " << bank.layers << "\n";
  out << "  variations: " << bank.variations << "\n";
  out << "  segments: " << bank.segments << "\n";
  out << "  voice budget: " << bank.voiceBudget << "\n";
  out << "  size: " << formatBytes(bank.bytes) << " (" << bank.bytes << " bytes)\n";
  out << "  duplicate savings: " << bank.dedupedFiles << " file(s), "
      << formatBytes(bank.dedupedBytes) << "\n";
  out << "  FX baked: " << bank.fxBaked << " variation(s)\n";
  if (!bank.warning.empty()) out << "  warning: " << bank.warning << "\n";
}

}  // namespace

CrossBankDuplication measureCrossBankDuplication(
    const std::filesystem::path& stagingRoot, const std::vector<std::string>& slugs) {
  CrossBankDuplication result;

  struct Bucket {
    std::uint64_t bytes = 0;
    std::string name;
    std::vector<std::string> slugs;
  };
  std::map<std::string, Bucket> byHash;  // ordered by hash for deterministic output

  for (const std::string& slug : slugs) {
    const std::filesystem::path audio = stagingRoot / slug / "audio";
    std::error_code code;
    for (const auto& entry : std::filesystem::directory_iterator(audio, code)) {
      if (code) break;
      if (!entry.is_regular_file()) continue;
      if (entry.path().extension() != ".wav") continue;
      const std::string hash = hashFile(entry.path().string());
      if (hash.empty()) continue;

      Bucket& bucket = byHash[hash];
      if (bucket.name.empty()) {
        bucket.name = "audio/" + entry.path().filename().string();
      }
      bucket.bytes = std::filesystem::file_size(entry.path(), code);
      bucket.slugs.push_back(slug);
    }
  }

  for (const auto& entry : byHash) {
    const Bucket& bucket = entry.second;
    std::set<std::string> distinct(bucket.slugs.begin(), bucket.slugs.end());
    if (distinct.size() < 2) continue;

    SharedAudio shared;
    shared.name = bucket.name;
    shared.slugs.assign(distinct.begin(), distinct.end());
    shared.bytes = bucket.bytes;
    result.shared.push_back(shared);

    const std::uint64_t copies = static_cast<std::uint64_t>(bucket.slugs.size());
    result.duplicateCopies += static_cast<int>(copies - 1);
    result.duplicateBytes += bucket.bytes * (copies - 1);
  }

  return result;
}

bool writeExportReport(const std::filesystem::path& destinationRoot,
                       const std::vector<BankReport>& banks,
                       const std::vector<std::string>& projectWarnings,
                       const std::string& toolVersion,
                       const CrossBankDuplication& duplication, std::string& reportPath,
                       std::string& error) {
  error.clear();
  reportPath.clear();

  std::error_code code;
  std::filesystem::create_directories(destinationRoot, code);
  if (code) {
    error = "could not create " + destinationRoot.string() + ": " + code.message();
    return false;
  }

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

  for (const auto& bank : banks) {
    events += bank.events;
    actionEvents += bank.actionEvents;
    timelineEvents += bank.timelineEvents;
    layers += bank.layers;
    variations += bank.variations;
    segments += bank.segments;
    voiceBudget += bank.voiceBudget;
    fxBaked += bank.fxBaked;
    dedupedFiles += bank.dedupedFiles;
    bytes += bank.bytes;
    dedupedBytes += bank.dedupedBytes;
  }

  const std::filesystem::path path = destinationRoot / "sprout-export-report.txt";
  std::ofstream out(path, std::ios::trunc);
  if (!out) {
    error = "could not write " + path.string();
    return false;
  }

  out << "Sprout export report\n";
  out << "Tool: " << toolVersion << "\n";
  out << "Exported: " << timestamp() << "\n";
  out << "Destination: " << destinationRoot.string() << "\n";
  out << "Format: WAV, 48 kHz, 24-bit PCM\n";
  out << "Banks: " << banks.size() << "\n";
  out << "\nSet totals\n";
  out << "  events: " << events << " (action " << actionEvents << ", timeline "
      << timelineEvents << ")\n";
  out << "  layers: " << layers << "\n";
  out << "  variations: " << variations << "\n";
  out << "  segments: " << segments << "\n";
  out << "  voice budget: " << voiceBudget << "\n";
  out << "  size: " << formatBytes(bytes) << " (" << bytes << " bytes)\n";
  out << "  duplicate savings: " << dedupedFiles << " file(s), "
      << formatBytes(dedupedBytes) << "\n";
  out << "  FX baked: " << fxBaked << " variation(s)\n";
  out << "  cross-bank duplication: " << duplication.duplicateCopies
      << " extra copy/copies, " << formatBytes(duplication.duplicateBytes) << "\n";

  for (const auto& bank : banks) writeBank(out, bank);

  if (!duplication.shared.empty()) {
    out << "\nCross-bank shared audio\n";
    for (const auto& shared : duplication.shared) {
      out << "  - " << shared.name << " (" << formatBytes(shared.bytes) << "): ";
      for (std::size_t index = 0; index < shared.slugs.size(); index += 1) {
        if (index > 0) out << ", ";
        out << shared.slugs[index];
      }
      out << "\n";
    }
  }

  if (!projectWarnings.empty()) {
    out << "\nProject warnings\n";
    for (const auto& warning : projectWarnings) out << "  - " << warning << "\n";
  }

  if (!out) {
    error = "failed while writing " + path.string();
    return false;
  }

  reportPath = path.string();
  return true;
}

}  // namespace sprout::exporting
