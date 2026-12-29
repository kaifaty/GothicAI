#pragma once

#include <cstddef>
#include <cstdint>

struct ClusterPagePoolStats {
  std::size_t   poolCapacityBytes = 0;
  std::size_t   poolBudgetBytes   = 0;
  std::uint32_t residentPages     = 0;
  std::uint32_t rootPages         = 0;
  std::uint32_t streamingPages    = 0;
  std::uint32_t activeInstances   = 0; // in the last prepared frame, like activePageTasks
  std::uint32_t activePageTasks   = 0;
  std::uint32_t pendingIoRequests = 0;
  std::uint64_t totalUploads      = 0;
  std::uint64_t totalReloads      = 0;
  std::uint64_t totalEvictions    = 0;
  };
