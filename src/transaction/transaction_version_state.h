#pragma once

#include "transaction_version_storage.h"

#include <atomic>
#include <memory>
#include <shared_mutex>
#include <string>
#include <unordered_map>

struct TransactionVersionState {
    using TableMap = std::unordered_map<std::string, std::shared_ptr<TransactionTableVersionInfo>>;

    mutable std::shared_mutex mutex;
    TableMap tables;
    std::atomic<uint64_t> epoch{1};
    inline static std::atomic<uint64_t> next_cache_id{1};
    const uint64_t cache_id{next_cache_id.fetch_add(1, std::memory_order_relaxed)};
};
