#pragma once

#include "core/transfer/TransferModels.h"

#include <vector>

namespace fluxcopy::transfer {

class AdaptiveScheduler {
public:
    static std::vector<ScheduledUnit> buildSchedule(
        const std::vector<TransferEntry>& entries,
        const SchedulerConfig& config = {});
};

} // namespace fluxcopy::transfer
