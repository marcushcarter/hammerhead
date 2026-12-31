#include <drivers/miniaudio/audio_driver_miniaudio.h>
#include <core/base/error.h>
#include <core/threading/thread.h>
#include <miniaudio.h>

namespace hh::drivers {

struct AudioDriverMiniaudio::Sound
{
    ma_decoder decoder;
    ma_sound sound;
};

/****************/
/**** DEVICE ****/
/****************/

bool AudioDriverMiniaudio::_create()
{
    ma_engine_config config = ma_engine_config_init();
    config.sampleRate = SAMPLE_RATE;
    engine = new ma_engine;
    ma_result result = ma_engine_init(&config, engine);
    if (result != MA_SUCCESS) {
        log_write("Audio: no sound (%s).", ma_result_description(result));
        delete engine;
        engine = nullptr;
        return false;
    }

    for (ma_sound*& bus : buses) {
        ma_sound* created = new ma_sound;
        result = ma_sound_group_init(engine, MA_SOUND_FLAG_NO_SPATIALIZATION, buses[(size_t)Bus::MASTER], created);
        if (result != MA_SUCCESS) {
            log_write("Audio: couldn't create the buses (%s).", ma_result_description(result));
            delete created;
            _destroy();
            return false;
        }
        bus = created;
    }

    const ma_device* device = ma_engine_get_device(engine);
    if (device->pContext->backend == ma_backend_null) log_write("Audio: no output device, running silent.");
    else log_write("Audio: %s (%s).", device->playback.name, ma_get_backend_name(device->pContext->backend));
    return true;
}

void AudioDriverMiniaudio::_destroy()
{
    for (size_t i = (size_t)Bus::COUNT; i-- > 0;) {
        if (!buses[i]) continue;
        ma_sound_group_uninit(buses[i]);
        delete buses[i];
        buses[i] = nullptr;
    }
    if (!engine) return;
    ma_engine_uninit(engine);
    delete engine;
    engine = nullptr;
}

void AudioDriverMiniaudio::_run()
{
    thread_set_name("Audio device");
    const State opened = _create() ? State::OPEN : State::FAILED;
    State expected = State::OPENING;
    if (state.compare_exchange_strong(expected, opened)) {
        state.notify_all();
        state.wait(opened);
    }
    _destroy();
}

void AudioDriverMiniaudio::open()
{
    if (thread.joinable()) return;
    state = State::OPENING;
    thread = std::thread(&AudioDriverMiniaudio::_run, this);
}

void AudioDriverMiniaudio::close()
{
    if (!thread.joinable()) return;
    state = State::CLOSING;
    state.notify_all();
    thread.join();
    state = State::CLOSED;
}

bool AudioDriverMiniaudio::ready()
{
    state.wait(State::OPENING);
    return state == State::OPEN;
}

AudioDriverMiniaudio::~AudioDriverMiniaudio()
{
    close();
}

/***************/
/**** BUSES ****/
/***************/

void AudioDriverMiniaudio::bus_set_volume(Bus p_bus, float p_volume)
{
    if (ready()) ma_sound_group_set_volume(buses[(size_t)p_bus], p_volume);
}

/****************/
/**** SOUNDS ****/
/****************/

AudioDriverMiniaudio::Sound* AudioDriverMiniaudio::sound_create(const void* p_data, size_t p_size, Bus p_bus)
{
    if (!p_data || !ready()) return nullptr;
    Sound* sound = new Sound;
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, SAMPLE_RATE);
    ma_result result = ma_decoder_init_memory(p_data, p_size, &config, &sound->decoder);
    if (result == MA_SUCCESS) {
        result = ma_sound_init_from_data_source(engine, &sound->decoder, MA_SOUND_FLAG_NO_SPATIALIZATION, buses[(size_t)p_bus], &sound->sound);
        if (result == MA_SUCCESS) return sound;
        ma_decoder_uninit(&sound->decoder);
    }
    log_write("Audio: couldn't load a sound (%s).", ma_result_description(result));
    delete sound;
    return nullptr;
}

void AudioDriverMiniaudio::sound_destroy(Sound* p_sound)
{
    if (!p_sound) return;
    ma_sound_uninit(&p_sound->sound);
    ma_decoder_uninit(&p_sound->decoder);
    delete p_sound;
}

void AudioDriverMiniaudio::sound_play(Sound* p_sound)
{
    if (p_sound) ma_sound_start(&p_sound->sound);
}

void AudioDriverMiniaudio::sound_stop(Sound* p_sound)
{
    if (!p_sound) return;
    ma_sound_stop(&p_sound->sound);
    ma_sound_seek_to_pcm_frame(&p_sound->sound, 0);
}

void AudioDriverMiniaudio::sound_set_volume(Sound* p_sound, float p_volume)
{
    if (p_sound) ma_sound_set_volume(&p_sound->sound, p_volume);
}

bool AudioDriverMiniaudio::sound_playing(const Sound* p_sound) const
{
    return p_sound && ma_sound_is_playing(&p_sound->sound);
}

}
