// One-time notice for a retired resolution preset. Work: djultra64.
#pragma once
#include "port_settings_migration.h"
#include <chrono>
#include <imgui.h>
#include <rex/ui/imgui_dialog.h>
namespace fnr3::port {
// Takes no input and closes itself, so a player without a keyboard or mouse
// never has to dismiss it.
class ResolutionNotice final : public rex::ui::ImGuiDialog {
public:
  ResolutionNotice(rex::ui::ImGuiDrawer* drawer,const ResolutionMigration& change)
    : ImGuiDialog(drawer),
      text_("Resolution changed from "+change.from+" to "+change.to+".\n"
            "Every preset now renders at its own native resolution.\n"
            "Choose another one in OPTIONS > GRAPHICS.\n"
            "Previous settings kept in "+change.backup.filename().string()) {}
private:
  void OnDraw(ImGuiIO& io) override {
    const auto now=std::chrono::steady_clock::now();
    if(!shown_)shown_=now;
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x*.5f,io.DisplaySize.y*.05f),ImGuiCond_Always,ImVec2(.5f,0));
    if(ImGui::Begin("##fnr3_resolution_notice",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoInputs|
         ImGuiWindowFlags_NoNav|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_AlwaysAutoResize|
         ImGuiWindowFlags_NoSavedSettings))
      ImGui::TextUnformatted(text_.c_str());
    ImGui::End();
    if(now-*shown_>std::chrono::seconds(15))Close();
  }
  std::string text_;
  std::optional<std::chrono::steady_clock::time_point> shown_;
};
} // namespace fnr3::port
