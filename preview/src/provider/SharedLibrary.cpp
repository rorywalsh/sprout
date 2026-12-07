#include "provider/SharedLibrary.h"

#include <utility>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace sprout::preview {
namespace {

std::string lastLoadError() {
#if defined(_WIN32)
  return "Windows error " + std::to_string(GetLastError());
#else
  const char* message = dlerror();
  return message != nullptr ? message : "unknown dynamic-loader error";
#endif
}

}  // namespace

SharedLibrary::~SharedLibrary() { close(); }

SharedLibrary::SharedLibrary(SharedLibrary&& other) noexcept
    : handle_(std::exchange(other.handle_, nullptr)) {}

SharedLibrary& SharedLibrary::operator=(SharedLibrary&& other) noexcept {
  if (this != &other) {
    close();
    handle_ = std::exchange(other.handle_, nullptr);
  }
  return *this;
}

bool SharedLibrary::open(const std::filesystem::path& path, std::string& error) {
  error.clear();
  close();
#if defined(_WIN32)
  handle_ = static_cast<void*>(LoadLibraryW(path.wstring().c_str()));
#else
  handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
#endif
  if (handle_ == nullptr) {
    error = "could not load " + path.string() + ": " + lastLoadError();
    return false;
  }
  return true;
}

void SharedLibrary::close() {
  if (handle_ == nullptr) return;
#if defined(_WIN32)
  FreeLibrary(static_cast<HMODULE>(handle_));
#else
  dlclose(handle_);
#endif
  handle_ = nullptr;
}

void* SharedLibrary::symbol(const char* name) const {
  if (handle_ == nullptr || name == nullptr) return nullptr;
#if defined(_WIN32)
  return reinterpret_cast<void*>(
      GetProcAddress(static_cast<HMODULE>(handle_), name));
#else
  return dlsym(handle_, name);
#endif
}

}  // namespace sprout::preview
