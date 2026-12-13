// Generate overrides locally from the player's verified game. Work by djultra64.
#include "storage.h"
#include "platform.h"

#include <iostream>
#include <set>

namespace fnr3::launcher {
namespace {

// A manifest is complete only if every generated payload still exists.
// Re-check contents during explicit Easy Setup. Avoid a full asset hash on Play.
bool complete(const fs::path& base, bool glyphs, bool verify) {
  const auto manifest = base / "manifest.json";
  if (!fs::is_regular_file(manifest)) return false;
  try {
    auto doc = read_json(manifest);
    std::set<fs::path> seen;
    auto present = [&](const fs::path& relative, const std::string& hash) {
      if (relative.empty() || relative.has_root_path() || relative.lexically_normal() != relative ||
          *relative.begin() == ".." || !seen.insert(relative).second) return false;
      const auto file = base / relative;
      return fs::is_regular_file(file) && fs::file_size(file) > 0 && (!verify || sha256_file(file) == hash);
    };
    if (glyphs) {
      const auto& files = doc.at("files");
      if (!files.is_array() || files.empty()) return false;
      for (const auto& entry : files) {
        const auto folder = path_from_utf8(entry.at("family").get<std::string>());
        const auto name = path_from_utf8(entry.at("path").get<std::string>());
        if (!present(folder / name, entry.at("output_sha256").get<std::string>())) return false;
      }
    } else {
      for (const char* key : {"overrides", "preserved_siblings"}) {
        auto& files = doc.at(key);
        if (!files.is_array()) return false;
        for (const auto& entry : files) {
          if (!present(path_from_utf8(entry.at("override").get<std::string>()),
                       entry.at("override_sha256").get<std::string>())) return false;
        }
      }
    }
    return !seen.empty();
  } catch (const Json::exception&) {
    return false;
  }
}

// Move only the generated files. Extra files in an existing player directory
// must never be removed by a cache upgrade.
void publish(const fs::path& stage, const fs::path& output, const std::string& stamp) {
  const auto marker = output / ".preparation-sha256";
  if (!fs::exists(output)) {
    write_text(stage / ".preparation-sha256", stamp + "\n");
    fs::rename(stage, output);
    return;
  }
  fs::remove(marker);
  for (const auto& file : fs::recursive_directory_iterator(stage)) {
    if (!file.is_regular_file() || file.path() == stage / "manifest.json") continue;
    const auto destination = output / file.path().lexically_relative(stage);
    fs::create_directories(destination.parent_path());
    fs::rename(file.path(), destination);
  }
  fs::rename(stage / "manifest.json", output / "manifest.json");
  atomic_text(marker, stamp + "\n");
}

}  // namespace

Build prepare_assets(const Paths& paths, const Options& options, const std::string& identity) {
  const auto pins = paths.package / "support/original-glyph-hashes.json";
  const auto frontend = paths.generated / "port-overrides";
  const auto glyphs = paths.generated / "input-glyphs";
  const auto ready = paths.generated.parent_path() / ".fnr3-ready";
  check_tree(frontend);
  check_tree(glyphs);
  // Cache markers from 1.0.7 use the old generator hashes. An upgrade
  // rebuilds both once without touching the registered game or the profile.
  const auto stamp = sha256_text(identity + sha256_file(paths.package / "support/input-manifest.json")
                                + sha256_file(pins) + sha256_file(executable_path()));
  auto valid = [&](const fs::path& dest, bool icons) {
    return digest_marker(dest / ".preparation-sha256") == stamp && complete(dest, icons, options.prepare_only);
  };
  if (!options.regenerate && valid(frontend, false) && valid(glyphs, true)) return {stamp, false};
  if (options.managed) fs::remove(ready);
  Staging work(paths.generated);
  const auto menus = work.path / "port-overrides", icons = work.path / "input-glyphs";
  if (options.managed) std::cout << "progress 0.6 Building port-overrides" << std::endl;
  build_frontend(paths.data, menus);
  if (options.managed) std::cout << "progress 0.8 Building input-glyphs" << std::endl;
  build_glyphs(paths.data, icons, pins);
  if (!complete(menus, false, true) || !complete(icons, true, true))
    throw std::runtime_error("Generated menu or controller files are incomplete. Run setup again.");
  publish(menus, frontend, stamp);
  publish(icons, glyphs, stamp);
  return {stamp, true};
}
}  // namespace fnr3::launcher
