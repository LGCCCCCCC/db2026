/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2. */

#include "execution_common.h"

#include <cstring>

namespace {

void copy_value_to_field(const Value &value, const ColMeta &col, char *dest) {
    if (value.raw != nullptr) {
        memcpy(dest, value.raw->data, col.len);
        return;
    }
    if (col.type == TYPE_INT) {
        *reinterpret_cast<int *>(dest) = value.int_val;
    } else if (col.type == TYPE_FLOAT) {
        *reinterpret_cast<float *>(dest) = value.float_val;
    } else {
        memset(dest, 0, col.len);
        memcpy(dest, value.str_val.c_str(), std::min<int>(col.len, value.str_val.size()));
    }
}

void apply_undo_record(const TabMeta *schema, const UndoLog &undo_log, RmRecord *record) {
    if (undo_log.tuple_test_ != nullptr) {
        if (undo_log.tuple_test_->size == record->size) {
            memcpy(record->data, undo_log.tuple_test_->data, record->size);
            return;
        }
        int undo_offset = 0;
        for (size_t i = 0; i < schema->cols.size(); ++i) {
            if (i < undo_log.modified_fields_.size() && undo_log.modified_fields_[i]) {
                const auto &col = schema->cols[i];
                memcpy(record->data + col.offset, undo_log.tuple_test_->data + undo_offset, col.len);
                undo_offset += col.len;
            }
        }
        return;
    }

    size_t value_idx = 0;
    for (size_t i = 0; i < schema->cols.size(); ++i) {
        if (i >= undo_log.modified_fields_.size() || !undo_log.modified_fields_[i]) {
            continue;
        }
        if (value_idx >= undo_log.tuple_.size()) {
            break;
        }
        const auto &col = schema->cols[i];
        copy_value_to_field(undo_log.tuple_[value_idx++], col, record->data + col.offset);
    }
}

}  // namespace

auto ReconstructTuple(const TabMeta *schema, const RmRecord &base_tuple, const TupleMeta &base_meta,
                      const std::vector<UndoLog> &undo_logs) -> std::optional<RmRecord> {
    if (schema == nullptr) {
        return std::nullopt;
    }

    RmRecord reconstructed(base_tuple);
    bool is_deleted = base_meta.is_deleted_;
    for (const auto &undo_log : undo_logs) {
        is_deleted = undo_log.is_deleted_;
        if (!undo_log.is_deleted_) {
            apply_undo_record(schema, undo_log, &reconstructed);
        }
    }
    if (is_deleted) {
        return std::nullopt;
    }
    return reconstructed;
}

auto IsWriteWriteConflict(timestamp_t tuple_ts, Transaction *txn) -> bool {
    if (txn == nullptr || tuple_ts == INVALID_TS) {
        return false;
    }
    if (tuple_ts == txn->get_transaction_id()) {
        return false;
    }
    return tuple_ts > txn->get_start_ts();
}
