// Replaces presets retired with the native canvases. Work: djultra64.
#pragma once
#include "port_settings.h"
#include <optional>
#include <regex>
#include <sstream>
namespace fnr3::port {
struct ResolutionMigration {
  std::string from,to;
  std::filesystem::path backup;
};
// Runs before the settings are read. Only the resolution value changes: other
// keys, comments and line endings stay as the user left them. The previous
// file is copied first, so going back to 1.0.9 only needs renaming it.
inline std::optional<ResolutionMigration> MigrateRetiredResolution(const std::filesystem::path& path) {
  if(!std::filesystem::is_regular_file(path))return std::nullopt;
  std::string text;
  {
    std::ifstream input(path,std::ios::binary);
    std::ostringstream content;content<<input.rdbuf();
    if(!input)throw std::runtime_error("Cannot read settings file");
    text=content.str();
  }
  static const std::regex section(R"(^[ \t]*\[)"),
      setting(R"(^[ \t]*fnr3_resolution[ \t]*=[ \t]*["']([^"']*)["'])");
  for(size_t begin=0;begin<text.size();) {
    const auto end=std::min(text.find('\n',begin),text.size());
    const auto line=text.substr(begin,end-begin);
    if(std::regex_search(line,section))break; // The port keys are at the top level.
    if(std::smatch value;std::regex_search(line,value,setting)) {
      const std::string from=value[1],to{NativePreset(from)};
      if(from==to)return std::nullopt;
      auto backup=path;backup.replace_filename(path.stem().string()+".before-native-canvas"+path.extension().string());
      std::filesystem::copy_file(path,backup,std::filesystem::copy_options::overwrite_existing);
      text.replace(begin+size_t(value.position(1)),from.size(),to);
      ReplaceSettingsFile(path,text);
      return ResolutionMigration{from,to,backup};
    }
    begin=end+1;
  }
  return std::nullopt;
}
} // namespace fnr3::port
