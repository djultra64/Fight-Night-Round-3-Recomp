// Work by djultra64. Use the same hash and JSON libraries as the pinned SDK.
#include "common.h"

#include <fstream>
#include <limits>

#include "sha256.h"

namespace fnr3::launcher {
std::string path_utf8(const fs::path& path) {
  const auto encoded = path.u8string();
  return {encoded.begin(), encoded.end()};
}

fs::path path_from_utf8(std::string_view text) {
  return fs::path(std::u8string(text.begin(), text.end()));
}

Bytes read_bytes(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary | std::ios::ate);
  const auto length = stream.tellg();
  if (length < 0 || length > std::numeric_limits<std::streamsize>::max()) {
    throw std::runtime_error("Unable to read " + path_utf8(file));
  }
  Bytes data(static_cast<size_t>(length));
  stream.seekg(0);
  if (!stream || (!data.empty() && !stream.read(reinterpret_cast<char*>(data.data()), length))) {
    throw std::runtime_error("Incomplete read of " + path_utf8(file));
  }
  return data;
}

std::string read_text(const fs::path& file) {
  auto bytes = read_bytes(file);
  return {bytes.begin(), bytes.end()};
}

Json read_json(const fs::path& file) {
  return Json::parse(read_text(file));
}

static void write_data(const fs::path& file, const char* data, size_t count) {
  if (file.has_parent_path()) fs::create_directories(file.parent_path());
  std::ofstream stream(file, std::ios::binary | std::ios::trunc);
  if (count) stream.write(data, static_cast<std::streamsize>(count));
  stream.close();
  if (!stream) throw std::runtime_error("Unable to write " + path_utf8(file));
}

void write_bytes(const fs::path& file, const Bytes& data) {
  write_data(file, reinterpret_cast<const char*>(data.data()), data.size());
}

void write_text(const fs::path& file, std::string_view text) {
  write_data(file, text.data(), text.size());
}

void write_json(const fs::path& file, const Json& data) {
  write_text(file, data.dump(2, ' ', true) + "\n");
}

std::string sha256(const Bytes& data) {
  ::sha256::SHA256 hash;
  if (!data.empty()) hash.add(data.data(), data.size());
  return hash.getHash();
}

std::string sha256_text(std::string_view text) {
  ::sha256::SHA256 hash;
  if (!text.empty()) hash.add(text.data(), text.size());
  return hash.getHash();
}

// Disc images exceed 4 GiB. Always stream them in fixed-size chunks.
std::string sha256_file(const fs::path& file) {
  std::ifstream stream(file, std::ios::binary);
  if (!stream) throw std::runtime_error("Unable to open " + path_utf8(file));
  ::sha256::SHA256 hash;
  Bytes buffer(256 * 1024);
  do {
    stream.read(reinterpret_cast<char*>(buffer.data()), buffer.size());
    if (stream.gcount()) hash.add(buffer.data(), static_cast<size_t>(stream.gcount()));
  } while (stream);
  if (!stream.eof() || stream.bad()) throw std::runtime_error("Unable to hash " + path_utf8(file));
  return hash.getHash();
}
}  // namespace fnr3::launcher
