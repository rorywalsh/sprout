#include "provider/Sha256.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <vector>

namespace sprout::preview {
namespace {

constexpr std::array<uint32_t, 64> kRoundConstants = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu,
    0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u,
    0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u,
    0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u,
    0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u,
    0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u, 0x1e376c08u,
    0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu,
    0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

inline uint32_t rotateRight(uint32_t value, uint32_t bits) {
  return (value >> bits) | (value << (32u - bits));
}

void transform(std::array<uint32_t, 8>& state, const uint8_t block[64]) {
  std::array<uint32_t, 64> schedule{};
  for (std::size_t index = 0; index < 16; index += 1) {
    const std::size_t offset = index * 4;
    schedule[index] = (static_cast<uint32_t>(block[offset]) << 24u) |
                      (static_cast<uint32_t>(block[offset + 1]) << 16u) |
                      (static_cast<uint32_t>(block[offset + 2]) << 8u) |
                      static_cast<uint32_t>(block[offset + 3]);
  }
  for (std::size_t index = 16; index < 64; index += 1) {
    const uint32_t s0 = rotateRight(schedule[index - 15], 7) ^
                        rotateRight(schedule[index - 15], 18) ^
                        (schedule[index - 15] >> 3u);
    const uint32_t s1 = rotateRight(schedule[index - 2], 17) ^
                        rotateRight(schedule[index - 2], 19) ^
                        (schedule[index - 2] >> 10u);
    schedule[index] =
        schedule[index - 16] + s0 + schedule[index - 7] + s1;
  }

  uint32_t a = state[0];
  uint32_t b = state[1];
  uint32_t c = state[2];
  uint32_t d = state[3];
  uint32_t e = state[4];
  uint32_t f = state[5];
  uint32_t g = state[6];
  uint32_t h = state[7];

  for (std::size_t index = 0; index < 64; index += 1) {
    const uint32_t sum1 =
        rotateRight(e, 6) ^ rotateRight(e, 11) ^ rotateRight(e, 25);
    const uint32_t choose = (e & f) ^ (~e & g);
    const uint32_t temp1 =
        h + sum1 + choose + kRoundConstants[index] + schedule[index];
    const uint32_t sum0 =
        rotateRight(a, 2) ^ rotateRight(a, 13) ^ rotateRight(a, 22);
    const uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
    const uint32_t temp2 = sum0 + majority;
    h = g;
    g = f;
    f = e;
    e = d + temp1;
    d = c;
    c = b;
    b = a;
    a = temp1 + temp2;
  }

  state[0] += a;
  state[1] += b;
  state[2] += c;
  state[3] += d;
  state[4] += e;
  state[5] += f;
  state[6] += g;
  state[7] += h;
}

}  // namespace

std::string sha256Hex(const void* data, std::size_t size) {
  std::array<uint32_t, 8> state = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u,
                                   0xa54ff53au, 0x510e527fu, 0x9b05688cu,
                                   0x1f83d9abu, 0x5be0cd19u};

  const auto* bytes = static_cast<const uint8_t*>(data);
  std::size_t offset = 0;
  while (size - offset >= 64) {
    transform(state, bytes + offset);
    offset += 64;
  }

  std::array<uint8_t, 128> tail{};
  const std::size_t remaining = size - offset;
  if (remaining > 0) std::memcpy(tail.data(), bytes + offset, remaining);
  tail[remaining] = 0x80;

  const std::size_t tailLength = remaining < 56 ? 64 : 128;
  const uint64_t bitLength = static_cast<uint64_t>(size) * 8u;
  for (std::size_t index = 0; index < 8; index += 1) {
    tail[tailLength - 1 - index] =
        static_cast<uint8_t>(bitLength >> (8u * index));
  }

  transform(state, tail.data());
  if (tailLength == 128) transform(state, tail.data() + 64);

  std::ostringstream output;
  output << std::hex << std::setfill('0');
  for (uint32_t word : state) output << std::setw(8) << word;
  return output.str();
}

std::string sha256File(const std::filesystem::path& path, std::string& error) {
  error.clear();
  std::ifstream stream(path, std::ios::binary);
  if (!stream) {
    error = "could not open " + path.string();
    return {};
  }
  const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(stream)),
                                   std::istreambuf_iterator<char>());
  if (stream.bad()) {
    error = "could not read " + path.string();
    return {};
  }
  return sha256Hex(bytes.data(), bytes.size());
}

}  // namespace sprout::preview
