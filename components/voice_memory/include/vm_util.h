#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace vm {

std::string Trim(const std::string& s);
std::string ToLowerAscii(const std::string& s);
bool ContainsNoCase(const std::string& haystack, const std::string& needle);
bool EqualsNoCase(const std::string& a, const std::string& b);

// "a, b,c" -> {"a","b","c"}，忽略空白项
std::vector<std::string> SplitCsv(const std::string& s);
std::string JoinCsv(const std::vector<std::string>& items);

// 按空白及中英文标点拆分查询词，保留较长的中文片段
std::vector<std::string> SplitQuery(const std::string& s);

bool Contains(const std::vector<std::string>& items, const std::string& value);

// 生成短 ID，格式: <prefix>_<8位十六进制>
std::string MakeId(const std::string& prefix);

// 设备端可注入硬件随机数，提升重启后的 ID 唯一性
void SetRandomSeed(uint32_t seed);

}  // namespace vm
