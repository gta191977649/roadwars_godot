#include "game_src/unresolved/race_frontend.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <numbers>

namespace roadwars {
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:004619ad
Result load_race_time_records(ResourceStore& resources, std::string_view track,
                              RaceTimeRecords& output) {
    Configuration config;
    const auto loaded = config.load(resources, "Tracks/" + std::string(track) + "/User.txt");
    if (loaded == Result::not_found) {
        output = {};
        return Result::ok;
    }
    if (loaded != Result::ok)
        return loaded;
    RaceTimeRecords records;
    for (const auto& [section, record] :
         {std::pair{"BESTLAP", &records.best_lap}, std::pair{"BESTTIME", &records.best_total}}) {
        if (config.number(section, "TIME(SECONDS)", record->seconds) != Result::ok ||
            !std::isfinite(record->seconds) || record->seconds < 0 || record->seconds > 10000000)
            return Result::invalid_argument;
        if (record->seconds != 0) {
            record->user = config.value(section, "USER");
            record->character = config.value(section, "CHARACTER");
        }
    }
    output = std::move(records);
    return Result::ok;
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00461505
std::string format_race_time(float seconds, std::string_view no_record) {
    if (!std::isfinite(seconds) || seconds <= 0 || seconds > 100000000)
        return std::string(no_record);
    const auto whole = static_cast<int>(seconds);
    const auto two_digits = [](int value) {
        return (value < 10 ? "0" : "") + std::to_string(value);
    };
    // Native formatting truncates each digit independently, rather than rounding.
    const double time = seconds;
    const auto tenths = static_cast<int>(10 * (time - std::floor(time)));
    // 00461672 stores the x87 product as double, without rounding it back to float.
    const double scaled = time * 10.0;
    const auto hundredths = static_cast<int>(10 * (scaled - std::floor(scaled)));
    return two_digits(whole / 60) + "'" + two_digits(whole % 60) + "''" + std::to_string(tenths) +
           std::to_string(hundredths);
}
// RE: 93b4e4c301a5694b55e16977c2e52f4971bd9089659e3d58617c8af2368436c8:function:00489fbb
Result race_lap_summary(const FrontendRacer& racer, int total_laps, RaceLapSummary& output) {
    if (total_laps < 1 || total_laps > 10 || racer.completed_laps < 0)
        return Result::invalid_argument;
    RaceLapSummary result;
    result.best_lap = racer.lap_times[0];
    for (int lap = 0; lap < total_laps; ++lap) {
        const float time = racer.lap_times[lap];
        if (!std::isfinite(time) || time < 0 || time > 1000000)
            return Result::invalid_argument;
        result.total += time;
        if (lap < racer.completed_laps)
            result.best_lap = std::min(result.best_lap, time);
    }
    result.total_dnf = !racer.finished && racer.eliminated;
    result.best_dnf = result.total_dnf && racer.completed_laps == 0;
    output = result;
    return Result::ok;
}
} // namespace roadwars
