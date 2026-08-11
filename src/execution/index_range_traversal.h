#pragma once

#include <cstring>
#include <memory>

#include "common/index_runtime.h"
#include "index/ix.h"

class IndexRangeTraversal {
   public:
    IndexRangeTraversal() = default;
    IndexRangeTraversal(IxIndexHandle *index, const rmdb::IndexRangeSpec *range) {
        bind(index, range);
    }

    void bind(IxIndexHandle *index, const rmdb::IndexRangeSpec *range) {
        index_ = index;
        range_ = range;
    }

    std::unique_ptr<IxScan> open_scan() const {
        if (index_ == nullptr || range_ == nullptr) {
            return nullptr;
        }
        return index_->create_scan(lookup_bound(range_->lower_lookup, range_->lower_key),
                                   lookup_bound(range_->upper_lookup, range_->upper_key));
    }

    bool matches_prefix(const char *key) const {
        return range_ != nullptr &&
               (range_->scan_prefix_len <= 0 ||
                std::memcmp(key, range_->lower_key.data(), range_->scan_prefix_len) == 0);
    }

   private:
    Iid lookup_bound(rmdb::IndexBoundLookup lookup, const std::string &key) const {
        switch (lookup) {
            case rmdb::IndexBoundLookup::LeafBegin: return index_->leaf_begin();
            case rmdb::IndexBoundLookup::LowerBound: return index_->lower_bound(key.data());
            case rmdb::IndexBoundLookup::UpperBound: return index_->upper_bound(key.data());
            case rmdb::IndexBoundLookup::LeafEnd: return index_->leaf_end();
        }
        return index_->leaf_end();
    }

    IxIndexHandle *index_{nullptr};
    const rmdb::IndexRangeSpec *range_{nullptr};
};
