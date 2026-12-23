#pragma once
#include <core/rendering/render_path/render_path.h>
#include <core/rendering/features/geometry/geometry_feature.h>
#include <core/rendering/features/lighting/lighting_feature.h>
#include <core/rendering/features/lighting/ssgi_feature.h>
#include <core/rendering/features/lighting/subsurface_feature.h>
#include <core/rendering/features/lighting/translucency_feature.h>
#include <core/rendering/features/lighting/sun_shadow_feature.h>
#include <core/rendering/features/post/post_process_feature.h>
#include <core/rendering/features/post/upscale_feature.h>
#include <core/rendering/features/post/motion_blur_feature.h>
#include <core/rendering/features/debug/debug_lines_feature.h>
#include <core/rendering/features/lighting/diffuse_gi_feature.h>
#include <core/rendering/features/lighting/specular_gi_feature.h>
#include <core/rendering/features/lighting/sdf_feature.h>
#include <core/rendering/features/lighting/radiance_cache_feature.h>

namespace hh {

struct SceneRenderPath : RenderPath
{
    GeometryFeature geometry;
    SdfFeature sdf;
    SunShadowFeature sun_shadow;
    RadianceCacheFeature radiance_cache;
    DiffuseGIFeature diffuse_gi;
    SpecularGIFeature specular_gi;
    SsgiFeature ssgi;
    LightingFeature lighting;
    SubsurfaceFeature subsurface;
    TranslucencyFeature translucency;
    UpscaleFeature upscale;
    MotionBlurFeature motion_blur;
    PostProcessFeature post;
    DebugLinesFeature lines;

    void _register_features() override {
        features.push_back(&geometry);
        features.push_back(&sun_shadow);
        features.push_back(&ssgi);
        features.push_back(&lighting);
        features.push_back(&subsurface);
        features.push_back(&translucency);
        features.push_back(&upscale);
        features.push_back(&motion_blur);
        features.push_back(&post);
        post.motion_blur = &motion_blur;
        specular_gi.diffuse = &diffuse_gi;
        lighting.diffuse = &diffuse_gi;
        diffuse_gi.cache = &radiance_cache;
    }
};

}
