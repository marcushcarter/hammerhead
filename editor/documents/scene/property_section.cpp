#include <editor/documents/scene/property_section.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <cstring>

namespace hh {

static bool g_section_open = false;

void property_sections_begin()
{
    g_section_open = false;
}

void property_section_end()
{
    if (!g_section_open) return;
    ui_property_grid_end();
    ui_list_body_end();
    g_section_open = false;
}

bool property_section(const char* p_label, bool* r_remove, bool* r_revert)
{
    property_section_end();
    bool* open = ImGui::GetStateStorage()->GetBoolRef(ImGui::GetID(p_label), std::strcmp(p_label, "Entity Info") == 0);
    if (ui_list_item(p_label, nullptr, p_label, nullptr, *open, r_remove, r_revert)) *open = !*open;
    if (!*open) return false;
    ui_list_body_begin();
    if (!ui_property_grid_begin("##grid", 3)) {
        ui_list_body_end();
        return false;
    }
    g_section_open = true;
    return true;
}

}
