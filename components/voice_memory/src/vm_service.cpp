#include "vm_service.h"

#include <cstdio>

#include "vm_util.h"

namespace vm {
namespace {

std::string Utf8Truncate(const std::string& text, size_t max_bytes) {
    if (text.size() <= max_bytes) {
        return text;
    }
    size_t cut = max_bytes;
    while (cut > 0 && ((unsigned char)text[cut] & 0xC0) == 0x80) {
        --cut;
    }
    return text.substr(0, cut) + "…";
}

}  // namespace


Service::Service(Storage& storage, Clock& clock, std::string root)
    : clock_(clock),
      root_(std::move(root)),
      todos_(storage, clock, root_),
      ideas_(storage, clock, root_),
      knowledge_(storage, clock, root_) {
    if (root_.empty()) {
        root_ = "/sdcard";
    }
}

bool Service::Init(std::string& error) {
    if (!todos_.Init(error)) {
        return false;
    }
    if (!ideas_.Init(error)) {
        return false;
    }
    if (!knowledge_.Init(error)) {
        return false;
    }
    return true;
}

std::string Service::SummaryJson(const std::string& date, std::string& error) {
    DateTime day = clock_.Now();
    if (!Trim(date).empty() && !ParseDate(date, day)) {
        error = "date 格式应为 YYYY-MM-DD";
        return "{}";
    }
    std::string day_text = FormatDate(day);

    TodoStats stats;
    if (!todos_.CountDay(day_text, stats, error)) {
        return "{}";
    }
    std::vector<Idea> idea_items;
    ideas_.List("", "active", 1000, idea_items, error);
    std::vector<Todo> upcoming;
    todos_.Upcoming(24 * 60, upcoming, error);
    if (upcoming.size() > 5) {
        upcoming.resize(5);
    }

    cJSON* root = cJSON_CreateObject();
    AddString(root, "date", day_text);
    cJSON* todo_json = cJSON_AddObjectToObject(root, "todos");
    AddInt(todo_json, "total", stats.total);
    AddInt(todo_json, "completed", stats.completed);
    AddInt(todo_json, "pending", stats.pending);
    AddInt(root, "active_ideas", (int)idea_items.size());
    AddInt(root, "knowledge_count", knowledge_.Count());
    cJSON* upcoming_json = cJSON_AddArrayToObject(root, "upcoming");
    for (const auto& item : upcoming) {
        cJSON* entry = cJSON_CreateObject();
        AddString(entry, "id", item.id);
        AddString(entry, "title", item.title);
        AddString(entry, "dtstart", item.dtstart);
        AddString(entry, "status", item.status);
        cJSON_AddItemToArray(upcoming_json, entry);
    }
    std::string out = PrintJson(root);
    cJSON_Delete(root);
    return out;
}

bool Service::Backup(std::string& error) {
    return todos_.Backup(error);
}

std::string Service::ExportJson() {
    cJSON* root = cJSON_CreateObject();
    cJSON* todos_json = cJSON_Parse(todos_.ExportJson().c_str());
    if (todos_json != nullptr) {
        cJSON_AddItemToObject(root, "todos", todos_json);
    }
    cJSON* ideas_json = cJSON_Parse(ideas_.ExportJson().c_str());
    if (ideas_json != nullptr) {
        cJSON_AddItemToObject(root, "ideas", ideas_json);
    }
    cJSON* knowledge_json = cJSON_Parse(knowledge_.ExportJson().c_str());
    if (knowledge_json != nullptr) {
        cJSON_AddItemToObject(root, "knowledge", knowledge_json);
    }
    AddString(root, "exported_at", FormatIso(clock_.Now()));
    std::string out = PrintJson(root);
    cJSON_Delete(root);
    return out;
}

std::string Service::StatusCardText(const std::string& date) {
    std::string error;
    DateTime day = clock_.Now();
    if (!Trim(date).empty()) {
        ParseDate(date, day);
    }
    TodoQuery query;
    query.date = FormatDate(day);
    query.status = "pending";
    query.limit = 2;
    std::vector<Todo> items;
    if (!todos_.List(query, items, error)) {
        return "记忆助手\n读取待办失败";
    }

    TodoStats stats;
    todos_.CountDay(FormatDate(day), stats, error);

    // 200x200 墨水屏宽度有限，用短日期并压缩文案，避免逐行折行挤占图标区域
    std::string short_date = FormatDate(day);
    if (short_date.size() > 5) {
        short_date = short_date.substr(5);
    }
    char header[64];
    std::snprintf(header, sizeof(header), "%s %s", short_date.c_str(),
                  FormatWeekdayCn(day).c_str());
    std::string text = std::string(header) + "\n";
    char line[96];
    std::snprintf(line, sizeof(line), "待办 %d / 完成 %d\n", stats.total, stats.completed);
    text += line;
    if (items.empty()) {
        text += "今天没有待办\n";
    } else {
        for (const auto& item : items) {
            DateTime dt;
            ParseIso(item.dtstart, dt);
            bool has_time = item.has_time;
            std::string prefix = has_time ? FormatTime(dt) + " " : "";
            std::string title = Utf8Truncate(item.title, has_time ? 15 : 24);
            text += "□ " + prefix + title + "\n";
        }
    }
    return text;
}

}  // namespace vm
