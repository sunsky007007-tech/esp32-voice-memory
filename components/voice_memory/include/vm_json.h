#pragma once

#include <memory>
#include <string>
#include <vector>

#include "cJSON.h"

namespace vm {

struct CJsonDeleter {
    void operator()(cJSON* value) const {
        if (value != nullptr) {
            cJSON_Delete(value);
        }
    }
};
using JsonPtr = std::unique_ptr<cJSON, CJsonDeleter>;

JsonPtr ParseJson(const std::string& text);
std::string PrintJson(const cJSON* value);

std::string JsonString(const cJSON* object, const char* key, const std::string& fallback = "");
int JsonInt(const cJSON* object, const char* key, int fallback = 0);
bool JsonBool(const cJSON* object, const char* key, bool fallback = false);
std::vector<std::string> JsonStringArray(const cJSON* object, const char* key);

void AddString(cJSON* object, const char* key, const std::string& value);
void AddInt(cJSON* object, const char* key, int value);
void AddBool(cJSON* object, const char* key, bool value);
void AddStringArray(cJSON* object, const char* key, const std::vector<std::string>& values);

}  // namespace vm
