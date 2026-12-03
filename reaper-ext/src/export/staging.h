#pragma once

#include <filesystem>
#include <map>
#include <string>

#include "layout/layout.h"

namespace sprout::exporting {

/**
 * Write `staging.txt` for a staged bank: a human-readable listing of the bank,
 * its events, layers and variations with their staged audio paths.
 *
 * The text is a pure function of `bank` and `variationAudio`, so two exports of
 * the same bank produce byte-identical files (EXP-8, AC-6). Part of the
 * reproducible bundle, alongside `bank.json` and `audio/`.
 */
void writeStagingReport(const std::filesystem::path& bankDirectory,
                        const layout::LayoutBank& bank,
                        const std::map<std::string, std::string>& variationAudio);

}  // namespace sprout::exporting
