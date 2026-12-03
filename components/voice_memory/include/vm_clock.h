#pragma once

#include <ctime>

#include "vm_time.h"

namespace vm {

// ESP-IDF 系统时间（SNTP 同步后有效）。未同步时返回 1970，调用方可自行降级。
class SystemClock : public Clock {
  public:
    DateTime Now() const override;
    static bool TimeSynced();
};

}  // namespace vm
