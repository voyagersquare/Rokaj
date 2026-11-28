#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <type_traits>

namespace rokaj::dsp
{

template <typename T, std::size_t Capacity>
    requires (Capacity >= 2 && ((Capacity & (Capacity - 1)) == 0))
class SpscQueue
{
public:
    static constexpr std::size_t kMask = Capacity - 1;

    bool push(const T& item) noexcept
    {
        const std::size_t write = writeIndex_.load(std::memory_order_relaxed);
        const std::size_t next = (write + 1) & kMask;
        if (next == readIndex_.load(std::memory_order_acquire))
            return false;

        buffer_[write] = item;
        writeIndex_.store(next, std::memory_order_release);
        return true;
    }

    bool pop(T& outItem) noexcept
    {
        const std::size_t read = readIndex_.load(std::memory_order_relaxed);
        if (read == writeIndex_.load(std::memory_order_acquire))
            return false;

        outItem = buffer_[read];
        readIndex_.store((read + 1) & kMask, std::memory_order_release);
        return true;
    }

    void clear() noexcept
    {
        readIndex_.store(writeIndex_.load(std::memory_order_acquire), std::memory_order_release);
    }

    [[nodiscard]] bool empty() const noexcept
    {
        return readIndex_.load(std::memory_order_acquire) == writeIndex_.load(std::memory_order_acquire);
    }

private:
    std::array<T, Capacity> buffer_ {};
    std::atomic<std::size_t> writeIndex_ { 0 };
    std::atomic<std::size_t> readIndex_ { 0 };
};

} // namespace rokaj::dsp
