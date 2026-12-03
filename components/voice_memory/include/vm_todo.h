#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "vm_json.h"
#include "vm_rrule.h"
#include "vm_storage.h"
#include "vm_time.h"
#include "vm_types.h"

namespace vm {

class TodoManager {
  public:
    TodoManager(Storage& storage, Clock& clock, std::string root);

    bool Init(std::string& error);

    bool Create(const TodoDraft& draft, Todo& out, std::string& error);
    bool Get(const std::string& id, Todo& out, std::string& error);
    bool List(const TodoQuery& query, std::vector<Todo>& out, std::string& error);
    bool Update(const std::string& id, const TodoDraft& patch, Todo& out, std::string& error);
    // 支持周期实例 ID（base@YYYY-MM-DD）
    bool SetCompleted(const std::string& id, bool completed, Todo& out, std::string& error);
    bool Delete(const std::string& id, std::string& error);

    bool Calendar(const std::string& month, std::string& json, std::string& error);
    bool Upcoming(int minutes, std::vector<Todo>& out, std::string& error);
    bool CountDay(const std::string& date, TodoStats& stats, std::string& error);
    bool Backup(std::string& error);

    // 导出全部待办（含周期定义），供备份/网页导出
    std::string ExportJson();

  private:
    bool ResolveRange(const TodoQuery& query, DateTime& from, DateTime& to, std::string& error);
    std::string TodosDir() const;
    std::string MonthPath(const std::string& month) const;
    std::string RecurringPath() const;
    std::string MonthFromId(const std::string& id) const;

    bool LoadTodos(const std::string& path, std::vector<Todo>& out, bool& exists);
    bool SaveTodos(const std::string& path, const std::vector<Todo>& todos, const std::string& month);
    bool LoadRecurring(std::vector<Todo>& out);
    bool SaveRecurring(const std::vector<Todo>& todos);

    bool FindBase(const std::string& id, Todo& out, bool& recurring, std::string& month);
    bool SaveBase(const Todo& todo, bool recurring, const std::string& month, std::string& error);
    bool RemoveBase(const std::string& id, bool recurring, const std::string& month,
                    std::string& error);

    static bool SplitInstanceId(const std::string& id, std::string& base_id, std::string& date);
    static Todo MakeInstance(const Todo& base, const std::string& date);
    static bool InstanceCompleted(const Todo& base, const std::string& date);

    Storage& storage_;
    Clock& clock_;
    std::string root_;
    std::recursive_mutex mutex_;
};

// JSON 序列化（同时用于 SD 卡与 Web API）
cJSON* TodoToJsonObject(const Todo& todo);
std::string TodoToJson(const Todo& todo);
std::string TodoListToJson(const std::vector<Todo>& todos);
Todo TodoFromJsonObject(const cJSON* object);

}  // namespace vm
