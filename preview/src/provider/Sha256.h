#pragma once

#include <cstddef>
#include <filesystem>
#include <string>

namespace sprout::preview {

/** Lower-case hex SHA-256 of a memory buffer. */
std::string sha256Hex(const void* data, std::size_t size);

/** Lower-case hex SHA-256 of a file. Returns an empty string on error. */
std::string sha256File(const std::filesystem::path& path, std::string& error);

}  // namespace sprout::preview
