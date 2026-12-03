#pragma once

#include <string>
#include <vector>

#include "vm_time.h"

namespace vm {

struct RRule {
    enum Frequency { kNone, kDaily, kWeekly, kMonthly, kYearly };

    Frequency freq = kNone;
    int interval = 1;
    std::vector<int> byday;      // 0=周日 .. 6=周六
    std::vector<int> bymonthday; // 1..31, 负数为倒数
    std::vector<int> bymonth;    // 1..12
    int count = 0;               // 0 表示不限次数
    bool has_until = false;
    DateTime until;
};

// 支持 RRULE: 前缀；支持 FREQ/INTERVAL/BYDAY/BYMONTHDAY/BYMONTH/COUNT/UNTIL
bool ParseRRule(const std::string& text, RRule& out, std::string& error);

// 按天推进的产生器，正确处理 COUNT/UNTIL 与 DTSTART 对齐
class OccurrenceIterator {
  public:
    OccurrenceIterator(const RRule& rule, const DateTime& dtstart);

    // 产出下一次发生时间（保留 dtstart 的时分秒）。无更多时返回 false。
    bool Next(DateTime& out);

    // 跳过早于 after 的发生时间，返回下一次。
    bool NextAfter(const DateTime& after, DateTime& out);

    // 收集 [from, to] 内的所有发生时间（按日期闭区间）。
    std::vector<DateTime> Between(const DateTime& from, const DateTime& to);

  private:
    bool MatchesDate(const DateTime& day) const;

    RRule rule_;
    DateTime dtstart_;
    DateTime start_date_;
    int start_weekday_ = 0;
    long long cursor_days_ = 0;
    long long max_days_ = 36600;  // 100 年保护上限
    int produced_ = 0;
    bool exhausted_ = false;
};

}  // namespace vm
