#pragma once
#include <core/assets/guid.h>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstddef>
#include <cstdint>
#include <string>

namespace hh {

using namespace glm;

enum class AssetType : uint32_t;

enum class FieldWidget : uint8_t { DRAG, SLIDER, COLOR };

struct FieldInfo
{
    const char* label = nullptr;
    const char* tip = nullptr;
    float speed = 0.01f;
    float min = 0.0f;
    float max = 0.0f;
    const char* format = "%.2f";
    FieldWidget widget = FieldWidget::DRAG;
    bool clamp = true;
    bool hidden = false;
    AssetType asset = {};
    const char* const* choices = nullptr;
    uint32_t choice_count = 0;
};

struct Archive
{
    bool loading = false;
    const FieldInfo* info = nullptr;

    virtual ~Archive() = default;
    virtual void field(const char* p_key, bool& r_value) = 0;
    virtual void field(const char* p_key, int32_t& r_value) = 0;
    virtual void field(const char* p_key, uint32_t& r_value) = 0;
    virtual void field(const char* p_key, float& r_value) = 0;
    virtual void field(const char* p_key, vec2& r_value) = 0;
    virtual void field(const char* p_key, vec3& r_value) = 0;
    virtual void field(const char* p_key, vec4& r_value) = 0;
    virtual void field(const char* p_key, uvec3& r_value) = 0;
    virtual void field(const char* p_key, quat& r_value) = 0;
    virtual void field(const char* p_key, Guid& r_value) = 0;
    virtual void field(const char* p_key, std::string& r_value) = 0;
    virtual void field(const char* p_key, char* r_text, size_t p_capacity) = 0;

    virtual void group(const char* p_label) { (void)p_label; }

    template <size_t N>
    void field(const char* p_key, char (&r_text)[N]) { field(p_key, r_text, N); }

    template <size_t N>
    void field(const char* p_key, char (&r_text)[N], const FieldInfo& p_info) {
        info = &p_info;
        field(p_key, r_text, N);
        info = nullptr;
    }

    template <typename T>
    void field(const char* p_key, T& r_value, const FieldInfo& p_info) {
        info = &p_info;
        field(p_key, r_value);
        info = nullptr;
    }

    template <typename E, size_t N>
    void choice(const char* p_key, E& r_value, const char* const (&p_names)[N], FieldInfo p_info = {}) {
        p_info.choices = p_names;
        p_info.choice_count = (uint32_t)N;
        uint32_t value = (uint32_t)r_value;
        field(p_key, value, p_info);
        if (value < N) r_value = (E)value;
    }
};

}
