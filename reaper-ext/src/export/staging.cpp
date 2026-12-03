#include "export/staging.h"

#include <fstream>

namespace sprout::exporting {

void writeStagingReport(const std::filesystem::path& bankDirectory,
                        const layout::LayoutBank& bank,
                        const std::map<std::string, std::string>& variationAudio) {
  std::ofstream report(bankDirectory / "staging.txt", std::ios::trunc);
  if (!report) return;

  const auto writeVariation = [&report, &variationAudio](const std::string& eventSlug,
                                                         const std::string& layerSlug,
                                                         const std::string& variationSlug) {
    const std::string key = eventSlug + "__" + layerSlug + "__" + variationSlug;
    report << "    variation " << variationSlug;
    const auto entry = variationAudio.find(key);
    if (entry != variationAudio.end()) report << " -> " << entry->second;
    report << "\n";
  };

  report << "Sprout staging\n";
  report << "bank " << bank.slug << "\n";
  for (const auto& event : bank.events) {
    report << "event " << event.slug << "\n";
    for (const auto& layer : event.layers) {
      report << "  layer " << layer.slug << " (" << layer.mode << ")\n";
      for (const auto& variation : layer.variations) {
        writeVariation(event.slug, layer.slug, variation.slug);
      }
    }
    for (const auto& group : event.groups) {
      report << "  group\n";
      for (const auto& layer : group.layers) {
        report << "  layer " << layer.slug << " (" << layer.mode << ")\n";
        for (const auto& variation : layer.variations) {
          writeVariation(event.slug, layer.slug, variation.slug);
        }
      }
    }
  }
}

}  // namespace sprout::exporting
