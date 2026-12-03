#pragma once

#include <string>
#include <vector>

namespace vm {

struct Todo {
    std::string id;
    std::string title;
    std::string description;
    std::string status;    // pending / completed / cancelled
    std::string priority;  // low / medium / high
    std::string dtstart;   // ISO 8601 本地时间，如 2026-12-25T15:00:00
    bool has_time = true;
    std::string rrule;  // iCalendar RRULE，空表示不重复
    std::vector<std::string> tags;
    std::string created_at;
    std::string completed_at;
    std::string source;  // voice / web / manual
    std::string original_idea_id;

    // 周期待办的实例状态（仅 rrule 非空时使用）
    std::vector<std::string> completed_dates;  // YYYY-MM-DD
    std::vector<std::string> skipped_dates;    // YYYY-MM-DD

    // 仅用于返回视图，不持久化
    bool is_instance = false;
    std::string instance_id;
    std::string occurrence_date;
};

struct Idea {
    std::string id;
    std::string content;
    std::string category;
    std::vector<std::string> tags;
    std::string status;  // active / converted / archived
    std::string created_at;
    std::string converted_todo_id;
};

struct Knowledge {
    std::string id;
    std::string title;
    std::string content;
    std::string category;      // person / health / recipe / poem / memo / other
    std::string sub_category;
    std::vector<std::string> keywords;
    std::vector<std::string> tags;
    int importance = 3;
    std::string created_at;
    std::string updated_at;
    int access_count = 0;

    // 仅用于搜索结果
    int score = 0;
};

struct TodoQuery {
    std::string date;    // YYYY-MM-DD
    std::string range;   // today / tomorrow / week / month
    std::string status;  // pending / completed / all
    std::string tag;
    int limit = 100;
};

struct TodoDraft {
    std::string title;
    std::string description;
    std::string due_date;   // YYYY-MM-DD
    std::string due_time;   // HH:MM，空表示全天
    std::string rrule;
    std::string priority;
    std::string tags;
    std::string source;
    std::string original_idea_id;
};

struct TodoStats {
    int total = 0;
    int completed = 0;
    int pending = 0;
};

struct KnowledgeDraft {
    std::string title;
    std::string content;
    std::string category;
    std::string sub_category;
    std::string keywords;
    std::string tags;
    int importance = 3;
};

}  // namespace vm
