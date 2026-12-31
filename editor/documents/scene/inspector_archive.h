#pragma once
#include <core/scene/archive.h>

namespace hh {

struct EditorContext;

struct InspectorArchive : Archive
{
    EditorContext& ctx;
    bool changed = false;
    bool open = true;

    explicit InspectorArchive(EditorContext& r_ctx) : ctx(r_ctx) {}

    void group(const char* p_label) override;
    void field(const char* p_key, bool& r_value) override;
    void field(const char* p_key, int32_t& r_value) override;
    void field(const char* p_key, uint32_t& r_value) override;
    void field(const char* p_key, float& r_value) override;
    void field(const char* p_key, vec2& r_value) override;
    void field(const char* p_key, vec3& r_value) override;
    void field(const char* p_key, vec4& r_value) override;
    void field(const char* p_key, uvec3& r_value) override;
    void field(const char* p_key, quat& r_value) override;
    void field(const char* p_key, Guid& r_value) override;
    void field(const char* p_key, std::string& r_value) override;
    void field(const char* p_key, char* r_text, size_t p_capacity) override;

    bool _begin(const char* p_key);
    void _end(bool p_changed);
    bool _floats(float* r_values, int p_count);
};

}
