#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace rmdb {

struct WorkloadFeedbackEpochSnapshot {
    uint64_t data_epoch{0};
    uint64_t feedback_generation{0};
};

class WorkloadFeedbackLifecycle {
   public:
    static WorkloadFeedbackLifecycle &Instance() {
        static WorkloadFeedbackLifecycle lifecycle;
        return lifecycle;
    }

    WorkloadFeedbackEpochSnapshot Snapshot() const {
        return WorkloadFeedbackEpochSnapshot{
            data_epoch_.load(std::memory_order_acquire),
            feedback_generation_.load(std::memory_order_acquire),
        };
    }

    void AdvanceDataGeneration() {
        data_epoch_.fetch_add(1, std::memory_order_acq_rel);
        feedback_generation_.fetch_add(1, std::memory_order_acq_rel);
    }

   private:
    WorkloadFeedbackLifecycle() = default;

    std::atomic<uint64_t> data_epoch_{1};
    std::atomic<uint64_t> feedback_generation_{1};
};

inline uint64_t workload_data_epoch() {
    return WorkloadFeedbackLifecycle::Instance().Snapshot().data_epoch;
}

inline uint64_t workload_feedback_generation() {
    return WorkloadFeedbackLifecycle::Instance().Snapshot().feedback_generation;
}

inline void advance_workload_data_generation() {
    WorkloadFeedbackLifecycle::Instance().AdvanceDataGeneration();
}

template <typename Key, typename Payload, typename Hash = std::hash<Key>>
class SynchronizedFeedbackRegistry {
   public:
    using StateMap = std::unordered_map<Key, Payload, Hash>;

    template <typename Fn>
    auto Read(Fn &&fn) const {
        std::lock_guard<std::mutex> guard(mutex_);
        return std::forward<Fn>(fn)(states_);
    }

    template <typename Fn>
    auto Update(Fn &&fn) {
        std::lock_guard<std::mutex> guard(mutex_);
        return std::forward<Fn>(fn)(states_);
    }

    StateMap Snapshot() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return states_;
    }

    void Clear() {
        std::lock_guard<std::mutex> guard(mutex_);
        states_.clear();
    }

   private:
    mutable std::mutex mutex_;
    StateMap states_;
};

}  // namespace rmdb
