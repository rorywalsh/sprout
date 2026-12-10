#include "sprout_palette.h"

#include <cctype>
#include <fstream>
#include <iterator>
#include <string>

namespace sprout::palette {
namespace {

int hexDigit(char character) {
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  return -1;
}

bool readHex(const std::string& css, const char* token, Rgb& out) {
  const std::string marker(token);
  std::size_t pos = 0;
  while ((pos = css.find(marker, pos)) != std::string::npos) {
    const std::size_t afterToken = pos + marker.size();
    std::size_t cursor = afterToken;
    while (cursor < css.size() &&
           std::isspace(static_cast<unsigned char>(css[cursor]))) {
      cursor += 1;
    }
    if (cursor >= css.size() || css[cursor] != ':') {
      pos = afterToken;
      continue;
    }
    cursor += 1;
    while (cursor < css.size() &&
           std::isspace(static_cast<unsigned char>(css[cursor]))) {
      cursor += 1;
    }
    if (cursor >= css.size() || css[cursor] != '#') {
      pos = afterToken;
      continue;
    }
    if (cursor + 7 > css.size()) return false;
    int values[3] = {0, 0, 0};
    for (int channel = 0; channel < 3; channel += 1) {
      const int high = hexDigit(css[cursor + 1 + channel * 2]);
      const int low = hexDigit(css[cursor + 2 + channel * 2]);
      if (high < 0 || low < 0) return false;
      values[channel] = high * 16 + low;
    }
    out.r = values[0];
    out.g = values[1];
    out.b = values[2];
    return true;
  }
  return false;
}

}  // namespace

TrackColours trackColours() {
  TrackColours colours;
  colours.bank = {kBankR, kBankG, kBankB};
  colours.layer = {kLayerR, kLayerG, kLayerB};
  colours.event = {kEventR, kEventG, kEventB};
  colours.dim = {kDimTrackR, kDimTrackG, kDimTrackB};

  if (kSourceCssPath == nullptr || kSourceCssPath[0] == '\0') return colours;
  std::ifstream stream(kSourceCssPath, std::ios::binary);
  if (!stream) return colours;
  const std::string css((std::istreambuf_iterator<char>(stream)),
                        std::istreambuf_iterator<char>());

  Rgb parsed;
  if (readHex(css, "--bank", parsed)) colours.bank = parsed;
  if (readHex(css, "--layer", parsed)) colours.layer = parsed;
  if (readHex(css, "--event", parsed)) colours.event = parsed;
  if (readHex(css, "--dim-track", parsed)) colours.dim = parsed;
  return colours;
}

}  // namespace sprout::palette
