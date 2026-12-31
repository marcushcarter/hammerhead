#include <editor/documents/scene/inspector_archive.h>
#include <core/assets/asset_common.h>
#include <editor/assets/browser/asset_field.h>
#include <editor/documents/scene/property_section.h>
#include <editor/ui/ui_widgets.h>
#include <imgui.h>
#include <algorithm>
#include <cfloat>
#include <cstdio>

namespace hh {

void InspectorArchive::group(const char* p_label)
{
    open = property_section(p_label);
}

bool InspectorArchive::_begin(const char* p_key)
{
    if (!open || !info || !info->label || info->hidden) return false;
    ui_property(info->label);
    ImGui::PushID(p_key);
    return true;
}

void InspectorArchive::_end(bool p_changed)
{
    if (info->tip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", info->tip);
    ImGui::PopID();
    changed |= p_changed;
}

bool InspectorArchive::_floats(float* r_values, int p_count)
{
    const ImGuiSliderFlags flags = info->clamp ? ImGuiSliderFlags_AlwaysClamp : ImGuiSliderFlags_None;
    if (info->widget == FieldWidget::SLIDER) return ImGui::SliderScalarN("##value", ImGuiDataType_Float, r_values, p_count, &info->min, &info->max, info->format, flags);
    return ImGui::DragScalarN("##value", ImGuiDataType_Float, r_values, p_count, info->speed, &info->min, &info->max, info->format, flags);
}

void InspectorArchive::field(const char* p_key, bool& r_value)
{
    if (_begin(p_key)) _end(ImGui::Checkbox("##value", &r_value));
}

void InspectorArchive::field(const char* p_key, int32_t& r_value)
{
    if (_begin(p_key)) _end(ImGui::DragInt("##value", &r_value, info->speed, (int)info->min, (int)info->max));
}

void InspectorArchive::field(const char* p_key, uint32_t& r_value)
{
    if (!_begin(p_key)) return;
    if (!info->choices) {
        const uint32_t lo = (uint32_t)info->min;
        const uint32_t hi = (uint32_t)info->max;
        _end(ImGui::DragScalar("##value", ImGuiDataType_U32, &r_value, info->speed, &lo, &hi));
        return;
    }
    int value = (int)std::min(r_value, info->choice_count - 1);
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool picked = ImGui::Combo("##value", &value, info->choices, (int)info->choice_count);
    if (picked) r_value = (uint32_t)value;
    _end(picked);
}

void InspectorArchive::field(const char* p_key, float& r_value)
{
    if (_begin(p_key)) _end(_floats(&r_value, 1));
}

void InspectorArchive::field(const char* p_key, vec2& r_value)
{
    if (_begin(p_key)) _end(_floats(&r_value.x, 2));
}

void InspectorArchive::field(const char* p_key, vec3& r_value)
{
    if (_begin(p_key)) _end(_floats(&r_value.x, 3));
}

void InspectorArchive::field(const char* p_key, vec4& r_value)
{
    if (!_begin(p_key)) return;
    _end(info->widget == FieldWidget::COLOR ? ui_color("##value", &r_value.x, true) : _floats(&r_value.x, 4));
}

void InspectorArchive::field(const char* p_key, uvec3& r_value)
{
    if (!_begin(p_key)) return;
    const uint32_t lo = (uint32_t)info->min;
    const uint32_t hi = (uint32_t)info->max;
    _end(ImGui::DragScalarN("##value", ImGuiDataType_U32, &r_value.x, 3, info->speed, &lo, &hi));
}

void InspectorArchive::field(const char* p_key, quat& r_value)
{
    (void)p_key;
    (void)r_value;
}

void InspectorArchive::field(const char* p_key, Guid& r_value)
{
    if (_begin(p_key)) _end(asset_field(ctx, "", "###value", r_value, info->asset));
}

void InspectorArchive::field(const char* p_key, std::string& r_value)
{
    if (!_begin(p_key)) return;
    char text[256];
    std::snprintf(text, sizeof(text), "%s", r_value.c_str());
    ImGui::SetNextItemWidth(-FLT_MIN);
    const bool edited = ImGui::InputText("##value", text, sizeof(text));
    if (edited) r_value = text;
    _end(edited);
}

void InspectorArchive::field(const char* p_key, char* r_text, size_t p_capacity)
{
    if (!_begin(p_key)) return;
    ImGui::SetNextItemWidth(-FLT_MIN);
    _end(ImGui::InputText("##value", r_text, p_capacity));
}

}
