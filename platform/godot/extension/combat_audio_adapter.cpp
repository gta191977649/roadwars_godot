#include "platform/godot/extension/combat_audio_adapter.hpp"
#include "game_src/unresolved/race_session.hpp"
#include "game_src/unresolved/vehicle_combat.hpp"
namespace roadwars {
CombatAudioAdapter::CombatAudioAdapter(godot::Node& owner, const RaceSession& session)
    : owner_(owner), resources_(session.audio_resources()), effects_(owner) {
    for (std::size_t i = 0; i < session.racers().size(); ++i)
        effects_.reserve_voice("OriginalCombatVoice_" + std::to_string(i), true);
    effects_.reserve_voice("OriginalCombatAnnouncement", false);
    const auto reserve = [&](std::size_t key, CombatSample sample) {
        loops_.emplace(key, Voice{sample, std::make_unique<EngineAudioAdapter>(
            owner, resources_.samples[static_cast<std::size_t>(sample)], true,
            "OriginalCombatLoop_" + std::to_string(key), true)});
    };
    std::optional<CombatAudioEvent> oil;
    combat_audio_event(CombatAudioCue::accepted_fire, "Oil Slick", {}, oil);
    for (std::size_t i = 0; i < resources_.samples.size(); ++i) {
        const auto sample = static_cast<CombatSample>(i);
        if (sample != CombatSample::fire && sample != CombatSample::nitrous && sample != CombatSample::jammer)
            effects_.prepare_sample(i, resources_.samples[i],
                                    oil && oil->sample == sample ? oil->original_play_count : 0);
    }
    reserve(0, CombatSample::fire);
    reserve(1, CombatSample::nitrous);
    for (std::size_t i = 0; i < session.racers().size(); ++i) {
        const auto* combat = session.racers()[i].vehicle->combat();
        if (combat) {
            const auto rear = combat->slot(WeaponSlot::rear);
            if (rear.descriptor && rear.descriptor->name == "Missile Jammer")
                reserve(2 + i, CombatSample::jammer);
        }
    }
}
Result CombatAudioAdapter::submit_one_shot(const CombatAudioCommand& command) {
    const auto index = static_cast<std::size_t>(command.sample);
    if (index >= resources_.samples.size() || command.original_play_count < 0)
        return Result::invalid_argument;
    effects_.play_one_shot(resources_.samples[index], command.voice, "OriginalCombatVoice",
                           static_cast<std::uint32_t>(command.original_play_count),
                           command.spatial, index);
    return Result::ok;
}
Result CombatAudioAdapter::submit_loop(std::size_t key, const CombatAudioCommand& command) {
    const auto index = static_cast<std::size_t>(command.sample);
    if (index >= resources_.samples.size())
        return Result::invalid_argument;
    auto found = loops_.find(key);
    if (found == loops_.end() || found->second.sample != command.sample) {
        if (command.voice.action != EngineVoiceAction::start)
            return Result::ok;
        Voice voice{command.sample,
                    std::make_unique<EngineAudioAdapter>(
                        owner_, resources_.samples[index], true,
                        "OriginalCombatLoop_" + std::to_string(key), command.spatial)};
        found = loops_.insert_or_assign(key, std::move(voice)).first;
    }
    found->second.adapter->submit(command.voice);
    return Result::ok;
}
bool CombatAudioAdapter::loop_alive(std::size_t key) const {
    const auto found = loops_.find(key);
    return found != loops_.end() && found->second.adapter->playing();
}
void CombatAudioAdapter::set_paused(bool paused) {
    effects_.set_paused(paused);
    for (auto& [key, voice] : loops_)
        voice.adapter->set_paused(paused);
}
void CombatAudioAdapter::reset() {
    effects_.reset();
    EngineAudioCommand stop;
    stop.action = EngineVoiceAction::stop;
    for (auto& [key, voice] : loops_)
        voice.adapter->submit(stop);
}
} // namespace roadwars
