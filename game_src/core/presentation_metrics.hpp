#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace roadwars {
// Modern diagnostic counters, restricted to the measured presentation paths.
enum class PresentationMetric : std::size_t {
    scratch_allocations, scratch_allocated_bytes, particle_uploads, particle_upload_bytes,
    particle_triangle_bytes, particle_array_submissions, particle_empty_skips,
    transform_submissions, transform_skips, packed_buffer_detaches, count
};
using PresentationCounters =
    std::array<std::uint64_t, static_cast<std::size_t>(PresentationMetric::count)>;
inline thread_local PresentationCounters* active_presentation_counters{};
inline void count_presentation(PresentationMetric metric, std::uint64_t amount = 1) {
    if (active_presentation_counters)
        (*active_presentation_counters)[static_cast<std::size_t>(metric)] += amount;
}
template <class T> struct PresentationAllocator {
    using value_type = T;
    PresentationAllocator() = default;
    template <class U> PresentationAllocator(const PresentationAllocator<U>&) {}
    T* allocate(std::size_t count) {
        auto* result = std::allocator<T>{}.allocate(count);
        count_presentation(PresentationMetric::scratch_allocations);
        count_presentation(PresentationMetric::scratch_allocated_bytes, count * sizeof(T));
        return result;
    }
    void deallocate(T* pointer, std::size_t count) {
        std::allocator<T>{}.deallocate(pointer, count);
    }
    template <class U> bool operator==(const PresentationAllocator<U>&) const { return true; }
};
} // namespace roadwars
