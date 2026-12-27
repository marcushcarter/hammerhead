#ifndef SUN_PARTICLE_COMMON_GLSL
#define SUN_PARTICLE_COMMON_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require

struct SunParticle {
    vec3 center;
    uint bend_cell;
    uint axes[5];
};

layout(buffer_reference, scalar) buffer SunParticleBuffer {
    uint vertex_count;
    uint instance_count;
    uint first_vertex;
    uint first_instance;
    SunParticle data[];
};

#endif
