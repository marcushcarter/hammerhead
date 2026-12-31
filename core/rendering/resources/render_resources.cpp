#include <core/rendering/resources/render_resources.h>

namespace hh {

/***************/
/**** SETUP ****/
/***************/

Error RenderResources::initialize(drivers::DeviceDriverVulkan& r_dd, uint32_t p_frame_count)
{
    using enum Error;

    Error err = textures.initialize(r_dd, p_frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = geometry.initialize(r_dd, p_frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = mesh_slots.initialize(r_dd, p_frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = materials.initialize(r_dd, p_frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    particle_programs.initialize(r_dd, p_frame_count);
    err = terrain.initialize(r_dd, p_frame_count);
    ERR_FAIL_COND_V(err != OK, err);
    err = wind_noise.initialize(r_dd);
    ERR_FAIL_COND_V(err != OK, err);

    material_sampler = r_dd.sampler_create({ .anisotropy = 8.0f, .name = "material" });
    linear_sampler = r_dd.sampler_create({ .name = "linear" });
    nearest_sampler = r_dd.sampler_create({ .filter = VK_FILTER_NEAREST, .mipmap_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST, .address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .name = "nearest" });
    ERR_FAIL_COND_V(!material_sampler.sampler || !linear_sampler.sampler || !nearest_sampler.sampler, FAILED);
    return OK;
}

void RenderResources::shutdown(drivers::DeviceDriverVulkan& r_dd)
{
    materials.shutdown();
    mesh_slots.shutdown();
    particle_programs.shutdown();
    terrain.shutdown();
    geometry.shutdown();
    textures.shutdown();
    studio.shutdown(r_dd);
    wind_noise.shutdown(r_dd);
    r_dd.sampler_free(material_sampler);
    r_dd.sampler_free(linear_sampler);
    r_dd.sampler_free(nearest_sampler);
}

/*****************/
/**** PROJECT ****/
/*****************/

void RenderResources::clear()
{
    textures.clear();
    mesh_slots.clear();
    materials.clear();
    particle_programs.clear();
    terrain.clear();
    geometry.free();
}

}
