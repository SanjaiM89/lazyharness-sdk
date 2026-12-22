#include "util/qr.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <stdexcept>
#include <utility>

namespace lazycode::util::qr {
namespace {

// Error correction codewords per block and block count at level L, versions 1-40.
constexpr std::array<int, 40> eccPerBlock = {
    7,  10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
    28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30,
};
constexpr std::array<int, 40> blocks = {1,  1,  1,  1,  1,  2,  2,  2,  2,  4,  4,  4,  4,  4,  6,  6,  6,  6,  7,  8,
                                        8,  9,  9,  10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25};

using Grid = std::vector<std::vector<bool>>;
using Draw = std::function<void(int, int, bool)>;

bool maskBit(int index, int x, int y) {
  switch (index) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return ((x * y) % 2) + ((x * y) % 3) == 0;
    case 6: return (((x * y) % 2) + ((x * y) % 3)) % 2 == 0;
    default: return (((x + y) % 2) + ((x * y) % 3)) % 2 == 0;
  }
}

std::vector<int> alignmentPositions(int version, int size) {
  if (version == 1) return {};
  const int count = version / 7 + 2;
  const int step = version == 32 ? 26 : static_cast<int>(std::ceil((version * 4.0 + 4) / (count * 2 - 2))) * 2;
  std::vector<int> positions = {6};
  for (int index = 0; index < count - 1; index++) {
    positions.push_back(size - 7 - (count - 2 - index) * step);
  }
  return positions;
}

uint32_t bch(uint32_t data, int degree, uint32_t generator) {
  uint32_t remainder = data;
  for (int index = 0; index < degree; index++) {
    remainder = (remainder << 1) ^ ((remainder >> (degree - 1)) * generator);
  }
  return (data << degree) | remainder;
}

void drawFormat(int mask, int size, const Draw &set) {
  // Level L is 0b01 in the format information.
  const uint32_t bits = bch(static_cast<uint32_t>((1 << 3) | mask), 10, 0x537) ^ 0x5412;
  const auto bit = [bits](int index) { return ((bits >> index) & 1) == 1; };
  for (int index = 0; index <= 5; index++) set(8, index, bit(index));
  set(8, 7, bit(6));
  set(8, 8, bit(7));
  set(7, 8, bit(8));
  for (int index = 9; index < 15; index++) set(14 - index, 8, bit(index));
  for (int index = 0; index < 8; index++) set(size - 1 - index, 8, bit(index));
  for (int index = 8; index < 15; index++) set(8, size - 15 + index, bit(index));
  set(8, size - 8, true);
}

void drawFunctionPatterns(int version, int size, const Draw &set) {
  for (int index = 0; index < size; index++) {
    set(6, index, index % 2 == 0);
    set(index, 6, index % 2 == 0);
  }
  for (const auto &[cx, cy] : std::array<std::pair<int, int>, 3>{{{3, 3}, {size - 4, 3}, {3, size - 4}}}) {
    for (int dy = -4; dy <= 4; dy++) {
      for (int dx = -4; dx <= 4; dx++) {
        const int x = cx + dx;
        const int y = cy + dy;
        const int distance = std::max(std::abs(dx), std::abs(dy));
        if (x >= 0 && x < size && y >= 0 && y < size) set(x, y, distance != 2 && distance != 4);
      }
    }
  }

  const std::vector<int> positions = alignmentPositions(version, size);
  const int last = static_cast<int>(positions.size()) - 1;
  for (int i = 0; i <= last; i++) {
    for (int j = 0; j <= last; j++) {
      if ((i == 0 && j == 0) || (i == 0 && j == last) || (i == last && j == 0)) continue;
      for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
          set(positions[static_cast<size_t>(i)] + dx, positions[static_cast<size_t>(j)] + dy,
              std::max(std::abs(dx), std::abs(dy)) != 1);
        }
      }
    }
  }

  // Reserves the format areas; the real format bits are drawn once the mask is chosen.
  drawFormat(0, size, set);
  if (version < 7) return;
  const uint32_t bits = bch(static_cast<uint32_t>(version), 12, 0x1f25);
  for (int index = 0; index < 18; index++) {
    const int a = size - 11 + (index % 3);
    const int b = index / 3;
    const bool dark = ((bits >> index) & 1) == 1;
    set(a, b, dark);
    set(b, a, dark);
  }
}

int rawModules(int version) {
  const int base = (16 * version + 128) * version + 64;
  if (version < 2) return base;
  const int count = version / 7 + 2;
  return base - ((25 * count - 10) * count - 55) - (version >= 7 ? 36 : 0);
}

int dataCapacity(int version) {
  return rawModules(version) / 8 - eccPerBlock[static_cast<size_t>(version - 1)] * blocks[static_cast<size_t>(version - 1)];
}

std::vector<int> dataCodewords(std::string_view bytes, int version) {
  const int capacity = dataCapacity(version);
  std::vector<int> bits;
  const auto append = [&bits](int value, int length) {
    for (int index = length - 1; index >= 0; index--) bits.push_back((value >> index) & 1);
  };
  append(0b0100, 4);
  append(static_cast<int>(bytes.size()), version < 10 ? 8 : 16);
  for (const char raw : bytes) append(static_cast<unsigned char>(raw), 8);
  append(0, std::min(4, capacity * 8 - static_cast<int>(bits.size())));
  append(0, (8 - (static_cast<int>(bits.size()) % 8)) % 8);
  std::vector<int> data;
  for (size_t index = 0; index < bits.size() / 8; index++) {
    int byte = 0;
    for (size_t offset = index * 8; offset < index * 8 + 8; offset++) byte = (byte << 1) | bits[offset];
    data.push_back(byte);
  }
  const int padding = capacity - static_cast<int>(data.size());
  for (int index = 0; index < padding; index++) data.push_back(index % 2 == 0 ? 0xec : 0x11);
  return data;
}

int multiply(int x, int y) {
  uint32_t z = 0;
  for (int index = 7; index >= 0; index--) {
    z = (z << 1) ^ ((z >> 7) * 0x11d);
    z ^= (static_cast<uint32_t>(y) >> index & 1) * static_cast<uint32_t>(x);
  }
  return static_cast<int>(z);
}

std::vector<int> reedSolomonDivisor(int degree) {
  std::vector<int> result(static_cast<size_t>(degree), 0);
  result[static_cast<size_t>(degree - 1)] = 1;
  int root = 1;
  for (int i = 0; i < degree; i++) {
    for (int j = 0; j < degree; j++) {
      result[static_cast<size_t>(j)] = multiply(result[static_cast<size_t>(j)], root);
      if (j + 1 < degree) result[static_cast<size_t>(j)] ^= result[static_cast<size_t>(j + 1)];
    }
    root = multiply(root, 2);
  }
  return result;
}

std::vector<int> reedSolomonRemainder(const std::vector<int> &data, const std::vector<int> &divisor) {
  std::vector<int> remainder(divisor.size(), 0);
  for (const int byte : data) {
    const int factor = byte ^ remainder[0];
    std::vector<int> next(remainder.begin() + 1, remainder.end());
    next.push_back(0);
    for (size_t index = 0; index < next.size(); index++) next[index] ^= multiply(divisor[index], factor);
    remainder = std::move(next);
  }
  return remainder;
}

std::vector<int> addErrorCorrection(const std::vector<int>& data, int version) {
  const int blockCount = blocks[static_cast<size_t>(version - 1)];
  const int ecc = eccPerBlock[static_cast<size_t>(version - 1)];
  const int raw = rawModules(version) / 8;
  // The first `short` blocks hold one data codeword fewer than the rest.
  const int shortBlocks = blockCount - (raw % blockCount);
  const int shortLength = raw / blockCount - ecc;
  const std::vector<int> divisor = reedSolomonDivisor(ecc);
  std::vector<std::vector<int>> split;
  for (int index = 0; index < blockCount; index++) {
    const int start = index * shortLength + std::max(0, index - shortBlocks);
    const int length = shortLength + (index < shortBlocks ? 0 : 1);
    split.emplace_back(data.begin() + start, data.begin() + start + length);
  }
  const auto interleave = [](const std::vector<std::vector<int>> &rows, int length) {
    std::vector<int> out;
    for (int index = 0; index < length; index++) {
      for (const auto &row : rows) {
        if (index < static_cast<int>(row.size())) out.push_back(row[static_cast<size_t>(index)]);
      }
    }
    return out;
  };
  std::vector<std::vector<int>> eccBlocks;
  eccBlocks.reserve(split.size());
  for (const auto &block : split) eccBlocks.push_back(reedSolomonRemainder(block, divisor));
  std::vector<int> result = interleave(split, shortLength + 1);

  const std::vector<int> parity = interleave(eccBlocks, ecc);
  result.insert(result.end(), parity.begin(), parity.end());
  return result;
}

void drawCodewords(Grid &modules, const Grid &reserved, const std::vector<int> &codewords) {
  const int size = static_cast<int>(modules.size());
  size_t index = 0;
  for (int right = size - 1; right >= 1; right -= 2) {
    // The vertical timing pattern takes column 6, so the column pair shifts left past it.
    if (right == 6) right = 5;
    for (int vertical = 0; vertical < size; vertical++) {
      for (int j = 0; j < 2; j++) {
        const int x = right - j;
        const int y = ((right + 1) & 2) == 0 ? size - 1 - vertical : vertical;
        if (reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] || index >= codewords.size() * 8) continue;
        modules[static_cast<size_t>(y)][static_cast<size_t>(x)] =
            ((static_cast<uint32_t>(codewords[index >> 3]) >> (7 - (index & 7))) & 1) == 1;
        index++;
      }
    }
  }
}

int linePenalty(const std::vector<bool> &line) {
  const int size = static_cast<int>(line.size());
  std::array<int, 7> history{0, 0, 0, 0, 0, 0, 0};
  const auto push = [&history, size](int length) {
    const int first = history[0];
    for (int index = 6; index > 0; index--) history[static_cast<size_t>(index)] = history[static_cast<size_t>(index - 1)];
    history[0] = first == 0 ? length + size : length;
  };
  const auto finders = [&history]() {
    const int n = history[1];
    const bool core = n > 0 && history[2] == n && history[3] == n * 3 && history[4] == n && history[5] == n;
    return (core && history[0] >= n * 4 && history[6] >= n ? 1 : 0) +
           (core && history[6] >= n * 4 && history[0] >= n ? 1 : 0);
  };
  int result = 0;
  bool color = false;
  int run = 0;
  for (const bool dark : line) {
    if (dark == color) {
      run++;
      if (run == 5) result += 3;
      if (run > 5) result++;
      continue;
    }
    push(run);
    if (!color) result += finders() * 40;
    color = dark;
    run = 1;
  }
  if (color) {
    push(run);
    run = 0;
  }
  push(run + size);
  return result + finders() * 40;
}

int penalty(const Grid &modules) {
  const int size = static_cast<int>(modules.size());
  int lines = 0;
  for (const auto &row : modules) lines += linePenalty(row);
  for (int x = 0; x < size; x++) {
    std::vector<bool> column;
    column.reserve(modules.size());
    for (const auto &row : modules) column.push_back(row[static_cast<size_t>(x)]);
    lines += linePenalty(column);
  }
  // Each 2x2 block of one colour, found from its bottom-right module.
  int boxes = 0;
  for (size_t y = 0; y + 1 < modules.size(); y++) {
    for (size_t x = 0; x + 1 < modules[y].size(); x++) {
      const bool dark = modules[y + 1][x + 1];
      if (dark == modules[y + 1][x] && dark == modules[y][x] && dark == modules[y][x + 1]) boxes++;
    }
  }
  int dark = 0;
  for (const auto &row : modules) dark += static_cast<int>(std::count(row.begin(), row.end(), true));
  const int total = size * size;
  return lines + boxes * 3 +
         static_cast<int>(std::ceil(std::abs(dark * 20.0 - total * 10.0) / total) - 1) * 10;
}

Grid addBorder(const Grid &modules, int border) {
  const int width = static_cast<int>(modules.size()) + border * 2;
  Grid result;
  for (int row = 0; row < border; row++) result.emplace_back(static_cast<size_t>(width), false);
  for (const auto &source : modules) {
    std::vector<bool> row;
    row.reserve(static_cast<size_t>(width));
    for (int index = 0; index < border; index++) row.push_back(false);
    row.insert(row.end(), source.begin(), source.end());
    for (int index = 0; index < border; index++) row.push_back(false);
    result.push_back(std::move(row));
  }
  for (int row = 0; row < border; row++) result.emplace_back(static_cast<size_t>(width), false);
  return result;
}

std::string escapeAttribute(std::string value) {
  const auto replaceAll = [](std::string &text, const std::string &from, const std::string &to) {
    size_t position = 0;
    while ((position = text.find(from, position)) != std::string::npos) {
      text.replace(position, from.size(), to);
      position += to.size();
    }
  };
  replaceAll(value, "&", "&amp;");
  replaceAll(value, "\"", "&quot;");
  replaceAll(value, "<", "&lt;");
  replaceAll(value, ">", "&gt;");
  return value;
}

}  // namespace

Modules encode(std::string_view text) {
  const size_t byteCount = text.size();
  int version = 0;
  for (int candidate = 1; candidate <= 40; candidate++) {
    if (4 + (candidate < 10 ? 8 : 16) + static_cast<int>(byteCount) * 8 <= dataCapacity(candidate) * 8) {
      version = candidate;
      break;
    }
  }
  if (version == 0) throw std::range_error("Text is too long for a QR Code: " + std::to_string(byteCount) + " bytes");

  const int size = version * 4 + 17;
  Grid modules(static_cast<size_t>(size), std::vector<bool>(static_cast<size_t>(size), false));
  Grid reserved(static_cast<size_t>(size), std::vector<bool>(static_cast<size_t>(size), false));
  drawFunctionPatterns(version, size, [&modules, &reserved](int x, int y, bool dark) {
    modules[static_cast<size_t>(y)][static_cast<size_t>(x)] = dark;
    reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] = true;
  });
  drawCodewords(modules, reserved, addErrorCorrection(dataCodewords(text, version), version));

  std::vector<Grid> candidates;
  candidates.reserve(8);
  for (int index = 0; index < 8; index++) {
    Grid masked = modules;
    for (int y = 0; y < size; y++) {
      for (int x = 0; x < size; x++) {
        masked[static_cast<size_t>(y)][static_cast<size_t>(x)] =
            masked[static_cast<size_t>(y)][static_cast<size_t>(x)] !=
            (!reserved[static_cast<size_t>(y)][static_cast<size_t>(x)] && maskBit(index, x, y));
      }
    }
    drawFormat(index, size, [&masked](int x, int y, bool dark) { masked[static_cast<size_t>(y)][static_cast<size_t>(x)] = dark; });
    candidates.push_back(std::move(masked));
  }
  int best = 0;
  int bestScore = penalty(candidates[0]);
  for (int index = 1; index < 8; index++) {
    const int score = penalty(candidates[static_cast<size_t>(index)]);
    if (score < bestScore) {
      bestScore = score;
      best = index;
    }
  }
  return candidates[static_cast<size_t>(best)];
}

std::string renderSVG(std::string_view text, const SvgOptions &options) {
  const Grid modules = addBorder(encode(text), options.border);
  const int width = static_cast<int>(modules.size()) * 10;
  std::string path;
  for (size_t y = 0; y < modules.size(); y++) {
    for (size_t x = 0; x < modules[y].size(); x++) {
      if (!modules[y][x]) continue;
      path += "M" + std::to_string(x * 10) + "," + std::to_string(y * 10) + "h10v10h-10z";
    }
  }
  return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 " + std::to_string(width) + " " +
         std::to_string(width) + "\">" + "<rect fill=\"" + escapeAttribute(options.whiteColor) + "\" width=\"" +
         std::to_string(width) + "\" height=\"" + std::to_string(width) + "\"/>" + "<path fill=\"" +
         escapeAttribute(options.blackColor) + "\" d=\"" + path + "\"/></svg>";
}

std::string renderUnicodeCompact(std::string_view text, const UnicodeOptions &options) {
  const Grid modules = addBorder(encode(text), options.border);
  std::string out;
  const int lines = (static_cast<int>(modules.size()) + 1) / 2;
  for (int line = 0; line < lines; line++) {
    if (line > 0) out += "\n";
    const auto &topRow = modules[static_cast<size_t>(line * 2)];
    for (size_t x = 0; x < topRow.size(); x++) {
      const bool top = topRow[x];
      // The symbol has an odd number of rows, so the last line's missing
      // bottom half shows the terminal background.
      const bool bottom = line * 2 + 1 < static_cast<int>(modules.size()) ? modules[static_cast<size_t>(line * 2 + 1)][x]
                                                                         : true;
      if (top) {
        out += bottom ? " " : "\u2584";
      } else {
        out += bottom ? "\u2580" : "\u2588";
      }
    }
  }
  return out;
}

}  // namespace lazycode::util::qr
