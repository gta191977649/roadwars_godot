#pragma once
#include "platform/godot/extension/engine_audio_adapter.hpp"
#include <memory>
#include <optional>
#include <map>

namespace roadwars {
// Native playback only. Portable reconstruction decides all sound triggers and levels.
class SfxAudioAdapter {
  public:
    explicit SfxAudioAdapter(godot::Node& owner) : owner_(owner) {}
    void prepare_tire_sample(const std::string& path, const WavePcm& sample);
    void set_tire_sample(const std::string& path);
    void submit_tire(const EngineAudioCommand& command);
    void play_one_shot(const WavePcm& sample, const EngineAudioCommand& command,
                       std::string_view name, std::uint32_t extra_repeats = 0,
                       bool spatial = false, std::optional<std::size_t> sample_id = {});
    godot::Ref<godot::AudioStreamWAV> prepare_sample(std::size_t id, const WavePcm&, std::uint32_t repeats);
    void reserve_voice(std::string_view name, bool spatial);
    void reap_finished();
    void reset();
    void set_paused(bool paused);
    bool tire_playing() const;
    double tire_playback_position() const;
    std::size_t playing_one_shots() const;
    std::uint64_t one_shots_started() const { return one_shots_started_; }

  private:
    godot::Node& owner_;
    std::unique_ptr<EngineAudioAdapter> tire_;
    std::map<std::pair<std::size_t, std::uint32_t>, godot::Ref<godot::AudioStreamWAV>> samples_;
    std::map<std::string, godot::Ref<godot::AudioStreamWAV>> tire_samples_;
    struct OneShot {
        std::unique_ptr<EngineAudioAdapter> voice;
        bool reusable{}, spatial{}, idle{};
    };
    std::vector<OneShot> one_shots_;
    std::uint64_t one_shots_started_{};
};
} // namespace roadwars
