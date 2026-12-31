#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <thread>

struct ma_engine;
struct ma_sound;

namespace hh::drivers {

struct AudioDriverMiniaudio
{
    static constexpr uint32_t SAMPLE_RATE = 48000;

    enum class Bus : uint8_t { MASTER, MUSIC, EFFECTS, DIALOGUE, UI, COUNT };
    enum class State : uint8_t { CLOSED, OPENING, OPEN, FAILED, CLOSING };

    struct Sound;

    std::thread thread;
    std::atomic<State> state = State::CLOSED;
    ma_engine* engine = nullptr;
    ma_sound* buses[(size_t)Bus::COUNT]{};

    void _run();
    bool _create();
    void _destroy();

    void open();
    void close();
    bool ready();

    void bus_set_volume(Bus p_bus, float p_volume);

    Sound* sound_create(const void* p_data, size_t p_size, Bus p_bus);
    void sound_destroy(Sound* p_sound);
    void sound_play(Sound* p_sound);
    void sound_stop(Sound* p_sound);
    void sound_set_volume(Sound* p_sound, float p_volume);
    bool sound_playing(const Sound* p_sound) const;

    ~AudioDriverMiniaudio();
};

}
