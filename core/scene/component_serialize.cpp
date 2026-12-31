#include <core/scene/component_serialize.h>
#include <core/assets/asset_common.h>
#include <string>
#include <algorithm>

namespace hh {

void serialize(Archive& a, NameComponent& r_c)
{
    a.field("name", r_c.name);
}

void serialize(Archive& a, TransformComponent& r_c)
{
    a.field("position", r_c.position);
    a.field("rotation", r_c.rotation);
    a.field("scale", r_c.scale);
}

void serialize(Archive& a, MeshInstanceComponent& r_c)
{
    a.field("mesh", r_c.mesh, { .label = "Mesh", .asset = AssetType::MESH });
    a.field("tint", r_c.tint, { .label = "Tint", .tip = "Multiplies the material colour. White leaves it unchanged.", .widget = FieldWidget::COLOR });
    a.field("static", r_c.is_static, { .label = "Static", .tip = "Drawn from the cached static instance set. Only affects mesh drawing." });
    a.field("terrain_mesh", r_c.terrain_mesh, { .label = "Terrain Mesh", .tip = "Marks the instance as terrain (INSTANCE_FLAG_TERRAIN_MESH)." });
}

void serialize(Archive& a, CollisionComponent& r_c)
{
    uint32_t source = (uint32_t)r_c.source;
    a.field("source", source);
    uint32_t motion = (uint32_t)r_c.motion;
    a.field("motion", motion);
    r_c.motion = motion <= (uint32_t)PhysicsMotion::DYNAMIC ? (PhysicsMotion)motion : PhysicsMotion::STATIC;
    a.field("mass", r_c.mass);
    a.field("friction", r_c.friction);
    a.field("restitution", r_c.restitution);
    a.field("trigger", r_c.trigger);
    uint32_t count = r_c.shape_count;
    a.field("shape_count", count);
    count = std::min(count, COLLISION_MAX_SHAPES);
    uint32_t kept = 0;
    for (uint32_t i = 0; i < count; i++) {
        const std::string p = "shape" + std::to_string(i) + "_";
        CollisionShapeEntry s = r_c.shapes[i];
        uint32_t type = (uint32_t)s.type;
        a.field((p + "type").c_str(), type);
        a.field((p + "position").c_str(), s.position);
        a.field((p + "rotation").c_str(), s.rotation);
        a.field((p + "half_extents").c_str(), s.half_extents);
        a.field((p + "radius").c_str(), s.radius);
        a.field((p + "half_height").c_str(), s.half_height);
        a.field((p + "top_radius").c_str(), s.top_radius);
        if (!a.loading) continue;
        s.type = type < (uint32_t)CollisionShapeType::COUNT ? (CollisionShapeType)type : CollisionShapeType::BOX;
        r_c.shapes[kept++] = s;
    }
    if (!a.loading) return;
    r_c.shape_count = kept;
    r_c.source = source < (uint32_t)CollisionSource::COUNT ? (CollisionSource)source : CollisionSource::MESH;
}

void serialize(Archive& a, ParentComponent& r_c)
{
    a.field("parent", r_c.parent);
}

void serialize(Archive& a, TemplateInstanceComponent& r_c)
{
    a.field("template", r_c.tmpl);
}

void serialize(Archive& a, EnvironmentSettings& r_c)
{
    a.group("Environment");
    a.field("time_of_day", r_c.time_of_day, { .label = "Time of Day", .speed = 0.02f, .min = 0.0f, .max = 24.0f, .format = "%.2f h", .clamp = false });
    a.field("latitude", r_c.latitude, { .label = "Latitude", .speed = 0.2f, .min = -89.0f, .max = 89.0f, .format = "%.1f deg", .clamp = false });
    a.field("sun_heading", r_c.sun_heading, { .label = "Sun Heading", .speed = 0.5f, .min = -180.0f, .max = 180.0f, .format = "%.1f deg", .clamp = false });
    a.field("sun_intensity", r_c.sun_intensity, { .label = "Sun Intensity", .speed = 0.05f, .min = 0.0f, .max = 100.0f, .format = "%.2f", .clamp = false });
    a.field("haze", r_c.haze, { .label = "Haze", .speed = 0.02f, .min = 0.0f, .max = 20.0f, .format = "%.2f", .clamp = false });
    a.field("day_cycle_speed", r_c.day_cycle_speed, { .label = "Day Cycle (hours / sec)", .tip = "How fast time of day advances while the game runs. 0 freezes it.", .speed = 0.005f, .min = 0.0f, .max = 10.0f, .format = "%.3f", .clamp = false });
    a.field("moon_phase", r_c.moon_phase, { .label = "Moon Phase (0 new, 0.5 full)", .speed = 0.005f, .min = 0.0f, .max = 1.0f, .format = "%.3f", .clamp = false });
    a.group("Wind");
    a.field("wind_heading", r_c.wind_heading, { .label = "Heading", .tip = "Where the wind blows to. 0 is +Z, 90 is +X.", .speed = 0.5f, .min = -180.0f, .max = 180.0f, .format = "%.1f deg", .clamp = false });
    a.field("wind_speed", r_c.wind_speed, { .label = "Speed", .tip = "Average wind speed. Gusts also travel at this speed.", .speed = 0.05f, .min = 0.0f, .max = 60.0f, .format = "%.2f m/s", .clamp = false });
    a.field("gust_size", r_c.gust_size, { .label = "Gust Size", .speed = 0.1f, .min = WindScroll::MIN_GUST_SIZE, .max = 500.0f, .format = "%.1f m", .clamp = false });
    a.field("gust_strength", r_c.gust_strength, { .label = "Gust Strength", .tip = "0 is steady wind. 1 swings between calm and double speed.", .speed = 0.005f, .min = 0.0f, .max = 1.0f, .format = "%.2f", .clamp = false });
    a.group("Exposure");
    a.field("exposure_compensation", r_c.exposure_compensation, { .label = "Compensation", .speed = 0.02f, .min = -8.0f, .max = 8.0f, .format = "%.2f EV", .clamp = false });
    a.field("exposure_adapt_range", r_c.exposure_adapt_range, { .label = "Adapt Range", .tip = "How far the view can push exposure away from the sun/moon/sky lighting level.", .speed = 0.02f, .min = 0.0f, .max = 10.0f, .format = "+/- %.2f EV", .clamp = false });
    a.field("night_exposure", r_c.night_exposure, { .label = "Night Exposure", .tip = "Brightness of night once the eye has adapted. 0 = as bright as day grey, negative = darker nights.", .speed = 0.02f, .min = -6.0f, .max = 4.0f, .format = "%.2f EV", .clamp = false });
    a.field("exposure_speed", r_c.exposure_speed, { .label = "Adapt Speed", .speed = 0.02f, .min = 0.0f, .max = 20.0f, .format = "%.2f", .clamp = false });
    a.group("Materials");
    a.field("plain_materials", r_c.plain_materials, { .label = "Plain (white, no maps)" });
    a.field("reflections", r_c.reflections);
}

void serialize(Archive& a, PhysicsSettings& r_c)
{
    a.group("Physics");
    a.field("gravity", r_c.gravity, { .label = "Gravity", .speed = 0.05f, .min = 0.0f, .max = 100.0f, .format = "%.2f m/s2", .clamp = false });
}

void serialize(Archive& a, TerrainSettings& r_c)
{
    a.field("spacing", r_c.spacing);
    a.field("height_min", r_c.height_min);
    a.field("height_max", r_c.height_max);
    a.field("size", r_c.size);
    a.field("base_height", r_c.base_height);
}


}
