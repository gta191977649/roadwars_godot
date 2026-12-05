#pragma once
#include "game_src/unresolved/engine_audio.hpp"
#include <godot_cpp/classes/audio_stream_player.hpp>
#include <godot_cpp/classes/audio_stream_player3d.hpp>
#include <godot_cpp/classes/audio_stream_wav.hpp>
#include <godot_cpp/classes/node.hpp>

namespace roadwars {
// Native Godot-owned PCM voice, shared by engine loops and original sound effects.
// Spatial voices use the user-authorized Godot distance/panning policy, not a QMDX emulation.
class EngineAudioAdapter {
  public:
    EngineAudioAdapter(godot::Node& owner, const WavePcm& sample, bool loop = true,
                       std::string_view voice_name = "OriginalEngineVoice", bool spatial = false);
    EngineAudioAdapter(godot::Node& owner, std::string_view name, bool spatial);
    static godot::Ref<godot::AudioStreamWAV> prepare_stream(const WavePcm& sample, bool loop,
                                                            std::uint32_t extra_repeats = 0);
    void set_stream(const godot::Ref<godot::AudioStreamWAV>& stream);
    ~EngineAudioAdapter();
    EngineAudioAdapter(const EngineAudioAdapter&) = delete;
    EngineAudioAdapter& operator=(const EngineAudioAdapter&) = delete;
    void submit(const EngineAudioCommand& command);
    bool playing() const;
    double playback_position() const;
    void seek(double seconds);
    void set_paused(bool paused);
    std::uint32_t frequency_hz() const { return frequency_hz_; }
    float linear_gain() const { return linear_gain_; }
    std::uint64_t sample_frames() const { return sample_frames_; }

  private:
    godot::Node& owner_;
    godot::AudioStreamPlayer* player_{};
    godot::AudioStreamPlayer3D* spatial_player_{};
    godot::Ref<godot::AudioStreamWAV> stream_;
    std::uint32_t frequency_hz_{};
    std::uint64_t sample_frames_{};
    float linear_gain_{};
};
} // namespace roadwars
