#include "vm_json.h"

#include <cstdlib>

namespace vm {

JsonPtr ParseJson(const std::string& text) {
    if (text.empty()) {
        return JsonPtr(nullptr);
    }
    return JsonPtr(cJSON_Parse(text.c_str()));
}

std::string PrintJson(const cJSON* value) {
    if (value == nullptr) {
        return "null";
    }
    char* raw = cJSON_PrintUnformatted(value);
    if (raw == nullptr) {
        return "null";
    }
    std::string out(raw);
    cJSON_free(raw);
    return out;
}

std::string JsonString(const cJSON* object, const char* key, const std::string& fallback) {
    if (object == nullptr) {
        return fallback;
    }
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsString(item) && item->valuestring != nullptr) {
        return item->valuestring;
    }
    return fallback;
}

int JsonInt(const cJSON* object, const char* key, int fallback) {
    if (object == nullptr) {
        return fallback;
    }
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsNumber(item)) {
        return item->valueint;
    }
    return fallback;
}

bool JsonBool(const cJSON* object, const char* key, bool fallback) {
    if (object == nullptr) {
        return fallback;
    }
    const cJSON* item = cJSON_GetObjectItemCaseSensitive(object, key);
    if (cJSON_IsBool(item)) {
        return cJSON_IsTrue(item) != 0;
    }
    return fallback;
}

std::vector<std::string> JsonStringArray(const cJSON* object, const char* key) {
    std::vector<std::string> out;
    if (object == nullptr) {
        return out;
    }
    const cJSON* array = cJSON_GetObjectItemCaseSensitive(object, key);
    if (!cJSON_IsArray(array)) {
        return out;
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, array) {
        if (cJSON_IsString(item) && item->valuestring != nullptr) {
            out.emplace_back(item->valuestring);
        }
    }
    return out;
}

void AddString(cJSON* object, const char* key, const std::string& value) {
    cJSON_AddStringToObject(object, key, value.c_str());
}

void AddInt(cJSON* object, const char* key, int value) {
    cJSON_AddNumberToObject(object, key, value);
}

void AddBool(cJSON* object, const char* key, bool value) {
    cJSON_AddBoolToObject(object, key, value);
}

void AddStringArray(cJSON* object, const char* key, const std::vector<std::string>& values) {
    cJSON* array = cJSON_AddArrayToObject(object, key);
    if (array == nullptr) {
        return;
    }
    for (const auto& value : values) {
        cJSON_AddItemToArray(array, cJSON_CreateString(value.c_str()));
    }
}

}  // namespace vm
