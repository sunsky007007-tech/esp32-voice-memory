#include "vm_clock.h"

#include <sys/time.h>

namespace vm {

bool SystemClock::TimeSynced() {
    return std::time(nullptr) > 1700000000LL;  // 2023-11 之后视为已同步
}

DateTime SystemClock::Now() const {
    std::time_t now = std::time(nullptr);
    struct tm local = {};
    localtime_r(&now, &local);
    DateTime dt;
    dt.year = local.tm_year + 1900;
    dt.month = local.tm_mon + 1;
    dt.day = local.tm_mday;
    dt.hour = local.tm_hour;
    dt.minute = local.tm_min;
    dt.second = local.tm_sec;
    return dt;
}

}  // namespace vm
