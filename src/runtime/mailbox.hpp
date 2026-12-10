#pragma once

#include <array>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <type_traits>
#include <utility>

namespace zen::runtime {

template<class Message, std::size_t Capacity>
class Mailbox {
    static_assert(Capacity != 0);
    static_assert(std::is_nothrow_move_constructible_v<Message>);

public:
    enum class Send { Accepted, Full, Closed };

    Send try_send(Message& message) {
        {
            std::lock_guard lock(mutex_);
            if (closed_) return Send::Closed;
            if (size_ == Capacity) return Send::Full;
            slots_[(head_ + size_) % Capacity].emplace(std::move(message));
            ++size_;
        }
        ready_.notify_one();
        return Send::Accepted;
    }

    std::optional<Message> try_receive() {
        std::lock_guard lock(mutex_);
        return take_pending();
    }

    std::optional<Message> wait_receive() {
        std::unique_lock lock(mutex_);
        ready_.wait(lock, [this] { return closed_ || size_ != 0; });
        return take_pending();
    }

    void close() {
        {
            std::lock_guard lock(mutex_);
            closed_ = true;
        }
        ready_.notify_all();
    }

private:
    std::optional<Message> take_pending() {
        if (size_ == 0) return std::nullopt;
        auto message = std::move(slots_[head_]);
        slots_[head_].reset();
        head_ = (head_ + 1) % Capacity;
        --size_;
        return message;
    }

    std::array<std::optional<Message>, Capacity> slots_;
    std::size_t head_ = 0;
    std::size_t size_ = 0;
    bool closed_ = false;
    std::mutex mutex_;
    std::condition_variable ready_;
};

}
