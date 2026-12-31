#pragma once
#include <editor/layout/panel.h>
#include <core/assets/particle_asset.h>
#include <IconsFontAwesome6.h>
#include <glm/vec2.hpp>

namespace hh {

struct ParticleDocument;

struct ParticleDetailsPanel : Panel
{
    ParticleDocument* tab = nullptr;

    const char* name() const override { return ICON_FA_LEAF "  Particle"; }

    enum class Drag : uint8_t { NONE, CREATE, MOVE, RESIZE };

    static constexpr float GRAB_PX = 7.0f;

    Drag _drag = Drag::NONE;
    glm::vec2 _grab = glm::vec2(0.0f);
    glm::vec2 _anchor = glm::vec2(0.0f);
    ParticleCell _start;

    void _draw_atlas(EditorContext& ctx);
    void _draw_warnings(EditorContext& ctx);
    void draw_contents(EditorContext& ctx) override;
};

}
