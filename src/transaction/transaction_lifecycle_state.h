#pragma once

#include "common/common.h"
#include "watermark.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <shared_mutex>

struct TransactionLifecycleState {
    std::atomic<txn_id_t> next_txn_id{0};
    std::atomic<timestamp_t> next_timestamp{0};
    std::mutex commit_publish_mutex;
    std::condition_variable commit_publish_cv;
    std::atomic<uint64_t> next_commit_ticket{0};
    uint64_t next_publish_ticket{0};  // protected by commit_publish_mutex
    std::shared_mutex checkpoint_latch;
    mutable std::mutex admission_mutex;
    std::condition_variable admission_cv;
    bool admission_blocked{false};
    size_t active_transaction_count{0};
    std::atomic<timestamp_t> last_commit_ts{0};
    Watermark running_txns{0};
};
