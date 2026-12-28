#include <editor/documents/human/panels/human_details_panel.h>
#include <editor/documents/human/human_document.h>
#include <core/base/strings.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>

namespace hh {

void HumanDetailsPanel::draw_contents(EditorContext& ctx)
{
    (void)ctx;
    if (!tab || !ui_category("Info")) return;
    const MeshStats& s = tab->mesh_stats;
    tab->draw_info();
    ImGui::Text("Base Human: %u", tab->asset.base);
    if (!s.vertices) return;
    ImGui::Text("Vertices: %s", fmt_count(s.vertices));
    ImGui::Text("Triangles: %s", fmt_count(s.triangles));
    ImGui::Text("Material Slots: %u", s.slots);
    ImGui::Text("Joints: %u", s.joints);
    ImGui::Text("Face Shapes: %u", s.morphs);
    ImGui::Text("Height: %.2fm", s.size.y);
}

}
