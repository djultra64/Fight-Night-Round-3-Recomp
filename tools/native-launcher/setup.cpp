// Standalone and RecompLauncher setup. Original game data always stays local.
// Work by djultra64.
#include "platform.h"
#include "storage.h"

#include <fstream>
#include <iostream>
#include <map>
#include <set>

namespace fnr3::launcher {

void verify_game(const fs::path& game, const Json& manifest) {
  const auto xex = game / "default.xex";
  const auto& expected = manifest.at("xex");
  if (!fs::is_regular_file(xex) || fs::file_size(xex) != expected.at("size").get<uint64_t>() ||
      sha256_file(xex) != expected.at("sha256").get<std::string>()) {
    throw WrongInput("Unsupported default.xex. Choose the supported USA Xbox 360 disc or game folder.");
  }
}

namespace {
constexpr char kInventory[] = "bd4765da1380eb0dcc55820ca01ba659f19574b41d8ebb912faaf3f08433b8fa";
constexpr char kMarker[] = ".fnr3-copy";
using Inventory = std::map<std::string, uintmax_t>;

fs::path canonical_path(const fs::path& path) {
  return fs::weakly_canonical(fs::absolute(path)).lexically_normal();
}

fs::path user_location(const char* key, const fs::path& fallback) {
  const auto value = getenv_utf8(key);
  return value.empty() ? fallback : path_from_utf8(value);
}

void set_paths(Paths& paths, const Options& opts, const fs::path& root) {
  if (opts.managed) {
    check_path(root);
    for (const auto* child : {"user", "cache", "logs", "game-data", ".fnr3-previous", ".fnr3-ready",
                              "user/port-settings.toml", "cache/port-overrides", "cache/input-glyphs"})
      check_path(root / child);
    paths.user = root / "user";
    paths.cache = root / "cache";
    paths.logs = root / "logs";
    paths.generated = paths.cache;
  } else {
#ifdef _WIN32
    const auto home = path_from_utf8(getenv_utf8("USERPROFILE"));
    auto local = user_location("LOCALAPPDATA", home / "AppData/Local") / "fnr3";
    const auto user = local / "user", cache = local / "cache";
#else
    const auto home = path_from_utf8(getenv_utf8("HOME"));
    const auto user = user_location("XDG_DATA_HOME", home / ".local/share") / "fnr3";
    const auto cache = user_location("XDG_CACHE_HOME", home / ".cache") / "fnr3";
#endif
    if ((opts.user.empty() && !user.is_absolute()) || (opts.cache.empty() && !cache.is_absolute()))
      throw std::runtime_error("Set the user and cache folders before starting the game.");
    paths.user = canonical_path(opts.user.empty() ? user : opts.user);
    paths.cache = canonical_path(opts.cache.empty() ? cache : opts.cache);
    paths.logs = paths.user / "logs";
    paths.generated = paths.user;
  }
  fs::create_directories(paths.user);
  if (!opts.install || opts.managed) fs::create_directories(paths.cache);
}

fs::path checked_iso(const fs::path& package, const fs::path& output, const fs::path& iso,
                     const Json& manifest) {
  const auto& expected = manifest.at("iso");
  if (!fs::is_regular_file(iso) || fs::file_size(iso) != expected.at("size").get<uint64_t>())
    throw WrongInput("Unsupported ISO size. Select the complete USA Xbox 360 ISO.");
  if (fs::space(output).available < (uint64_t{4} << 30))
    throw std::runtime_error("At least 4 GiB of free space is required for extraction.");
  if (sha256_file(iso) != expected.at("sha256").get<std::string>())
    throw WrongInput("Unsupported ISO SHA-256. Check your edition and the integrity of the disc.");
#ifdef _WIN32
  auto extractor = package / "support/extract-xiso.exe";
#else
  auto extractor = package / "support/extract-xiso";
#endif
  if (!fs::is_regular_file(extractor)) throw std::runtime_error("Reinstall the package with its ISO extractor.");
  return extractor;
}

void extract(const fs::path& extractor, const fs::path& iso, const fs::path& stage, const Json& manifest) {
  auto result = run_child(extractor, {"-x", "-q", "-d", path_utf8(stage), path_utf8(iso)},
                          stage.parent_path(), true);
  if (result != 0)
    throw std::runtime_error("Extraction failed (exit " + std::to_string(result) + "). Check free space.");
  check_tree(stage);
  verify_game(stage, manifest);
}

fs::path standalone(const Paths& paths, const Options& opts, const Json& manifest) {
  const auto state = paths.user / "installation.json";
  auto remember = [&](const fs::path& game) {
    atomic_text(state, Json{{"schema", 1}, {"game_data_root", path_utf8(game)}}.dump(2) + "\n");
  };
  if (!opts.game.empty()) {
    const auto game = canonical_path(opts.game);
    verify_game(game, manifest);
    if (opts.install) remember(game);
    return game;
  }
  if (opts.iso.empty() && fs::is_regular_file(state)) {
    auto installation = read_json(state);
    const auto data = path_from_utf8(installation.value("game_data_root", ""));
    if (installation.value("schema", 0) != 1 || !data.is_absolute())
      throw std::runtime_error("Invalid installation record. Use --game-data-root to register your copy.");
    verify_game(data, manifest);
    return data;
  }
  if (opts.iso.empty() && opts.prepare_only)
    throw std::runtime_error("Game data is not installed. Provide --iso or --game-data-root.");
  const auto iso = canonical_path(opts.iso.empty() ? choose_iso() : opts.iso);
  const auto data = paths.user / "game-data";
  if (fs::exists(fs::symlink_status(data)))
    throw std::runtime_error("Game data already exists. Use --game-data-root to register your existing folder.");
  if (fs::exists(paths.user / ".install.lock"))
    throw std::runtime_error("An earlier installer has the game folder locked.");
  std::cout << "Verifying your USA disc image..." << std::endl;
  auto extractor = checked_iso(paths.package, paths.user, iso, manifest);
  Staging work(paths.user);
  const auto stage = work.path / "game-data";
  std::cout << "Extracting your game data..." << std::endl;
  extract(extractor, iso, stage, manifest);
  if (fs::exists(fs::symlink_status(data)))
    throw std::runtime_error("The game folder appeared during installation. No files were replaced.");
  fs::rename(stage, data);
  remember(data);
  return data;
}

Inventory game_files(const fs::path& source, const Json& manifest, bool retained) {
  static const std::set<std::string> allowed = {
      "anim", "audio", "commands", "common", "credits", "cscripts", "fe",
      "gui", "locale", "preload", "render", "scripts", "default.xex"};
  Inventory files;
  for (auto i = fs::recursive_directory_iterator(source); i != fs::recursive_directory_iterator(); ++i) {
    if (i.depth() == 0) {
      const auto name = path_utf8(i->path().filename());
      if (retained && name == kMarker) {
        check_path(i->path());
        if (!i->is_regular_file()) throw WrongInput("Invalid game copy marker.");
        continue;
      }
      if (!retained && !allowed.contains(name)) {
        i.disable_recursion_pending();
        continue;
      }
    }
    check_path(i->path());
    if (!i->is_directory()) {
      auto name = i->path().lexically_relative(source).generic_u8string();
      files.emplace(std::string(name.begin(), name.end()), i->file_size());
    }
  }
  verify_game(source, manifest);
  std::string list;
  for (const auto& [name, length] : files) {
    if (!list.empty()) list.push_back('\n');
    list += name + ":" + std::to_string(length);
  }
  if (sha256_text(list) != manifest.value("inventory_sha256", std::string(kInventory)))
    throw WrongInput("Choose the complete, unmodified Fight Night Round 3 (USA) folder.");
  return files;
}

std::string retained_id(const fs::path& data) {
  const auto identity = digest_marker(data / kMarker);
  if (identity.empty())
    throw std::runtime_error("The game-data folder is unmanaged. Move it aside before running Easy Setup.");
  return identity;
}

std::string folder_id(const fs::path& source, const Inventory& files, const Json& manifest) {
  std::string digests;
  for (const auto& [name, size] : files)
    digests += name == "default.xex" ? manifest.at("xex").at("sha256").get<std::string>()
                                     : sha256_file(source / path_from_utf8(name));
  return sha256_text(digests);
}

Build managed(Paths& paths, const Options& opts, const fs::path& root, const Json& manifest) {
  const auto data = root / "game-data", previous = root / ".fnr3-previous", ready = root / ".fnr3-ready";
  paths.data = data;
  if (!opts.prepare_only && !opts.regenerate) {
    if (!fs::is_regular_file(ready) || !fs::is_directory(data))
      throw std::runtime_error("Run Easy Setup in RecompLauncher before pressing Play.");
    check_path(data / "default.xex");
    verify_game(data, manifest);
    return prepare_assets(paths, opts, retained_id(data));
  }

  // A setup attempt cannot leave an obsolete success marker after an interruption.
  fs::remove(ready);
  if (fs::is_directory(data) && fs::is_empty(data)) fs::remove(data);
  if (fs::exists(previous) && !fs::exists(data)) {
    retained_id(previous);
    fs::rename(previous, data);
  }
  const std::string current = fs::exists(data) ? retained_id(data) : "";
  auto source = opts.iso.empty() ? opts.game : opts.iso;
  if (!source.empty()) {
    check_path(source);
    source = canonical_path(source);
  }
  if (source.empty() || (fs::exists(data) && fs::exists(source) && fs::equivalent(source, data))) {
    if (current.empty()) throw WrongInput("Select your USA disc ISO or extracted folder in Easy Setup.");
    game_files(data, manifest, true);
    return prepare_assets(paths, opts, current);
  }
  if (is_inside(root, source) || is_inside(source, data))
    throw WrongInput("Choose a separate game folder outside the installation.");

  const bool folder = fs::is_directory(source);
  Inventory files;
  fs::path extractor;
  std::string identity;
  if (folder) {
    std::cout << "progress 0.1 Checking the extracted game" << std::endl;
    files = game_files(source, manifest, false);
    identity = folder_id(source, files, manifest);
  } else {
    std::cout << "progress 0.1 Verifying the disc image" << std::endl;
    extractor = checked_iso(paths.package, root, source, manifest);
    identity = manifest.at("iso").at("sha256").get<std::string>();
  }
  bool damaged = false;
  if (!current.empty()) {
    try {
      game_files(data, manifest, true);
    } catch (const WrongInput&) {
      damaged = true;
    }
    if (!damaged && current == identity) return prepare_assets(paths, opts, current);
  }
  auto scratch = root.parent_path() / ".recomplauncher-tmp";
  if (!fs::is_directory(scratch) || path_from_utf8(getenv_utf8("TMPDIR")) != scratch) scratch = root;
  check_path(scratch);
  Staging work(scratch);
  const auto stage = work.path / "game-data";
  std::cout << "progress 0.35 Importing game files" << std::endl;
  if (folder) {
    fs::create_directory(stage);
    for (const auto& [name, size] : files) {
      const auto rel = path_from_utf8(name);
      fs::create_directories((stage / rel).parent_path());
      fs::copy_file(source / rel, stage / rel);
    }
  } else {
    extract(extractor, source, stage, manifest);
  }
  game_files(stage, manifest, true);
  write_text(stage / kMarker, identity);
  auto staged = paths;
  staged.data = stage;
  // Validate both sets of generated resources before replacing a working game.
  auto built = prepare_assets(staged, opts, identity);
  if (!current.empty()) {
    if (fs::exists(previous)) {
      retained_id(previous);
      game_files(previous, manifest, true);
      fs::rename(previous, work.path / "interrupted");
    }
    fs::rename(data, previous);
  }
  try {
    fs::rename(stage, data);
  } catch (...) {
    if (!current.empty() && !fs::exists(data)) fs::rename(previous, data);
    throw;
  }
  if (!current.empty()) {
    // Keep any unrecognized files alongside the install for manual recovery.
    fs::rename(previous, damaged ? root / (".fnr3-incomplete-" + unique_id()) : work.path / "old");
  }
  return built;
}

}  // namespace

Paths prepare(const Options& options) {
  Paths paths;
  paths.package = executable_path().parent_path();
  const auto manifest = read_json(paths.package / "support/input-manifest.json");
  fs::path root;
  if (options.managed) {
    root = path_from_utf8(getenv_utf8("RECOMPLAUNCHER_DATA"));
    if (!root.is_absolute())
      throw std::runtime_error("Start Easy Setup with an absolute RECOMPLAUNCHER_DATA folder.");
    check_path(root);
    root = canonical_path(root);
  }
  set_paths(paths, options, root);
  SetupLock lock(options.managed ? root : paths.user);
  if (options.managed) {
    auto built = managed(paths, options, root, manifest);
    const auto marker = root / ".fnr3-ready";
    if (digest_marker(marker) != built.stamp) atomic_text(marker, built.stamp + "\n");
    if (options.prepare_only) {
      std::cout << (built.regenerated ? "progress 1 Ready" : "progress 1 Already built") << std::endl;
    } else if (getenv_utf8("RECOMPLAUNCHER_MODE") == "bigpicture") {
      auto config = paths.user / "port-settings.toml";
      if (!fs::exists(config)) write_text(config, "fnr3_fullscreen = true\n");
    }
  } else {
    paths.data = standalone(paths, options, manifest);
    if (options.install) {
      std::cout << "Game data registered at " << path_utf8(paths.data) << '\n';
    } else {
      prepare_assets(paths, options, manifest.at("xex").at("sha256").get<std::string>());
      if (options.prepare_only) std::cout << "Verified game data and prepared menus and controller icons.\n";
    }
  }
  return paths;
}
}  // namespace fnr3::launcher
