#ifndef PARTICLE_API_GLSL
#define PARTICLE_API_GLSL

#include "simulation/particles/particle_sim.glsl"
#include "simulation/particles/particle_collision.glsl"

#define Particle ParticleState
#define Surface ParticleSurface

const uint API_RANDOM_STABLE = 100u;
const uint API_RANDOM_LAYER = 199u;
const uint API_RANDOM = 200u;
const float API_TAU = 6.28318531;
const float API_LAYER_MIN = 0.006;
const float API_LAYER_RANGE = 0.03;
const float API_FLAT_TILT = 0.22;

struct Emitter {
    vec3 position;
    float radius;
};

struct World {
    float gravity;
    float time;
};

Emitter emitter;
World world;

ParticleSurface g_surface;
float g_surface_plane = -1e9;
bool g_touching = false;
uint g_random = 0u;

void api_begin(Particle p) {
    emitter.position = pc.sim.spawn_center;
    emitter.radius = pc.sim.spawn_radius;
    world.gravity = pc.sim.gravity;
    world.time = pc.sim.time;
}

void api_surface(ParticleSurface p_surface, vec3 p_position) {
    g_surface = p_surface;
    g_surface_plane = dot(p_position, p_surface.normal) - p_surface.distance;
}

float random(Particle p) {
    return particle_random(p.seed ^ floatBitsToUint(p.age), API_RANDOM + g_random++);
}

vec3 random3(Particle p) {
    const float x = random(p);
    const float y = random(p);
    const float z = random(p);
    return vec3(x, y, z);
}

float random_range(Particle p, float low, float high) {
    return mix(low, high, random(p));
}

float stable_random(Particle p, uint index) {
    return particle_random(p.seed, API_RANDOM_STABLE + index);
}

vec3 random_disc(Particle p) {
    const float angle = random(p) * API_TAU;
    const float radius = sqrt(random(p));
    return vec3(cos(angle) * radius, 0.0, sin(angle) * radius);
}

vec4 random_rotation(Particle p) {
    const vec3 r = random3(p);
    const float a = sqrt(1.0 - r.x);
    const float b = sqrt(r.x);
    return vec4(a * sin(API_TAU * r.y), a * cos(API_TAU * r.y), b * sin(API_TAU * r.z), b * cos(API_TAU * r.z));
}

vec3 rotate(vec4 rotation, vec3 direction) {
    return particle_rotate(rotation, direction);
}

vec4 quat_mul(vec4 a, vec4 b) {
    return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz));
}

float size_of(Particle p) {
    return particle_size(p.seed);
}

vec3 wind_at(vec3 position) {
    return wind_at(pc.wind, position);
}

float drag(float strength, float dt) {
    return 1.0 - exp(-strength * dt);
}

Surface world_surface(vec3 position) {
    return particle_surface(position);
}

void kill(inout Particle p) {
    p.status = PARTICLE_DEAD;
}

void move(inout Particle p, float dt) {
    p.position += p.velocity * dt;
    p.rotation = normalize(p.rotation + 0.5 * dt * quat_mul(vec4(p.spin, 0.0), p.rotation));
}

bool collision(inout Particle p, float bounce, float friction) {
    const vec3 n = g_surface.normal;
    const float depth = size_of(p) * 0.5 - (dot(p.position, n) - g_surface_plane);
    if (depth <= 0.0) return false;
    g_touching = true;
    p.position += n * depth;

    const float into = dot(p.velocity, n);
    if (into < 0.0) {
        vec3 slide = p.velocity - n * into;
        const float speed = length(slide);
        if (speed > 0.0) slide *= max(0.0, 1.0 + friction * into / speed);
        p.velocity = slide - n * into * bounce;
    }
    return true;
}

bool collision_flat(inout Particle p, float bounce, float friction) {
    const vec3 n = g_surface.normal;
    const float radius = size_of(p) * 0.5;
    const vec3 facing = rotate(p.rotation, vec3(0.0, 1.0, 0.0));
    const vec3 down = facing * dot(facing, n) - n;
    const float tilt = length(down);
    const vec3 rim = tilt > 1e-4 ? down / tilt * radius * smoothstep(0.0, API_FLAT_TILT, tilt) : vec3(0.0);
    const float r = particle_random(p.seed, API_RANDOM_LAYER);
    const float layer = API_LAYER_MIN + API_LAYER_RANGE * r * r;

    const float depth = layer - (dot(p.position + rim, n) - g_surface_plane);
    if (depth <= 0.0) return false;
    g_touching = true;
    p.position += n * depth;

    const vec3 hit = p.velocity + cross(p.spin, rim);
    const float into = dot(hit, n);
    if (into < 0.0) {
        const float inertia = 0.25 * radius * radius;
        const vec3 arm = cross(rim, n);
        const float mass = 1.0 + dot(arm, arm) / inertia;
        const float push = -into * (1.0 + bounce) / mass;
        const vec3 slide = hit - n * into;
        const float speed = length(slide);
        vec3 impulse = n * push;
        if (speed > 0.0) impulse -= slide / speed * min(speed / mass, push * friction);
        p.velocity += impulse;
        p.spin += cross(rim, impulse) / inertia;
    }
    return true;
}

#endif
