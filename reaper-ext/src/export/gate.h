#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace sprout::exporting {

/**
 * Validate one staged bank: `bank.json` parses, has at least one event, and
 * every staged WAV is 48 kHz 24-bit PCM. On success `bankId` holds the parsed
 * bank id so the set check can enforce cross-bank uniqueness (EXP-26).
 */
bool validateStagedBank(const std::filesystem::path& stagingRoot, const std::string& slug,
                        std::string& bankId, std::string& error);

/**
 * Validate a whole staged export set before publishing (EXP-29, AC-52): every
 * bank passes `validateStagedBank`, bank slugs are case-insensitively unique
 * and bank ids are unique across the set. A failure names the bank and leaves
 * the destination untouched because publishing never starts.
 */
bool validateStagedSet(const std::filesystem::path& stagingRoot,
                       const std::vector<std::string>& slugs, std::string& error);

}  // namespace sprout::exporting
