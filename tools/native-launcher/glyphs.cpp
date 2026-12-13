// Work: djultra64.
#include "common.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string_view>
#include <utility>

namespace fnr3::launcher {
namespace {

constexpr std::size_t kTextureOffset = 0x1000;
constexpr std::size_t kTextureSize = 0x4000;
constexpr std::size_t kArenaSize = 0x5028;
constexpr unsigned kBlockBytes = 16;

struct Slot {
  std::string_view name;
  std::string_view playstation;
  std::string_view switch_label;
  std::string_view switch_source = {};
};

// The resource names x, t, c and s are the original A, B, X and Y icons.
constexpr std::array kSlots{
    Slot{"x", "south", "", "t"}, Slot{"t", "east", "", "x"},
    Slot{"c", "west", "", "s"}, Slot{"s", "north", "", "c"},
    Slot{"l1", "L1", "L"}, Slot{"l2", "L2", "ZL"}, Slot{"l3", "L3", "LS"},
    Slot{"r1", "R1", "R"}, Slot{"r2", "R2", "ZR"}, Slot{"r3", "R3", "RS"},
    Slot{"str", "menu", "+"}, Slot{"up", "", ""}, Slot{"dwn", "", ""},
    Slot{"lft", "", ""}, Slot{"rht", "", ""}, Slot{"back", "back", "-"},
};

struct Platform {
  std::string_view name;
  unsigned scale;
};
constexpr std::array kPlatforms{Platform{"XBOX", 1}, Platform{"XENON", 2}};

constexpr std::array kFamilies{"xbox", "playstation", "switch"};

struct FontGlyph {
  char letter;
  std::string_view pixels;
};
constexpr std::array kFont{
    FontGlyph{'L', "100" "100" "100" "100" "111"},
    FontGlyph{'R', "110" "101" "110" "101" "101"},
    FontGlyph{'Z', "111" "001" "010" "100" "111"},
    FontGlyph{'S', "111" "100" "111" "001" "111"},
    FontGlyph{'1', "010" "110" "010" "010" "111"},
    FontGlyph{'2', "110" "001" "010" "100" "111"},
    FontGlyph{'3', "110" "001" "010" "001" "110"},
    FontGlyph{'+', "000" "010" "111" "010" "000"},
    FontGlyph{'-', "000" "000" "111" "000" "000"},
};

struct Original {
  Bytes bytes;
  std::string hash;
  std::size_t texture = 0;
};

using Originals = std::map<std::string_view, Original>;

std::string_view original_name(const Slot& slot) {
  return slot.name == "back" ? "str" : slot.name;
}

fs::path icon_directory(std::string_view platform) {
  return fs::path("gui") / "cafe" / "artAssets" / platform / "icons";
}

std::string icon_filename(std::string_view name) {
  return std::string(name) + ".big";
}

std::uint32_t read_be32(const std::uint8_t* bytes) {
  return (std::uint32_t(bytes[0]) << 24) | (std::uint32_t(bytes[1]) << 16) |
         (std::uint32_t(bytes[2]) << 8) | std::uint32_t(bytes[3]);
}

std::size_t find_texture(const Bytes& bytes, std::string_view name) {
  constexpr std::array<std::uint8_t, 4> big_magic{'B', 'I', 'G', 'F'};
  constexpr std::array<std::uint8_t, 8> rw4_magic{0x89, 'R', 'W', '4', 'x', 'b', '2', 0};
  if (bytes.size() < 16 || !std::equal(big_magic.begin(), big_magic.end(), bytes.data())) {
    throw WrongInput("Expected BIGF in " + icon_filename(name));
  }

  const auto* end = bytes.data() + bytes.size();
  const auto* entry = bytes.data() + 16;
  const std::string arena = std::string(name) + ".arena";
  const auto count = read_be32(bytes.data() + 8);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (end - entry < 9) {
      throw WrongInput("Truncated BIGF entry in " + icon_filename(name));
    }
    const auto offset = read_be32(entry);
    const auto size = read_be32(entry + 4);
    const auto* start = entry + 8;
    const auto* terminator = std::find(start, end, std::uint8_t{0});
    if (terminator == end ||
        std::any_of(start, terminator, [](std::uint8_t byte) { return byte > 127; })) {
      throw WrongInput("Invalid BIGF entry name in " + icon_filename(name));
    }

    const std::string_view entry_name(reinterpret_cast<const char*>(start),
                                      static_cast<std::size_t>(terminator - start));
    entry = terminator + 1;
    if (entry_name != arena) {
      continue;
    }
    if (size != kArenaSize || offset > bytes.size() || bytes.size() - offset < size ||
        !std::equal(rw4_magic.begin(), rw4_magic.end(), bytes.data() + offset)) {
      throw WrongInput("Unsupported RW4 icon layout in " + icon_filename(name));
    }
    return std::size_t(offset) + kTextureOffset;
  }
  throw WrongInput("Missing arena in " + icon_filename(name));
}

bool label_pixel(std::string_view label, double x, double y) {
  const double half_width = (static_cast<double>(label.size()) * 4 - 1) * 0.75;
  if (x < -half_width || y < -3.75) {
    return false;
  }
  const auto column = static_cast<unsigned>((x + half_width) / 1.5);
  const auto row = static_cast<unsigned>((y + 3.75) / 1.5);
  if (column / 4 >= label.size() || column % 4 == 3 || row >= 5) {
    return false;
  }
  const auto letter = label[column / 4];
  const auto glyph = std::find_if(kFont.begin(), kFont.end(), [letter](const FontGlyph& v) {
    return v.letter == letter;
  });
  if (glyph == kFont.end()) {
    throw std::logic_error("Unknown controller glyph label");
  }
  return glyph->pixels[row * 3 + column % 4] == '1';
}

bool triangle_pixel(double x, double y) {
  struct Point {
    double x;
    double y;
  };
  constexpr std::array vertices{Point{0, -6.5}, Point{-6, 5}, Point{6, 5}};
  for (std::size_t i = 0; i < vertices.size(); ++i) {
    const auto a = vertices[i];
    const auto b = vertices[(i + 1) % vertices.size()];
    const double vx = b.x - a.x;
    const double vy = b.y - a.y;
    const double t = std::clamp(((x - a.x) * vx + (y - a.y) * vy) / (vx * vx + vy * vy),
                                0.0, 1.0);
    if (std::hypot(x - a.x - t * vx, y - a.y - t * vy) < 1) {
      return true;
    }
  }
  return false;
}

bool glyph_alpha(std::string_view glyph, double x, double y) {
  // The first 32x32 texel cell retains the original icon's placement and UVs.
  const double dx = x - 15.5;
  const double dy = y - 15.5;
  const double distance = std::max(std::abs(dx), std::abs(dy));
  if (distance > 8) {
    return false;
  }
  if (glyph == "south") {
    return std::abs(std::abs(dx) - std::abs(dy)) < 1.25 && distance < 5.5;
  }
  if (glyph == "east") {
    const double radius = std::hypot(dx, dy);
    return 4 < radius && radius < 6;
  }
  if (glyph == "west") {
    return 4 < distance && distance < 6;
  }
  if (glyph == "north") {
    return triangle_pixel(dx, dy);
  }
  if (glyph == "back") {
    for (const double side : {-1.0, 1.0}) {
      const double d = std::max(std::abs(dx - 2 * side), std::abs(dy - side));
      if (3 < d && d < 4.3) {
        return true;
      }
    }
    return false;
  }
  if (glyph == "menu") {
    return std::abs(dx) < 6 &&
           (std::abs(dy + 4) < 0.7 || std::abs(dy) < 0.7 || std::abs(dy - 4) < 0.7);
  }
  return label_pixel(glyph, dx, dy);
}

// Xbox 360 tiled address within one 32x32 tile of 16-byte BC2 blocks.
unsigned tiled_offset(unsigned x, unsigned y) {
  const unsigned micro = ((x & 7) + ((y & 6) << 2)) << 4;
  const unsigned offset =
      ((micro & ~15u) << 1) + (micro & 15) + ((y & 8) << 7) + ((y & 1) << 4);
  const unsigned bank = ((((y & 8) >> 2) + (x >> 3)) & 3) << 6;
  return (((offset & ~511u) << 3) + ((offset & 448) << 2) + (offset & 63) +
          ((y & 16) << 7) + bank) >>
         4;
}

std::array<std::uint8_t, kTextureSize> encode_glyph(std::string_view glyph, unsigned scale) {
  std::array<std::uint8_t, kTextureSize> texture{};
  for (std::size_t block = 0; block < texture.size(); block += kBlockBytes) {
    // Constant white BC2 color with explicit 4-bit alpha in the first eight bytes.
    texture[block + 8] = 0xff;
    texture[block + 9] = 0xff;
  }

  // Only texels around the glyph's 7.5 to 23.5 sample bounds can have alpha.
  const auto first_block = 7 * scale / 4;
  const auto end_block = (24 * scale + 3) / 4;
  constexpr std::array samples{0.125, 0.375, 0.625, 0.875};
  for (unsigned by = first_block; by < end_block; ++by) {
    for (unsigned bx = first_block; bx < end_block; ++bx) {
      std::uint64_t bits = 0;
      for (unsigned y = 0; y < 4; ++y) {
        for (unsigned x = 0; x < 4; ++x) {
          unsigned covered = 0;
          for (const double sx : samples) {
            for (const double sy : samples) {
              covered += glyph_alpha(glyph, (bx * 4 + x + sx) / scale,
                                     (by * 4 + y + sy) / scale);
            }
          }
          // The only tie in round(covered * 255 / 16) is 127.5, which rounds to 128.
          const unsigned alpha = (covered * 255 + 8) / 16;
          const unsigned nibble = (alpha + 8) / 17;
          bits |= std::uint64_t(nibble) << (4 * (y * 4 + x));
        }
      }
      const unsigned position = tiled_offset(bx, by) * kBlockBytes;
      for (unsigned byte = 0; byte < 8; ++byte) {
        // RW4 xb2 stores each 16-bit word big-endian.
        texture[position + byte] = static_cast<std::uint8_t>(bits >> (8 * (byte ^ 1)));
      }
    }
  }
  return texture;
}

std::array<Originals, kPlatforms.size()> read_originals(const fs::path& data,
                                                       const fs::path& pins_path) {
  const auto document = read_json(pins_path);
  const auto& pins = document.at("sha256");
  if (!pins.is_object() || pins.size() != kPlatforms.size() * (kSlots.size() - 1)) {
    throw std::runtime_error("Incomplete original glyph hash list");
  }

  std::array<Originals, kPlatforms.size()> all;
  for (std::size_t i = 0; i < kPlatforms.size(); ++i) {
    for (const auto& slot : kSlots) {
      const auto name = original_name(slot);
      if (all[i].contains(name)) {
        continue;
      }
      const auto relative = icon_directory(kPlatforms[i].name) / icon_filename(name);
      const auto expected = pins.find(relative.generic_string());
      if (expected == pins.end() || !expected->is_string()) {
        throw std::runtime_error("Missing original glyph pin for " + relative.generic_string());
      }
      const auto& hash = expected->get_ref<const std::string&>();
      if (hash.size() != 64 || hash.find_first_not_of("0123456789abcdef") != std::string::npos) {
        throw std::runtime_error("Invalid original glyph pin for " + relative.generic_string());
      }
      const auto path = data / relative;
      if (!fs::is_regular_file(path)) {
        throw WrongInput("Original glyph hash mismatch: " + path_utf8(path));
      }
      auto bytes = read_bytes(path);
      if (sha256(bytes) != hash) {
        throw WrongInput("Original glyph hash mismatch: " + path_utf8(path));
      }
      all[i].emplace(name, Original{std::move(bytes), hash});
    }
  }

  // Check the layout of every pinned archive before creating any derivatives.
  for (auto& platform : all) {
    for (auto& [name, original] : platform) {
      original.texture = find_texture(original.bytes, name);
    }
  }
  return all;
}

Bytes build_override(const Originals& originals, std::string_view family, const Slot& slot,
                     unsigned scale) {
  const auto& original = originals.at(original_name(slot));
  auto result = original.bytes;
  auto* texture = result.data() + original.texture;
  std::string_view glyph;
  if (family == "playstation") {
    glyph = slot.playstation;
  } else if (family == "switch") {
    if (!slot.switch_source.empty()) {
      const auto& source = originals.at(slot.switch_source);
      std::copy_n(source.bytes.data() + source.texture, kTextureSize, texture);
    }
    glyph = slot.switch_label;
  } else if (slot.name == "back") {
    glyph = slot.playstation;
  }
  if (!glyph.empty()) {
    const auto generated = encode_glyph(glyph, scale);
    std::copy(generated.begin(), generated.end(), texture);
  }

  auto* texture_end = texture + kTextureSize;
  if (!std::equal(result.data(), texture, original.bytes.data()) ||
      !std::equal(texture_end, result.data() + result.size(),
                  original.bytes.data() + original.texture + kTextureSize)) {
    throw std::logic_error("Glyph override changed original archive metadata");
  }
  return result;
}

}  // namespace

void build_glyphs(const fs::path& data, const fs::path& output, const fs::path& pins) {
  const auto originals = read_originals(data, pins);
  Json files = Json::array();
  for (std::size_t i = 0; i < kPlatforms.size(); ++i) {
    const auto& platform = kPlatforms[i];
    for (const std::string_view family : kFamilies) {
      const auto destination = output / family / icon_directory(platform.name);
      for (const auto& slot : kSlots) {
        const auto filename = icon_filename(slot.name);
        const auto relative = icon_directory(platform.name) / filename;
        const auto result = build_override(originals[i], family, slot, platform.scale);
        write_bytes(destination / filename, result);
        files.push_back({{"family", family},
                         {"path", relative.string()},
                         {"source_sha256", originals[i].at(original_name(slot)).hash},
                         {"output_sha256", sha256(result)}});
      }
    }
  }

  write_json(output / "manifest.json", {{"author", "djultra64"},
                                       {"format", "RW4 xb2 BC2 tiled/16-bit swapped"},
                                       {"files", std::move(files)}});
}

}  // namespace fnr3::launcher
