#include "platform/godot/extension/sfx_audio_adapter.hpp"
#include <algorithm>
#include <limits>
#include <stdexcept>

namespace roadwars {
void SfxAudioAdapter::prepare_tire_sample(const std::string& path, const WavePcm& sample) {
    tire_samples_.emplace(path, EngineAudioAdapter::prepare_stream(sample, true));
    if (!tire_)
        tire_ = std::make_unique<EngineAudioAdapter>(owner_, "OriginalTireSkidVoice", true);
}
void SfxAudioAdapter::set_tire_sample(const std::string& path) {
    tire_->set_stream(tire_samples_.at(path));
}
void SfxAudioAdapter::submit_tire(const EngineAudioCommand& command) {
    if (tire_)
        tire_->submit(command);
}
godot::Ref<godot::AudioStreamWAV> SfxAudioAdapter::prepare_sample(
    std::size_t id, const WavePcm& sample, std::uint32_t repeats) {
    auto& stream = samples_[{id, repeats}];
    if (stream.is_null())
        stream = EngineAudioAdapter::prepare_stream(sample, false, repeats);
    return stream;
}
void SfxAudioAdapter::play_one_shot(const WavePcm& sample, const EngineAudioCommand& command,
                                    std::string_view name, std::uint32_t extra_repeats,
                                    bool spatial, std::optional<std::size_t> sample_id) {
    if (command.action != EngineVoiceAction::start)
        return;
    godot::Ref<godot::AudioStreamWAV> stream;
    if (sample_id) {
        stream = prepare_sample(*sample_id, sample, extra_repeats);
        for (auto& slot : one_shots_) {
            if (slot.idle && slot.reusable && slot.spatial == spatial) {
                slot.voice->set_stream(stream);
                slot.idle = false;
                slot.voice->submit(command);
                ++one_shots_started_;
                return;
            }
        }
    } else {
        stream = EngineAudioAdapter::prepare_stream(sample, false, extra_repeats);
    }
    auto voice = std::make_unique<EngineAudioAdapter>(
        owner_, std::string(name) + "_" + std::to_string(one_shots_started_), spatial);
    voice->set_stream(stream);
    voice->submit(command);
    one_shots_.push_back({std::move(voice), sample_id.has_value(), spatial, false});
    ++one_shots_started_;
}
void SfxAudioAdapter::reserve_voice(std::string_view name, bool spatial) {
    auto voice = std::make_unique<EngineAudioAdapter>(owner_, name, spatial);
    one_shots_.push_back({std::move(voice), true, spatial, true});
}
void SfxAudioAdapter::reap_finished() {
    for (auto& slot : one_shots_)
        if (!slot.idle && !slot.voice->playing())
            slot.idle = true;
    std::erase_if(one_shots_, [](const auto& slot) { return slot.idle && !slot.reusable; });
}
void SfxAudioAdapter::set_paused(bool paused) {
    if (tire_)
        tire_->set_paused(paused);
    for (auto& slot : one_shots_)
        if (!slot.idle)
            slot.voice->set_paused(paused);
}
void SfxAudioAdapter::reset() {
    EngineAudioCommand stop;
    stop.action = EngineVoiceAction::stop;
    if (tire_)
        tire_->submit(stop);
    std::erase_if(one_shots_, [](const auto& slot) { return !slot.reusable; });
    for (auto& slot : one_shots_) {
        slot.voice->submit(stop);
        slot.idle = true;
    }
    one_shots_started_ = 0;
}
bool SfxAudioAdapter::tire_playing() const { return tire_ && tire_->playing(); }
double SfxAudioAdapter::tire_playback_position() const {
    return tire_ ? tire_->playback_position() : 0;
}
std::size_t SfxAudioAdapter::playing_one_shots() const {
    return static_cast<std::size_t>(std::count_if(
        one_shots_.begin(), one_shots_.end(), [](const auto& voice) { return !voice.idle && voice.voice->playing(); }));
}
} // namespace roadwars
