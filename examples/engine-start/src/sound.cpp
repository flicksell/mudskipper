#include "sound.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <vector>

#include <miniaudio.h>

float loudest_sample_of_tone(double hertz) {
  ma_engine_config settings = ma_engine_config_init();
  settings.noDevice = MA_TRUE;  // leave this out to hear it
  settings.channels = 2;
  settings.sampleRate = 48000;
  ma_engine engine;
  if (ma_engine_init(&settings, &engine) != MA_SUCCESS) throw std::runtime_error("the sound engine does not start");

  const ma_waveform_config wave = ma_waveform_config_init(ma_format_f32, 2, 48000, ma_waveform_type_sine, 0.5, hertz);
  ma_waveform tone;
  ma_sound sound;
  std::vector<float> samples(4800 * 2);
  if (ma_waveform_init(&wave, &tone) == MA_SUCCESS &&
      ma_sound_init_from_data_source(&engine, &tone, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &sound) == MA_SUCCESS) {
    ma_sound_start(&sound);
    ma_engine_read_pcm_frames(&engine, samples.data(), samples.size() / 2, nullptr);
    ma_sound_uninit(&sound);
    ma_waveform_uninit(&tone);
  }
  ma_engine_uninit(&engine);

  float loudest = 0;
  for (const float sample : samples) loudest = std::max(loudest, std::abs(sample));
  return loudest;
}
