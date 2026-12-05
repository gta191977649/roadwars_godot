#include "platform/godot/extension/engine_audio_adapter.hpp"
#include "platform/godot/extension/frame_trace.hpp"
#include "platform/godot/rendering/entity_state_bridge.hpp"
#include <cmath>
#include <cstring>
#include <godot_cpp/core/memory.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <stdexcept>
#include <limits>

namespace roadwars {
EngineAudioAdapter::EngineAudioAdapter(godot::Node& owner, const WavePcm& sample, bool loop,
                                       std::string_view voice_name, bool spatial)
    : EngineAudioAdapter(owner, voice_name, spatial) {
    set_stream(prepare_stream(sample, loop));
}
godot::Ref<godot::AudioStreamWAV> EngineAudioAdapter::prepare_stream(
    const WavePcm& sample, bool loop, std::uint32_t extra_repeats) {
    if (!sample.sample_rate || !sample.frame_count() ||
        (sample.bits_per_sample != 8 && sample.bits_per_sample != 16) ||
        (sample.channels != 1 && sample.channels != 2))
        throw std::runtime_error("Original PCM voice is incomplete");
    FrameStageTimer timer(FrameStage::audio);
    godot::Ref<godot::AudioStreamWAV> stream;
    stream.instantiate();
    stream->set_format(sample.bits_per_sample == 16 ? godot::AudioStreamWAV::FORMAT_16_BITS
                                                     : godot::AudioStreamWAV::FORMAT_8_BITS);
    stream->set_mix_rate(static_cast<int>(sample.sample_rate));
    stream->set_stereo(sample.channels == 2);
    godot::PackedByteArray data;
    const std::size_t plays = static_cast<std::size_t>(extra_repeats) + 1;
    if (plays > 33 || sample.frame_count() > std::numeric_limits<int>::max() / plays ||
        sample.data.size() > std::numeric_limits<std::size_t>::max() / plays)
        throw std::runtime_error("Unsupported finite original sound repeat count");
    data.resize(static_cast<int64_t>(sample.data.size() * plays));
    auto* bytes = data.ptrw();
    for (std::size_t i = 0; i < plays; ++i)
        std::memcpy(bytes + i * sample.data.size(), sample.data.data(), sample.data.size());
    if (sample.bits_per_sample == 8)
        for (std::int64_t i = 0; i < data.size(); ++i)
            data[i] ^= 0x80; // WAV unsigned -> Godot signed PCM8.
    stream->set_data(data);
    stream->set_loop_mode(loop ? godot::AudioStreamWAV::LOOP_FORWARD
                                : godot::AudioStreamWAV::LOOP_DISABLED);
    stream->set_loop_begin(0);
    stream->set_loop_end(static_cast<int>(sample.frame_count() * plays));
    return stream;
}
void EngineAudioAdapter::set_stream(const godot::Ref<godot::AudioStreamWAV>& stream) {
    if (stream_ == stream)
        return;
    stream_ = stream;
    sample_frames_ = stream->get_loop_end();
    if (player_)
        player_->set_stream(stream);
    else
        spatial_player_->set_stream(stream);
}
EngineAudioAdapter::EngineAudioAdapter(godot::Node& owner, std::string_view voice_name, bool spatial)
    : owner_(owner) {
    trace_resource(FrameResource::audio_voice, voice_name);
    if (spatial) {
        spatial_player_ = GodotEntityStateBridge::attach<godot::AudioStreamPlayer3D>(
            owner_, godot::String::utf8(voice_name.data(), voice_name.size()));
        spatial_player_->set_max_polyphony(1);
        spatial_player_->set_attenuation_model(
            godot::AudioStreamPlayer3D::ATTENUATION_INVERSE_DISTANCE);
        spatial_player_->set_unit_size(15);
        spatial_player_->set_max_distance(125);
        spatial_player_->set_max_db(0);
        spatial_player_->set_doppler_tracking(
            godot::AudioStreamPlayer3D::DOPPLER_TRACKING_DISABLED);
        spatial_player_->set_process_mode(godot::Node::PROCESS_MODE_PAUSABLE);
    } else {
        player_ = GodotEntityStateBridge::attach<godot::AudioStreamPlayer>(
            owner_, godot::String::utf8(voice_name.data(), voice_name.size()));
        player_->set_max_polyphony(1);
        player_->set_process_mode(godot::Node::PROCESS_MODE_PAUSABLE);
    }
}
EngineAudioAdapter::~EngineAudioAdapter() {
    if (spatial_player_) {
        spatial_player_->stop();
        spatial_player_->set_stream(godot::Ref<godot::AudioStream>());
        owner_.remove_child(spatial_player_);
        memdelete(spatial_player_);
    }
    if (player_) {
        player_->stop();
        player_->set_stream(godot::Ref<godot::AudioStream>());
        owner_.remove_child(player_);
        memdelete(player_);
    }
}
void EngineAudioAdapter::submit(const EngineAudioCommand& command) {
    if (command.action == EngineVoiceAction::stop) {
        if (player_)
            player_->stop();
        else
            spatial_player_->stop();
        return;
    }
    if (command.action == EngineVoiceAction::none)
        return;
    if (spatial_player_)
        spatial_player_->set_global_position(
            {command.position.x, command.position.y, -command.position.z});
    if (command.set_frequency) {
        if (player_)
            player_->set_pitch_scale(command.pitch_scale);
        else
            spatial_player_->set_pitch_scale(command.pitch_scale);
        frequency_hz_ = command.frequency_hz;
    }
    if (command.set_volume) {
        if (player_)
            player_->set_volume_linear(command.linear_gain);
        else {
            spatial_player_->set_volume_linear(command.linear_gain);
            // Inverse-distance gain must not amplify nearby sounds above their
            // portable source gain, including the user's SFX volume setting.
            spatial_player_->set_max_db(
                command.linear_gain > 0 ? 20.f * std::log10(command.linear_gain) : -160.f);
        }
        linear_gain_ = command.linear_gain;
    }
    if (command.action == EngineVoiceAction::start) {
        if (player_)
            player_->play();
        else
            spatial_player_->play();
    }
}
bool EngineAudioAdapter::playing() const {
    return player_ ? player_->is_playing() : spatial_player_ && spatial_player_->is_playing();
}
double EngineAudioAdapter::playback_position() const {
    return player_ ? player_->get_playback_position() : spatial_player_->get_playback_position();
}
void EngineAudioAdapter::set_paused(bool paused) {
    if (player_)
        player_->set_stream_paused(paused);
    else
        spatial_player_->set_stream_paused(paused);
}
void EngineAudioAdapter::seek(double seconds) {
    if (player_)
        player_->seek(seconds);
    else
        spatial_player_->seek(seconds);
}
} // namespace roadwars
