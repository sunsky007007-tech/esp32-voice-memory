#pragma once

#include <string>

namespace vm {

struct DateTime {
    int year = 1970;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

// 解析 "YYYY-MM-DD"
bool ParseDate(const std::string& text, DateTime& out);
// 解析 "HH:MM" 或 "HH:MM:SS"
bool ParseTime(const std::string& text, DateTime& out);
// 解析 "YYYY-MM-DDTHH:MM:SS" / "YYYY-MM-DD HH:MM" / "YYYY-MM-DD"
bool ParseIso(const std::string& text, DateTime& out);

std::string FormatIso(const DateTime& dt);     // 2026-12-03T15:00:00
std::string FormatDate(const DateTime& dt);    // 2026-12-03
std::string FormatTime(const DateTime& dt);    // 15:00
std::string FormatMonth(const DateTime& dt);   // 2026-12
std::string FormatClock(const DateTime& dt);   // 15:00
std::string FormatWeekdayCn(const DateTime& dt);  // 周三

int DaysInMonth(int year, int month);
int Weekday(int year, int month, int day);  // 0=周日 .. 6=周六

long long DaysFromCivil(int year, int month, int day);
DateTime CivilFromDays(long long days);

DateTime AddDays(const DateTime& dt, int days);
DateTime AddMinutes(const DateTime& dt, int minutes);
DateTime AddMonths(const DateTime& dt, int months);

int Compare(const DateTime& a, const DateTime& b);
bool SameDate(const DateTime& a, const DateTime& b);
bool DateInRange(const DateTime& date, const DateTime& from, const DateTime& to);

// 设备与主机共用的时间源
class Clock {
  public:
    virtual ~Clock() = default;
    virtual DateTime Now() const = 0;
};

}  // namespace vm
