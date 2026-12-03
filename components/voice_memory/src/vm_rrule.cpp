#include "vm_rrule.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#include "vm_util.h"

namespace vm {
namespace {

int WeekdayFromCode(const std::string& code) {
    static const char* kCodes[] = {"SU", "MO", "TU", "WE", "TH", "FR", "SA"};
    std::string upper = code;
    for (char& c : upper) {
        c = (char)std::toupper((unsigned char)c);
    }
    // 允许 "2TU" / "-1FR" 这种带序数的写法，取后两位
    if (upper.size() > 2) {
        upper = upper.substr(upper.size() - 2);
    }
    for (int i = 0; i < 7; ++i) {
        if (upper == kCodes[i]) {
            return i;
        }
    }
    return -1;
}

bool ParseIntList(const std::string& text, std::vector<int>& out, int min_value, int max_value) {
    out.clear();
    for (const auto& part : SplitCsv(text)) {
        char* end = nullptr;
        long value = std::strtol(part.c_str(), &end, 10);
        if (end == nullptr || *end != '\0' || value == 0 || value < min_value || value > max_value) {
            return false;
        }
        out.push_back((int)value);
    }
    return !out.empty();
}

bool ParseUntil(const std::string& text, DateTime& out, bool& date_only) {    std::string value = Trim(text);
    date_only = false;
    if (value.size() >= 8 && value[4] != '-') {
        // YYYYMMDD 或 YYYYMMDDTHHMMSSZ
        int y = std::atoi(value.substr(0, 4).c_str());
        int m = std::atoi(value.substr(4, 2).c_str());
        int d = std::atoi(value.substr(6, 2).c_str());
        DateTime dt;
        dt.year = y;
        dt.month = m;
        dt.day = d;
        if (value.size() >= 15 && (value[8] == 'T' || value[8] == 't')) {
            dt.hour = std::atoi(value.substr(9, 2).c_str());
            dt.minute = std::atoi(value.substr(11, 2).c_str());
            dt.second = std::atoi(value.substr(13, 2).c_str());
        } else {
            date_only = true;
            dt.hour = 23;
            dt.minute = 59;
            dt.second = 59;
        }
        if (dt.month < 1 || dt.month > 12 || dt.day < 1 || dt.day > DaysInMonth(dt.year, dt.month)) {
            return false;
        }
        out = dt;
        return true;
    }
    if (!ParseIso(value, out)) {
        return false;
    }
    if (value.size() == 10) {
        date_only = true;
        out.hour = 23;
        out.minute = 59;
        out.second = 59;
    }
    return true;
}

}  // namespace

// RRULE 的各段只用 ';' 分隔，参数内部的逗号（BYDAY=MO,WE）不能被拆开
static std::vector<std::string> SplitParams(const std::string& text) {
    std::vector<std::string> parts;
    std::string current;
    for (char c : text) {
        if (c == ';') {
            parts.push_back(Trim(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    parts.push_back(Trim(current));
    return parts;
}

bool ParseRRule(const std::string& text, RRule& out, std::string& error) {
    out = RRule();
    error.clear();
    std::string value = Trim(text);
    if (value.empty()) {
        return true;
    }
    if (value.size() >= 6 && EqualsNoCase(value.substr(0, 6), "RRULE:")) {
        value = value.substr(6);
    }
    bool has_freq = false;
    bool until_date_only = false;
    for (const auto& raw_part : SplitParams(value)) {
        std::string part = Trim(raw_part);
        if (part.empty()) {
            continue;
        }
        size_t eq = part.find('=');
        if (eq == std::string::npos) {
            error = "RRULE 片段缺少 '=': " + part;
            return false;
        }
        std::string key = part.substr(0, eq);
        std::string val = part.substr(eq + 1);
        for (char& c : key) {
            c = (char)std::toupper((unsigned char)c);
        }
        if (key == "FREQ") {
            std::string freq = val;
            for (char& c : freq) {
                c = (char)std::toupper((unsigned char)c);
            }
            if (freq == "DAILY") {
                out.freq = RRule::kDaily;
            } else if (freq == "WEEKLY") {
                out.freq = RRule::kWeekly;
            } else if (freq == "MONTHLY") {
                out.freq = RRule::kMonthly;
            } else if (freq == "YEARLY") {
                out.freq = RRule::kYearly;
            } else {
                error = "不支持的 RRULE FREQ: " + val;
                return false;
            }
            has_freq = true;
        } else if (key == "INTERVAL") {
            int interval = std::atoi(val.c_str());
            if (interval < 1 || interval > 999) {
                error = "INTERVAL 必须是 1-999 的整数";
                return false;
            }
            out.interval = interval;
        } else if (key == "COUNT") {
            int count = std::atoi(val.c_str());
            if (count < 1) {
                error = "COUNT 必须是正整数";
                return false;
            }
            out.count = count;
        } else if (key == "UNTIL") {
            if (!ParseUntil(val, out.until, until_date_only)) {
                error = "UNTIL 格式无效: " + val;
                return false;
            }
            out.has_until = true;
        } else if (key == "BYDAY") {
            out.byday.clear();
            for (const auto& code : SplitCsv(val)) {
                int wd = WeekdayFromCode(code);
                if (wd < 0) {
                    error = "BYDAY 含无效星期: " + code;
                    return false;
                }
                out.byday.push_back(wd);
            }
            if (out.byday.empty()) {
                error = "BYDAY 不能为空";
                return false;
            }
        } else if (key == "BYMONTHDAY") {
            std::vector<int> days;
            if (!ParseIntList(val, days, -31, 31)) {
                error = "BYMONTHDAY 含无效日期: " + val;
                return false;
            }
            out.bymonthday = days;
        } else if (key == "BYMONTH") {
            std::vector<int> months;
            if (!ParseIntList(val, months, 1, 12)) {
                error = "BYMONTH 含无效月份: " + val;
                return false;
            }
            out.bymonth = months;
        }
        // 未知键（WKST、BYSETPOS 等）忽略，保证向前兼容
    }
    (void)until_date_only;
    if (!has_freq) {
        error = "RRULE 缺少 FREQ";
        return false;
    }
    if (out.interval < 1) {
        out.interval = 1;
    }
    return true;
}

OccurrenceIterator::OccurrenceIterator(const RRule& rule, const DateTime& dtstart)
    : rule_(rule), dtstart_(dtstart) {
    start_date_ = dtstart;
    start_date_.hour = start_date_.minute = start_date_.second = 0;
    start_weekday_ = Weekday(start_date_.year, start_date_.month, start_date_.day);
    cursor_days_ = 0;
    if (rule_.interval < 1) {
        rule_.interval = 1;
    }
}

bool OccurrenceIterator::MatchesDate(const DateTime& day) const {
    long long start = DaysFromCivil(start_date_.year, start_date_.month, start_date_.day);
    long long current = DaysFromCivil(day.year, day.month, day.day);
    long long diff = current - start;
    if (diff < 0) {
        return false;
    }
    const int interval = rule_.interval < 1 ? 1 : rule_.interval;

    auto weekday_ok = [&]() {
        if (rule_.byday.empty()) {
            return true;
        }
        int wd = Weekday(day.year, day.month, day.day);
        return std::find(rule_.byday.begin(), rule_.byday.end(), wd) != rule_.byday.end();
    };
    auto monthday_ok = [&]() {
        if (rule_.bymonthday.empty()) {
            return true;
        }
        int last = DaysInMonth(day.year, day.month);
        for (int md : rule_.bymonthday) {
            int target = md > 0 ? md : last + md + 1;
            if (target == day.day) {
                return true;
            }
        }
        return false;
    };

    switch (rule_.freq) {
        case RRule::kDaily: {
            if (diff % interval != 0) {
                return false;
            }
            if (!rule_.byday.empty() && !weekday_ok()) {
                return false;
            }
            if (!rule_.bymonthday.empty() && !monthday_ok()) {
                return false;
            }
            if (!rule_.bymonth.empty() &&
                std::find(rule_.bymonth.begin(), rule_.bymonth.end(), day.month) ==
                    rule_.bymonth.end()) {
                return false;
            }
            return true;
        }
        case RRule::kWeekly: {
            if ((diff / 7) % interval != 0) {
                return false;
            }
            if (rule_.byday.empty()) {
                return Weekday(day.year, day.month, day.day) == start_weekday_;
            }
            return weekday_ok();
        }
        case RRule::kMonthly: {
            int month_diff = (day.year - start_date_.year) * 12 + (day.month - start_date_.month);
            if (month_diff < 0 || month_diff % interval != 0) {
                return false;
            }
            if (rule_.bymonthday.empty() && rule_.byday.empty()) {
                return day.day == start_date_.day;
            }
            if (!rule_.bymonthday.empty() && !monthday_ok()) {
                return false;
            }
            if (!rule_.byday.empty() && !weekday_ok()) {
                return false;
            }
            return true;
        }
        case RRule::kYearly: {
            int year_diff = day.year - start_date_.year;
            if (year_diff < 0 || year_diff % interval != 0) {
                return false;
            }
            if (!rule_.bymonth.empty() &&
                std::find(rule_.bymonth.begin(), rule_.bymonth.end(), day.month) ==
                    rule_.bymonth.end()) {
                return false;
            }
            if (rule_.bymonth.empty() && day.month != start_date_.month) {
                return false;
            }
            if (rule_.bymonthday.empty()) {
                if (day.day != start_date_.day) {
                    return false;
                }
            } else if (!monthday_ok()) {
                return false;
            }
            if (!rule_.byday.empty() && !weekday_ok()) {
                return false;
            }
            return true;
        }
        case RRule::kNone:
        default:
            return false;
    }
}

bool OccurrenceIterator::Next(DateTime& out) {
    if (exhausted_ || rule_.freq == RRule::kNone) {
        return false;
    }
    while (cursor_days_ <= max_days_) {
        DateTime day = CivilFromDays(DaysFromCivil(start_date_.year, start_date_.month,
                                                   start_date_.day) +
                                     cursor_days_);
        ++cursor_days_;
        if (!MatchesDate(day)) {
            continue;
        }
        day.hour = dtstart_.hour;
        day.minute = dtstart_.minute;
        day.second = dtstart_.second;
        if (rule_.has_until && Compare(day, rule_.until) > 0) {
            exhausted_ = true;
            return false;
        }
        ++produced_;
        if (rule_.count > 0 && produced_ > rule_.count) {
            exhausted_ = true;
            return false;
        }
        out = day;
        return true;
    }
    exhausted_ = true;
    return false;
}

bool OccurrenceIterator::NextAfter(const DateTime& after, DateTime& out) {
    DateTime candidate;
    while (Next(candidate)) {
        if (Compare(candidate, after) > 0) {
            out = candidate;
            return true;
        }
    }
    return false;
}

std::vector<DateTime> OccurrenceIterator::Between(const DateTime& from, const DateTime& to) {
    std::vector<DateTime> occurrences;
    long long from_day = DaysFromCivil(from.year, from.month, from.day);
    long long to_day = DaysFromCivil(to.year, to.month, to.day);
    DateTime candidate;
    while (Next(candidate)) {
        long long day = DaysFromCivil(candidate.year, candidate.month, candidate.day);
        if (day > to_day) {
            break;
        }
        if (day >= from_day) {
            occurrences.push_back(candidate);
        }
    }
    return occurrences;
}

}  // namespace vm
