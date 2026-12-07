#pragma once
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
namespace roadwars::extensions {
struct DebugMessage {
    std::string text;
    bool error{};
};
class DebugMessages {
  public:
    void append(std::string_view text, bool error = false);
    std::deque<DebugMessage> drain();
    bool contains(std::string_view text) const;
    std::uint64_t count() const;

  private:
    mutable std::mutex mutex_;
    std::deque<DebugMessage> pending_, history_;
    std::uint64_t count_{};
};

} // namespace roadwars::extensions
