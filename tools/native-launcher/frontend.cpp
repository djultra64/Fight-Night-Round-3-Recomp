// Native, local-only USA frontend preparation. Work by djultra64.
#include "common.h"
#include "frontend_generated.h"

#include <algorithm>
#include <map>
#include <set>

namespace fnr3::launcher {
namespace {
using namespace frontend;

// Only parse the exact source bytes verified in build_frontend. APT and BIGF
// fields are big endian except the BIGF file size and the localization table.
uint32_t word(const Bytes& bytes, size_t offset, bool little = false) {
  uint32_t value = 0;
  for (size_t i = 0; i < 4; ++i)
    value = (value << 8) | bytes.at(offset + (little ? 3 - i : i));
  return value;
}

void put(Bytes& bytes, size_t offset, size_t value, bool little = false) {
  for (size_t i = 0; i < 4; ++i)
    bytes.at(offset + (little ? i : 3 - i)) = static_cast<uint8_t>(value >> (8 * i));
}

void append_word(Bytes& bytes, size_t value) {
  bytes.resize(bytes.size() + 4);
  put(bytes, bytes.size() - 4, value);
}

std::string_view string_at(const Bytes& bytes, size_t offset) {
  std::string_view tail(reinterpret_cast<const char*>(&bytes.at(offset)), bytes.size() - offset);
  auto end = tail.find('\0');
  if (end == tail.npos) throw std::runtime_error("Missing frontend string terminator");
  return tail.substr(0, end);
}

size_t align(size_t n, size_t boundary = 4) {
  return (n + boundary - 1) & ~(boundary - 1);
}

// Walk original Xbox APT instructions, including nested function bodies.
// Branch offsets wrap modulo 2^32. An insertion at a branch destination
// precedes that destination, but a function ending there keeps its size.
void relocate(Bytes& apt, const Movie& movie, size_t start, size_t end, size_t clone) {
  auto relocated = [&](size_t position) {
    size_t result = position + clone - start;
    for (const auto& insert : movie.inserts)
      if (insert.position <= position) result += insert.code.size();
    return result;
  };
  size_t p = start;
  while (p < end) {
    auto op = apt.at(p++);
    if (op == 0x8e || op == 0x9b) {
      size_t field = align(p) + (op == 0x8e ? 16 : 12);
      p = field + 12;
      size_t length = word(apt, field);
      size_t extra = 0;
      for (const auto& insert : movie.inserts)
        if (p <= insert.position && insert.position < p + length) extra += insert.code.size();
      put(apt, relocated(field), length + extra);
    } else if (op == 0x99 || op == 0x9d || op == 0xb8) {
      size_t field = align(p);
      p = field + 4;
      uint32_t target = static_cast<uint32_t>(p) + word(apt, field);
      put(apt, relocated(field), relocated(target) - (relocated(field) + 4));
    } else if (op == 0x88 || op == 0x96 || op == 0x83) {
      p = align(p) + 8;
    } else if (op == 0x81 || op == 0x87 || op == 0x8b || op == 0x8c ||
               op == 0xa1 || (op >= 0xa4 && op <= 0xa7)) {
      p = align(p) + 4;
    } else if (op == 0xa3 || op == 0xb6) {
      p += 2;
    } else if (op == 0xb4 || op == 0xb7) {
      p += 4;
    } else if (op == 0x8d || op == 0x9a || op == 0x9f || op == 0xa2 ||
               (op >= 0xae && op <= 0xb3) || op == 0xb5 || op == 0xb9) {
      ++p;
    } else if (op > 0x77) {
      throw std::runtime_error("Unsupported frontend action");
    }
  }
  if (p != end) throw std::runtime_error("Invalid frontend action boundary");
}

void patch_movie(Bytes& apt, const Movie& movie, size_t root, size_t end, std::string_view marker) {
  if (apt.size() != movie.size) throw std::runtime_error("Unexpected frontend movie size");
  const size_t start = word(apt, root);
  apt.insert(apt.end(), movie.prefix.begin(), movie.prefix.end());
  const size_t clone = apt.size();
  // The game's loader rewrites register slots destructively. Copy a fresh
  // index from the local movie for every new push, including repeated ones.
  if (&movie == &mainmenu) {
    put(apt, clone - 4, word(apt, 0xed6c));
  } else if (&movie == &options) {
    auto reg8 = word(apt, word(apt, align(0xedd6 + 1) + 4));
    for (size_t p = clone - 40; p < clone - 8; p += 4) put(apt, p, reg8);
    for (size_t p = clone - 8; p < clone; p += 4) put(apt, p, word(apt, 0x15944));
  }

  size_t cursor = start;
  size_t last_insert = 0;
  auto copy_until = [&](size_t next) {
    if (next < cursor || next > movie.size) throw std::runtime_error("Invalid movie range");
    size_t dest = apt.size();
    apt.resize(dest + next - cursor);
    std::copy(apt.begin() + cursor, apt.begin() + next, apt.begin() + dest);
    cursor = next;
  };
  for (const auto& insert : movie.inserts) {
    copy_until(insert.position);
    last_insert = apt.size();
    apt.insert(apt.end(), insert.code.begin(), insert.code.end());
  }
  copy_until(end);
  relocate(apt, movie, start, end, clone);
  put(apt, root, clone);

  const size_t length = apt.size() - clone;
  apt.insert(apt.end(), marker.begin(), marker.end());
  apt.push_back(0);
  append_word(apt, clone);
  append_word(apt, length);
  if (&movie != &options) append_word(apt, last_insert);
  if (&movie == &mainmenu) append_word(apt, movie.inserts.front().code.size());
}

void add_quit(Bytes& constants) {
  auto extend = [&](size_t index, std::string_view suffix) {
    size_t field = word(constants, 28) + index * 8 + 4;
    std::string text(string_at(constants, word(constants, field)));
    text.append(suffix);
    constants.resize(align(constants.size()));
    put(constants, field, constants.size());
    constants.insert(constants.end(), text.begin(), text.end());
    constants.push_back(0);
  };
  extend(278, ",QUIT GAME");
  extend(282, ",QUIT");
}

// Append changed entries in BIGF directory order, leaving every unrelated
// payload at its original offset. The final hash also pins the padding.
Json patch_archive(Bytes& archive, const std::string& stem) {
  size_t toc = 16;
  auto count = word(archive, 8);
  Json changed = Json::array();
  for (uint32_t i = 0; i < count; ++i) {
    const auto field = toc;
    std::string name(string_at(archive, toc + 8));
    toc += 9 + name.size();
    if (name != stem + ".apt" && name != "mainmenu.const") continue;
    size_t offset = word(archive, field);
    size_t size = word(archive, field + 4);
    if (offset > archive.size() || size > archive.size() - offset)
      throw std::runtime_error("Invalid frontend archive entry");
    Bytes payload(archive.begin() + offset, archive.begin() + offset + size);
    if (name == "mainmenu.const") add_quit(payload);
    else if (name == "mainmenu.apt")
      patch_movie(payload, mainmenu, 0x4320, 0xdf4c, "FNR3_PORT_MAIN_MENU_V1");
    else if (name == "options.apt")
      patch_movie(payload, options, 0x3ca4, 0x1453d, "FNR3_PORT_OPTIONS_V1");
    else  // The unique init action for CAC sprite 156 in the pinned movie.
      patch_movie(payload, cac, 0x3b40, 0x12e0f, "FNR3_PORT_CAC_SAVE_V1");
    archive.resize(align(archive.size(), 64));
    put(archive, field, archive.size());
    put(archive, field + 4, payload.size());
    archive.insert(archive.end(), payload.begin(), payload.end());
    changed.push_back(name);
  }
  put(archive, 4, archive.size(), true);
  std::sort(changed.begin(), changed.end());
  return changed;
}

Json patch_localization(Bytes& loc) {
  constexpr size_t base = 0x7c;
  auto replace = [&](size_t index, std::string operation) {
    size_t start = base + word(loc, 0x8c + index * 4, true);
    size_t end = base + word(loc, 0x90 + index * 4, true);
    std::string text = operation + " %1. Please don't close the game.";
    if (start + (text.size() + 1) * 2 > end || end > loc.size())
      throw std::runtime_error("Invalid localization slot");
    std::fill(loc.begin() + start, loc.begin() + end, uint8_t{0});
    for (size_t i = 0; i < text.size(); ++i) loc[start + 2 * i] = static_cast<uint8_t>(text[i]);
  };
  replace(9, "Loading");
  replace(14, "Saving");
  replace(18, "Deleting");
  return {"10", "15", "19"};
}

// VFS aliases cover whole directories. Check even the files that are copied
// through unchanged, and reject additions before writing to staging.
void check_inventory(const fs::path& data) {
  std::map<fs::path, std::set<fs::path>> expected;
  for (const auto& source : inputs) {
    fs::path path = data / fs::path(source.path).lexically_relative("assets");
    expected[path.parent_path()].insert(path.filename());
  }
  for (const auto& [directory, names] : expected) {
    std::set<fs::path> found;
    if (fs::is_directory(directory)) {
      for (const auto& entry : fs::directory_iterator(directory)) {
        if (!entry.is_regular_file())
          throw WrongInput("Unexpected frontend entry " + path_utf8(entry.path()));
        found.insert(entry.path().filename());
      }
    }
    if (found != names) throw WrongInput("Unsupported frontend inventory in " + path_utf8(directory));
  }
}
}  // namespace

void build_frontend(const fs::path& data, const fs::path& output) {
  if (fs::exists(output) && !fs::is_empty(output))
    throw std::runtime_error("Frontend staging directory must be empty");
  check_inventory(data);
  std::vector<Bytes> files;
  for (const auto& source : frontend::inputs) {
    fs::path path = data / fs::path(source.path).lexically_relative("assets");
    if (fs::file_size(path) > 4 * 1024 * 1024)
      throw WrongInput("Unsupported frontend size for " + path_utf8(path));
    auto& bytes = files.emplace_back(read_bytes(path));
    if (sha256(bytes) != source.source_hash)
      throw WrongInput("Unsupported frontend SHA256 for " + path_utf8(path));
  }

  Json manifest = {{"schema_version", 1}, {"author", "djultra64"},
                   {"required_host_callbacks", frontend::callbacks},
                   {"overrides", Json::array()}, {"preserved_siblings", Json::array()}};
  for (size_t i = 0; i < files.size(); ++i) {
    const auto& source = frontend::inputs[i];
    auto& bytes = files[i];
    const fs::path name(source.path);
    bool preserve = std::string_view(source.source_hash) == source.output_hash;
    Json changed = Json::array();
    if (!preserve) {
      changed = name.extension() == ".loc" ? patch_localization(bytes)
                                          : patch_archive(bytes, name.stem().string());
      if (sha256(bytes) != source.output_hash)
        throw std::runtime_error("Unexpected frontend output for " + path_utf8(name));
    }
    manifest[preserve ? "preserved_siblings" : "overrides"].push_back(
        {{"source", source.path}, {"source_sha256", source.source_hash},
         {"override", source.path}, {"override_sha256", source.output_hash},
         {"changed_entries", changed}});
  }
  for (size_t i = 0; i < files.size(); ++i)
    write_bytes(output / frontend::inputs[i].path, files[i]);
  write_json(output / "manifest.json", manifest);
}
}  // namespace fnr3::launcher
