#include "vm_util.h"

#include <atomic>
#include <chrono>
#include <cstdio>

namespace vm {
namespace {

uint32_t g_seed = 0x9e3779b9u;
std::atomic<uint32_t> g_counter{0};

uint32_t NextRandom() {
    // xorshift32，够用且不依赖平台 RNG
    uint32_t x = g_seed;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_seed = x;
    return x;
}

bool IsSpace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool IsQuerySeparator(unsigned char c) {
    if (IsSpace(c)) {
        return true;
    }
    switch (c) {
        case ',':
        case ';':
        case '.':
        case '?':
        case '!':
        case ':':
        case '/':
        case '\\':
        case '|':
        case '(':
        case ')':
        case '[':
        case ']':
        case '"':
        case '\'':
            return true;
        default:
            return false;
    }
}

// 判断 s[i] 起是否为中文/全角标点，返回占用字节数（0 表示不是）
size_t Utf8PunctLength(const std::string& s, size_t i) {
    if (i + 2 >= s.size()) {
        return 0;
    }
    unsigned char c0 = (unsigned char)s[i];
    unsigned char c1 = (unsigned char)s[i + 1];
    unsigned char c2 = (unsigned char)s[i + 2];
    if (c0 == 0xEF && c1 == 0xBC) {
        if (c2 == 0x8C || c2 == 0x9B || c2 == 0x9A || c2 == 0x81 || c2 == 0x9F || c2 == 0x88 ||
            c2 == 0x89) {
            return 3;  // ，；：！？（） 全角
        }
    }
    if (c0 == 0xE3 && c1 == 0x80 && (c2 == 0x82 || c2 == 0x81)) {
        return 3;  // 。、
    }
    return 0;
}

}  // namespace

std::string Trim(const std::string& s) {
    size_t begin = 0;
    size_t end = s.size();
    while (begin < end && IsSpace((unsigned char)s[begin])) {
        ++begin;
    }
    while (end > begin && IsSpace((unsigned char)s[end - 1])) {
        --end;
    }
    return s.substr(begin, end - begin);
}

std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c - 'A' + 'a');
        }
    }
    return out;
}

bool ContainsNoCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) {
        return false;
    }
    return ToLowerAscii(haystack).find(ToLowerAscii(needle)) != std::string::npos;
}

bool EqualsNoCase(const std::string& a, const std::string& b) {
    return ToLowerAscii(a) == ToLowerAscii(b);
}

std::vector<std::string> SplitCsv(const std::string& s) {
    std::vector<std::string> out;
    std::string current;
    for (size_t i = 0; i < s.size();) {
        size_t punct = Utf8PunctLength(s, i);
        if (punct == 3 && s.compare(i, 3, "，") == 0) {
            std::string item = Trim(current);
            if (!item.empty()) {
                out.push_back(item);
            }
            current.clear();
            i += 3;
            continue;
        }
        char c = s[i];
        if (c == ',' || c == ';') {
            std::string item = Trim(current);
            if (!item.empty()) {
                out.push_back(item);
            }
            current.clear();
        } else {
            current.push_back(c);
        }
        ++i;
    }
    std::string item = Trim(current);
    if (!item.empty()) {
        out.push_back(item);
    }
    return out;
}

std::string JoinCsv(const std::vector<std::string>& items) {
    std::string out;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i != 0) {
            out += ",";
        }
        out += items[i];
    }
    return out;
}

std::vector<std::string> SplitQuery(const std::string& s) {
    std::vector<std::string> out;
    std::string current;
    auto flush = [&]() {
        std::string item = Trim(current);
        if (!item.empty()) {
            out.push_back(item);
        }
        current.clear();
    };
    for (size_t i = 0; i < s.size();) {
        size_t punct = Utf8PunctLength(s, i);
        if (punct != 0) {
            flush();
            i += punct;
            continue;
        }
        unsigned char c = (unsigned char)s[i];
        if (IsQuerySeparator(c)) {
            flush();
        } else {
            current.push_back(s[i]);
        }
        ++i;
    }
    flush();
    return out;
}

bool Contains(const std::vector<std::string>& items, const std::string& value) {
    for (const auto& item : items) {
        if (item == value) {
            return true;
        }
    }
    return false;
}

void SetRandomSeed(uint32_t seed) {
    g_seed = seed == 0 ? 0x9e3779b9u : seed;
}

std::string MakeId(const std::string& prefix) {
    if (g_seed == 0x9e3779b9u) {
        auto now = std::chrono::system_clock::now().time_since_epoch().count();
        g_seed ^= (uint32_t)(now ^ (now >> 32));
    }
    uint32_t r = NextRandom() ^ (g_counter.fetch_add(1) * 2654435761u);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%08x", (unsigned int)r);
    return prefix + "_" + buf;
}

}  // namespace vm
