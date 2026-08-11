#pragma once

#include <cstdint>

#include "common/catalog_epoch.h"
#include "common/plan_template_cache.h"
#include "common/query_template_cache.h"

namespace rmdb {

struct CatalogEpochSnapshot {
    uint64_t schema_epoch{0};
    uint64_t data_epoch{0};
    uint64_t feedback_generation{0};
};

class CatalogChangeCoordinator {
   public:
    static CatalogChangeCoordinator &Instance() {
        static CatalogChangeCoordinator coordinator;
        return coordinator;
    }

    void PublishSchemaChange() {
        bump_sql_template_schema_epoch();
        advance_catalog_data_epoch();
        clear_query_template_cache();
        clear_plan_template_cache();
    }

    void PublishBulkDataChange() {
        advance_catalog_data_epoch();
        clear_plan_template_cache();
    }

    void PublishStatisticsChange() {
        advance_catalog_data_epoch();
        clear_plan_template_cache();
    }

    CatalogEpochSnapshot Snapshot() const {
        return CatalogEpochSnapshot{
            sql_template_schema_epoch(),
            catalog_data_epoch(),
            catalog_feedback_generation(),
        };
    }

   private:
    CatalogChangeCoordinator() = default;

};

inline void publish_schema_change() {
    CatalogChangeCoordinator::Instance().PublishSchemaChange();
}

inline void publish_bulk_data_change() {
    CatalogChangeCoordinator::Instance().PublishBulkDataChange();
}

inline void publish_statistics_change() {
    CatalogChangeCoordinator::Instance().PublishStatisticsChange();
}

inline CatalogEpochSnapshot catalog_epoch_snapshot() {
    return CatalogChangeCoordinator::Instance().Snapshot();
}

}  // namespace rmdb
