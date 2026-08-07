/* Copyright (c) 2023 Renmin University of China
RMDB is licensed under Mulan PSL v2.
You can use this software according to the terms and conditions of the Mulan PSL v2.
You may obtain a copy of Mulan PSL v2 at:
        http://license.coscl.org.cn/MulanPSL2
THIS SOFTWARE IS PROVIDED ON AN "AS IS" BASIS, WITHOUT WARRANTIES OF ANY KIND,
EITHER EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO NON-INFRINGEMENT,
MERCHANTABILITY OR FIT FOR A PARTICULAR PURPOSE.
See the Mulan PSL v2 for more details. */

#pragma once

#include <limits>

#include "execution_defs.h"
#include "execution_manager.h"
#include "executor_abstract.h"
#include "index/ix.h"
#include "record/rm_scan.h"
#include "system/sm.h"
#include "transaction/transaction_manager.h"

class SeqScanExecutor : public AbstractExecutor {
   private:
    std::string tab_name_;              // 表的名称
    std::vector<Condition> conds_;      // scan的条件
    RmFileHandle *fh_;                  // 表的数据文件句柄
    std::vector<ColMeta> cols_;         // scan后生成的记录的字段
    size_t len_;                        // scan后生成的每条记录的长度
    std::vector<Condition> fed_conds_;  // 同conds_，两个字段相同

    Rid rid_{INVALID_PAGE_ID, -1};
    std::unique_ptr<RmScan> scan_;
    Rid slot_cursor_{RM_FIRST_RECORD_PAGE, 0};
    int scan_page_count_ = RM_FIRST_RECORD_PAGE;
    int slots_per_page_ = 0;
    bool scan_all_slots_ = false;
    std::unique_ptr<RmRecord> current_;
    std::unique_ptr<RmRecord> first_match_;
    Rid first_match_rid_{INVALID_PAGE_ID, -1};
    size_t matched_count_ = 0;
    size_t predicate_index_ = std::numeric_limits<size_t>::max();
    bool end_ = true;
    bool select_finished_ = false;

    SmManager *sm_manager_;

    void finish_select() {
        if (select_finished_) {
            return;
        }
        select_finished_ = true;
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            context_->txn_mgr_->finish_stream_select(
                context_->txn_, tab_name_, matched_count_, first_match_rid_, first_match_.get());
        }
    }

    void advance_to_next_match() {
        current_.reset();
        while (true) {
            Rid candidate{INVALID_PAGE_ID, -1};
            bool have_candidate = false;
            if (scan_all_slots_) {
                if (slot_cursor_.page_no < scan_page_count_) {
                    candidate = slot_cursor_;
                    ++slot_cursor_.slot_no;
                    if (slot_cursor_.slot_no >= slots_per_page_) {
                        ++slot_cursor_.page_no;
                        slot_cursor_.slot_no = 0;
                    }
                    have_candidate = true;
                }
            } else if (scan_ != nullptr && !scan_->is_end()) {
                candidate = scan_->rid();
                scan_->next();
                have_candidate = true;
            }

            if (!have_candidate) {
                end_ = true;
                finish_select();
                return;
            }

            std::unique_ptr<RmRecord> rec;
            if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
                rec = context_->txn_mgr_->visible_record(context_->txn_, tab_name_, fh_, candidate);
            } else {
                try {
                    rec = fh_->get_record(candidate, context_);
                } catch (RecordNotFoundError &) {
                    rec = nullptr;
                }
            }
            if (rec == nullptr || !eval_conds(cols_, fed_conds_, rec.get())) {
                continue;
            }

            rid_ = candidate;
            current_ = std::move(rec);
            end_ = false;
            ++matched_count_;
            if (matched_count_ == 1) {
                first_match_rid_ = candidate;
                first_match_ = std::make_unique<RmRecord>(*current_);
            } else {
                first_match_.reset();
            }
            if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
                context_->txn_mgr_->record_stream_select_row(context_->txn_, predicate_index_, candidate);
            }
            return;
        }
    }

   public:
    SeqScanExecutor(SmManager *sm_manager, std::string tab_name, std::vector<Condition> conds, Context *context) {
        sm_manager_ = sm_manager;
        tab_name_ = std::move(tab_name);
        conds_ = std::move(conds);
        TabMeta &tab = sm_manager_->db_.get_table(tab_name_);
        fh_ = sm_manager_->fhs_.at(tab_name_).get();
        cols_ = tab.cols;
        len_ = cols_.back().offset + cols_.back().len;

        context_ = context;

        fed_conds_ = conds_;
    }

    void beginTuple() override {
        const auto file_hdr = fh_->get_file_hdr();
        scan_all_slots_ = context_ != nullptr && context_->txn_mgr_ != nullptr;
        if (scan_all_slots_) {
            scan_.reset();
            slot_cursor_ = {RM_FIRST_RECORD_PAGE, 0};
            scan_page_count_ = file_hdr.num_pages;
            slots_per_page_ = file_hdr.num_records_per_page;
        } else {
            scan_ = std::make_unique<RmScan>(fh_);
        }
        current_.reset();
        first_match_.reset();
        first_match_rid_ = {INVALID_PAGE_ID, -1};
        matched_count_ = 0;
        predicate_index_ = std::numeric_limits<size_t>::max();
        end_ = false;
        select_finished_ = false;

        if (context_ != nullptr && context_->txn_mgr_ != nullptr) {
            if (context_->record_select_) {
                predicate_index_ =
                    context_->txn_mgr_->begin_stream_select(context_->txn_, tab_name_, fed_conds_);
            }
        }
        advance_to_next_match();
    }

    void nextTuple() override { advance_to_next_match(); }

    std::unique_ptr<RmRecord> Next() override {
        if (is_end()) {
            return nullptr;
        }
        return std::move(current_);
    }

    bool try_fast_count(size_t *count) override {
        if (context_ != nullptr && context_->txn_mgr_ != nullptr && context_->record_select_) {
            return false;
        }
        size_t matched = 0;
        for (beginTuple(); !is_end(); nextTuple()) {
            ++matched;
        }
        *count = matched;
        return true;
    }

    bool is_end() const override { return end_; }

    size_t tupleLen() const override { return len_; }

    const std::vector<ColMeta> &cols() const override { return cols_; }

    ColMeta get_col_offset(const TabCol &target) override { return *get_col(cols_, target); }

    Rid &rid() override { return rid_; }
};
