#pragma once

#include "common/exception.h"
#include "transaction.h"

#include <array>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <utility>

class TransactionRegistry {
   public:
    using Map = std::unordered_map<txn_id_t, Transaction *>;
    static constexpr size_t kShardCount = 32;

    class AllView {
       public:
        Transaction *Find(txn_id_t txn_id) const { return registry_->FindUnlocked(txn_id); }

        bool Erase(txn_id_t txn_id) {
            Map &map = registry_->shards_[registry_->ShardIndex(txn_id)].transactions;
            return map.erase(txn_id) != 0;
        }

        size_t Size() const {
            size_t size = 0;
            for (const auto &shard : registry_->shards_) {
                size += shard.transactions.size();
            }
            return size;
        }

        template <typename Fn>
        void ForEach(Fn &&fn) const {
            for (const auto &shard : registry_->shards_) {
                for (const auto &entry : shard.transactions) {
                    fn(entry.first, entry.second);
                }
            }
        }

       private:
        friend class TransactionRegistry;
        explicit AllView(TransactionRegistry *registry) : registry_(registry) {}
        TransactionRegistry *registry_;
    };

    TransactionRegistry() = default;
    TransactionRegistry(const TransactionRegistry &) = delete;
    TransactionRegistry &operator=(const TransactionRegistry &) = delete;

    ~TransactionRegistry() {
        std::unique_lock<std::shared_mutex> all_lock(all_latch_);
        for (auto &shard : shards_) {
            for (auto &entry : shard.transactions) {
                delete entry.second;
            }
        }
    }

    void Insert(Transaction *txn) {
        if (txn == nullptr) {
            throw InternalError("Cannot register a null transaction");
        }
        std::shared_lock<std::shared_mutex> all_lock(all_latch_);
        auto &shard = shards_[ShardIndex(txn->get_transaction_id())];
        std::unique_lock<std::shared_mutex> lock(shard.mutex);
        auto [iter, inserted] = shard.transactions.emplace(txn->get_transaction_id(), txn);
        if (!inserted && iter->second != txn) {
            throw InternalError("Transaction id is already registered");
        }
        iter->second = txn;
    }

    Transaction *GetThreadOwned(txn_id_t txn_id) const {
        if (txn_id == INVALID_TXN_ID) {
            return nullptr;
        }
        std::shared_lock<std::shared_mutex> all_lock(all_latch_);
        const auto &shard = shards_[ShardIndex(txn_id)];
        std::shared_lock<std::shared_mutex> lock(shard.mutex);
        auto iter = shard.transactions.find(txn_id);
        if (iter == shard.transactions.end() || iter->second == nullptr) {
            throw InternalError("Transaction is not registered");
        }
        Transaction *txn = iter->second;
        if (txn->get_thread_id() != std::this_thread::get_id()) {
            throw InternalError("Transaction belongs to a different thread");
        }
        return txn;
    }

    size_t Size() const {
        std::shared_lock<std::shared_mutex> all_lock(all_latch_);
        std::array<std::shared_lock<std::shared_mutex>, kShardCount> shard_locks;
        size_t size = 0;
        for (size_t i = 0; i < kShardCount; ++i) {
            shard_locks[i] = std::shared_lock<std::shared_mutex>(shards_[i].mutex);
            size += shards_[i].transactions.size();
        }
        return size;
    }

    template <typename Fn>
    decltype(auto) WithAllShared(Fn &&fn) const {
        std::shared_lock<std::shared_mutex> all_lock(all_latch_);
        std::array<std::shared_lock<std::shared_mutex>, kShardCount> shard_locks;
        for (size_t i = 0; i < kShardCount; ++i) {
            shard_locks[i] = std::shared_lock<std::shared_mutex>(shards_[i].mutex);
        }
        return std::forward<Fn>(fn)(AllView(const_cast<TransactionRegistry *>(this)));
    }

    template <typename Fn>
    decltype(auto) WithAllExclusive(Fn &&fn) {
        std::unique_lock<std::shared_mutex> all_lock(all_latch_);
        return std::forward<Fn>(fn)(AllView(this));
    }

    template <typename Fn>
    decltype(auto) WithTransactionShared(txn_id_t txn_id, Fn &&fn) const {
        std::shared_lock<std::shared_mutex> all_lock(all_latch_);
        const auto &shard = shards_[ShardIndex(txn_id)];
        std::shared_lock<std::shared_mutex> lock(shard.mutex);
        auto iter = shard.transactions.find(txn_id);
        return std::forward<Fn>(fn)(iter == shard.transactions.end() ? nullptr : iter->second);
    }

   private:
    struct alignas(64) Shard {
        mutable std::shared_mutex mutex;
        Map transactions;
    };

    size_t ShardIndex(txn_id_t txn_id) const {
        return std::hash<txn_id_t>{}(txn_id) % kShardCount;
    }

    Transaction *FindUnlocked(txn_id_t txn_id) const {
        const auto &map = shards_[ShardIndex(txn_id)].transactions;
        auto iter = map.find(txn_id);
        return iter == map.end() ? nullptr : iter->second;
    }

    mutable std::shared_mutex all_latch_;
    std::array<Shard, kShardCount> shards_;
};
