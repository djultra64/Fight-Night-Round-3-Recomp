// Minimal, synthetic setup inputs. Never link this file into the player launcher.
// Work by djultra64.
#include "common.h"
#include "platform.h"
#include <cstdlib>

namespace fnr3::launcher {
void build_frontend(const fs::path& data, const fs::path& output) {
  const auto content = read_bytes(data / "gui/menu.big");
  if (content != Bytes{'m', 'e', 'n', 'u'}) throw WrongInput("Test menu differs.");
  write_bytes(output / "assets/menu.big", content);
  write_json(output / "manifest.json",
             {{"overrides", Json::array({{{"override", "assets/menu.big"}, {"override_sha256", sha256(content)}}})},
              {"preserved_siblings", Json::array()}});
}
void build_glyphs(const fs::path&, const fs::path& output, const fs::path&) {
  const Bytes buttons{'a', 'b'};
  write_bytes(output / "xbox/button.big", buttons);
  write_json(output / "manifest.json",
             {{"files", Json::array({{{"family", "xbox"}, {"path", "button.big"},
                                     {"output_sha256", sha256(buttons)}}})}});
}
}  // namespace fnr3::launcher
