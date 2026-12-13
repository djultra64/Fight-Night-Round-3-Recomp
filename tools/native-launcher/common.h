// Shared operations for local, offline setup. Work by djultra64.
#pragma once

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace fnr3::launcher {
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using Json = nlohmann::ordered_json;

struct WrongInput : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string path_utf8(const fs::path& path);
fs::path path_from_utf8(std::string_view value);
Bytes read_bytes(const fs::path& file);
std::string read_text(const fs::path& file);
Json read_json(const fs::path& file);
void write_bytes(const fs::path& file, const Bytes& data);
void write_text(const fs::path& file, std::string_view text);
void write_json(const fs::path& file, const Json& data);
std::string sha256(const Bytes& data);
std::string sha256_text(std::string_view text);
std::string sha256_file(const fs::path& file);

void build_frontend(const fs::path& data, const fs::path& output);
void build_glyphs(const fs::path& data, const fs::path& output, const fs::path& pins);
}  // namespace fnr3::launcher
