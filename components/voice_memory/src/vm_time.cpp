#include "vm_time.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace vm {
namespace {

bool ValidDate(int y, int m, int d) {
    if (y < 1900 || y > 2200 || m < 1 || m > 12 || d < 1) {
        return false;
    }
    return d <= DaysInMonth(y, m);
}

}  // namespace

bool ParseDate(const std::string& text, DateTime& out) {
    int y = 0, m = 0, d = 0;
    char tail = 0;
    if (std::sscanf(text.c_str(), "%d-%d-%d%c", &y, &m, &d, &tail) != 3) {
        return false;
    }
    if (!ValidDate(y, m, d)) {
        return false;
    }
    out.year = y;
    out.month = m;
    out.day = d;
    out.hour = out.minute = out.second = 0;
    return true;
}

bool ParseTime(const std::string& text, DateTime& out) {
    int h = -1, mi = -1, s = 0;
    char extra = 0;
    int n = std::sscanf(text.c_str(), "%d:%d:%d%c", &h, &mi, &s, &extra);
    if (n != 2 && n != 3) {
        return false;
    }
    if (h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59) {
        return false;
    }
    out.hour = h;
    out.minute = mi;
    out.second = s;
    return true;
}

bool ParseIso(const std::string& text, DateTime& out) {
    std::string value = text;
    if (!value.empty() && value.back() == 'Z') {
        value.pop_back();
    }
    if (value.size() < 10) {
        return false;
    }
    DateTime date;
    if (!ParseDate(value.substr(0, 10), date)) {
        return false;
    }
    out = date;
    if (value.size() == 10) {
        return true;
    }
    if (value[10] != 'T' && value[10] != ' ') {
        return false;
    }
    DateTime time;
    std::string rest = value.substr(11);
    if (rest.size() > 8) {
        rest = rest.substr(0, 8);
    }
    if (rest.size() < 5) {
        return false;
    }
    if (!ParseTime(rest, time)) {
        return false;
    }
    out.hour = time.hour;
    out.minute = time.minute;
    out.second = time.second;
    return true;
}

std::string FormatIso(const DateTime& dt) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d", dt.year, dt.month, dt.day,
                  dt.hour, dt.minute, dt.second);
    return buf;
}

std::string FormatDate(const DateTime& dt) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", dt.year, dt.month, dt.day);
    return buf;
}

std::string FormatTime(const DateTime& dt) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%02d:%02d", dt.hour, dt.minute);
    return buf;
}

std::string FormatMonth(const DateTime& dt) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%04d-%02d", dt.year, dt.month);
    return buf;
}

std::string FormatClock(const DateTime& dt) {
    return FormatTime(dt);
}

std::string FormatWeekdayCn(const DateTime& dt) {
    static const char* kNames[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    return kNames[Weekday(dt.year, dt.month, dt.day) % 7];
}

int DaysInMonth(int year, int month) {
    static const int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && ((year % 4 == 0 && year % 100 != 0) || year % 400 == 0)) {
        return 29;
    }
    return kDays[month - 1];
}

int Weekday(int year, int month, int day) {
    // 1970-01-01 是周四
    long long days = DaysFromCivil(year, month, day);
    int wd = (int)((days + 4) % 7);
    return wd < 0 ? wd + 7 : wd;
}

long long DaysFromCivil(int year, int month, int day) {
    long long y = year;
    y -= month <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned mp = (unsigned)(month + (month > 2 ? -3 : 9));
    const unsigned doy = (153 * mp + 2) / 5 + (unsigned)day - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

DateTime CivilFromDays(long long z) {
    z += 719468;
    const long long era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const long long y = (long long)yoe + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp + (mp < 10 ? 3 : -9);
    DateTime out;
    out.year = (int)(y + (m <= 2));
    out.month = (int)m;
    out.day = (int)d;
    out.hour = out.minute = out.second = 0;
    return out;
}

DateTime AddDays(const DateTime& dt, int days) {
    DateTime out = CivilFromDays(DaysFromCivil(dt.year, dt.month, dt.day) + days);
    out.hour = dt.hour;
    out.minute = dt.minute;
    out.second = dt.second;
    return out;
}

DateTime AddMinutes(const DateTime& dt, int minutes) {
    long long total = DaysFromCivil(dt.year, dt.month, dt.day) * 1440 + dt.hour * 60 + dt.minute +
                      minutes;
    long long days = total / 1440;
    int rem = (int)(total % 1440);
    if (rem < 0) {
        rem += 1440;
        --days;
    }
    DateTime out = CivilFromDays(days);
    out.hour = rem / 60;
    out.minute = rem % 60;
    out.second = dt.second;
    return out;
}

DateTime AddMonths(const DateTime& dt, int months) {
    int total = (dt.year * 12 + (dt.month - 1)) + months;
    int year = total / 12;
    int month = total % 12;
    if (month < 0) {
        month += 12;
        --year;
    }
    DateTime out = dt;
    out.year = year;
    out.month = month + 1;
    int max_day = DaysInMonth(out.year, out.month);
    if (out.day > max_day) {
        out.day = max_day;
    }
    return out;
}

int Compare(const DateTime& a, const DateTime& b) {
    long long da = DaysFromCivil(a.year, a.month, a.day) * 86400LL + a.hour * 3600 + a.minute * 60 +
                   a.second;
    long long db = DaysFromCivil(b.year, b.month, b.day) * 86400LL + b.hour * 3600 + b.minute * 60 +
                   b.second;
    if (da < db) {
        return -1;
    }
    if (da > db) {
        return 1;
    }
    return 0;
}

bool SameDate(const DateTime& a, const DateTime& b) {
    return a.year == b.year && a.month == b.month && a.day == b.day;
}

bool DateInRange(const DateTime& date, const DateTime& from, const DateTime& to) {
    long long d = DaysFromCivil(date.year, date.month, date.day);
    long long f = DaysFromCivil(from.year, from.month, from.day);
    long long t = DaysFromCivil(to.year, to.month, to.day);
    return d >= f && d <= t;
}

}  // namespace vm
