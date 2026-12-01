#include "capabilities.h"

const char* sproutPlatformName() {
#ifdef _WIN32
  return "Windows";
#elif defined(__APPLE__)
  return "macOS";
#else
  return "unknown";
#endif
}

const char* sproutArchName() {
#if defined(__aarch64__) || defined(_M_ARM64)
  return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
  return "x86_64";
#elif defined(__i386__) || defined(_M_IX86)
  return "x86";
#else
  return "unknown";
#endif
}
