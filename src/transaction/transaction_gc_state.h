#pragma once

#include "common/common.h"
#include "record/rm_defs.h"

#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

struct TransactionRetiredTuple {
    std::string tab_name;
    Rid rid;
};

struct TransactionRetiredBatch {
    timestamp_t commit_ts{INVALID_TS};
    std::vector<TransactionRetiredTuple> tuples;
};

struct TransactionGcState {
    std::mutex run_mutex;
    std::mutex queue_mutex;
    std::deque<TransactionRetiredBatch> retired_batches;
    std::atomic<size_t> retired_tuple_count{0};
    std::deque<txn_id_t> finished_transactions;
};
