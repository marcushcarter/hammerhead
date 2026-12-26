#include <core/assets/particle_program.h>
#include <core/base/hash.h>

namespace hh {

uint64_t ParticleProgram::hash(std::string_view p_code)
{
    return hash_fnv(p_code);
}

const char* ParticleProgram::default_code()
{
    return R"(void spawn(inout Particle p) {
    p.position = emitter.position + random_disc(p) * emitter.radius;
    p.rotation = random_rotation(p);
    p.spin = (random3(p) - 0.5) * 6.0;
}

void update(inout Particle p, float dt) {
    vec3 air = wind_at(p.position) - p.velocity;
    vec3 facing = rotate(p.rotation, vec3(0.0, 1.0, 0.0));
    float broadside = dot(air, facing);

    p.velocity.y -= world.gravity * dt;
    p.velocity += facing * broadside * drag(4.6 * length(air), dt);
    p.spin += cross(facing, air) * broadside * 40.0 * dt;
    p.spin += facing * (stable_random(p, 0) - 0.5) * length(air) * 26.0 * dt;
    p.spin *= exp(-2.4 * dt);

    move(p, dt);

    if (collision_flat(p, 0.08, 0.5)) {
        p.spin *= exp(-12.0 * dt);
        p.velocity *= exp(-6.0 * dt);
    }
}
)";
}

}
