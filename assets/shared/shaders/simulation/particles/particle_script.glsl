#version 460
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#include "simulation/particles/particle_api.glsl"
#include "script.glsl"

layout(local_size_x = 64) in;

const float LIFT_SPEED_MIN = 1.2;
const float LIFT_SPEED_RANGE = 6.0;
const float LIFT_GROUND_WIND = 0.3;
const float REST_SPEED = 0.22;
const float REST_SPIN = 3.2;
const float REST_TIME = 0.28;
const float REST_GAP = 0.15;
const float REST_ON_GROUND = 1.0;
const float REST_ON_MESH = 2.0;

bool broken(Particle p) {
    return any(isnan(p.position)) || any(isinf(p.position)) || any(isnan(p.velocity)) || any(isnan(p.rotation)) || any(isnan(p.spin));
}

#ifdef PARTICLE_SPAWN

void main() {
    const uint i = gl_GlobalInvocationID.x;
    if (i >= pc.sim.count) return;
    const uint seed = pc.sim.first + i;

    Particle p;
    p.position = pc.sim.spawn_center;
    p.age = 0.0;
    p.velocity = vec3(0.0);
    p.rest = 0.0;
    p.rotation = vec4(0.0, 0.0, 0.0, 1.0);
    p.spin = vec3(0.0);
    p.seed = seed;
    p.prev_position = p.position;
    p.status = PARTICLE_FALLING;
    p.prev_rotation = p.rotation;

    api_begin(p);
    spawn(p);
    if (broken(p)) p.status = PARTICLE_DEAD;
    p.seed = seed;
    p.prev_position = p.position;
    p.prev_rotation = p.rotation;
    pc.states.data[seed % pc.sim.capacity] = p;
}

#else

void main() {
    const uint i = gl_GlobalInvocationID.x;
    if (i >= min(pc.sim.first + pc.sim.count, pc.sim.capacity)) return;
    Particle p = pc.states.data[i];
    if (p.status == PARTICLE_DEAD) return;
    p.prev_position = p.position;
    p.prev_rotation = p.rotation;
    const float dt = pc.sim.dt;
    if (dt <= 0.0) {
        pc.states.data[i] = p;
        return;
    }
    p.age += dt;
    if (p.age >= pc.sim.lifetime) {
        p.status = PARTICLE_DEAD;
        pc.states.data[i] = p;
        return;
    }

    api_begin(p);
    const ParticleSurface surface = particle_surface(p.position);
    if (p.status == PARTICLE_RESTING) {
        const float k = particle_random(p.seed, RANDOM_LIFT);
        const bool moved = abs(surface.distance) > REST_GAP && (p.rest < REST_ON_MESH || surface.mesh_known);
        if (!moved && length(wind_at(p.position)) * LIFT_GROUND_WIND < LIFT_SPEED_MIN + LIFT_SPEED_RANGE * k * k) {
            pc.states.data[i] = p;
            return;
        }
        p.status = PARTICLE_FALLING;
        p.rest = 0.0;
    }

    api_surface(surface, p.position);
    const float h = dt / float(max(pc.sim.steps, 1u));
    for (uint k = 0u; k < pc.sim.steps && p.status != PARTICLE_DEAD; ++k) update(p, h);

    if (broken(p)) p.status = PARTICLE_DEAD;
    if (p.status != PARTICLE_DEAD) {
        if (g_touching && length(p.velocity) < REST_SPEED && length(p.spin) < REST_SPIN) {
            p.rest += dt;
            if (p.rest > REST_TIME) {
                p.status = PARTICLE_RESTING;
                p.rest = surface.mesh ? REST_ON_MESH : REST_ON_GROUND;
                p.velocity = vec3(0.0);
                p.spin = vec3(0.0);
            }
        } else {
            p.rest = 0.0;
        }
    }
    pc.states.data[i] = p;
}

#endif
