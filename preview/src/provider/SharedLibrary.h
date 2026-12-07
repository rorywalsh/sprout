#pragma once

#include <filesystem>
#include <string>

namespace sprout::preview {

/**
 * Platform dynamic-library handle used by the provider registry. Opening a
 * library is deliberately explicit: scanning a provider directory must never
 * execute provider code (PRV-3, EXP-33).
 */
class SharedLibrary {
 public:
  SharedLibrary() = default;
  ~SharedLibrary();

  SharedLibrary(const SharedLibrary&) = delete;
  SharedLibrary& operator=(const SharedLibrary&) = delete;
  SharedLibrary(SharedLibrary&& other) noexcept;
  SharedLibrary& operator=(SharedLibrary&& other) noexcept;

  bool open(const std::filesystem::path& path, std::string& error);
  void close();
  bool isOpen() const { return handle_ != nullptr; }

  void* symbol(const char* name) const;

 private:
  void* handle_ = nullptr;
};

}  // namespace sprout::preview
