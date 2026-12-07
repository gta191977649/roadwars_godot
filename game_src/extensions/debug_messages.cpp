#include "game_src/extensions/debug_messages.hpp"
#include <algorithm>
namespace roadwars::extensions {
void DebugMessages::append(std::string_view text, bool error) {
    if (text.empty())
        return;
    std::lock_guard lock(mutex_);
    DebugMessage message{std::string(text.substr(0, 65536)), error};
    pending_.push_back(message);
    history_.push_back(std::move(message));
    if (pending_.size() > 4096)
        pending_.pop_front();
    if (history_.size() > 4096)
        history_.pop_front();
    ++count_;
}
std::deque<DebugMessage> DebugMessages::drain() {
    std::lock_guard lock(mutex_);
    std::deque<DebugMessage> result;
    result.swap(pending_);
    return result;
}
bool DebugMessages::contains(std::string_view text) const {
    std::lock_guard lock(mutex_);
    return std::any_of(history_.begin(), history_.end(),
                       [&](const auto& m) { return m.text.find(text) != std::string::npos; });
}
std::uint64_t DebugMessages::count() const {
    std::lock_guard lock(mutex_);
    return count_;
}
} // namespace roadwars::extensions
