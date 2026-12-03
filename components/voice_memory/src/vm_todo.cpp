#include "vm_todo.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "vm_util.h"

namespace vm {
namespace {

const char* kStatusPending = "pending";
const char* kStatusCompleted = "completed";
const char* kStatusCancelled = "cancelled";

std::string NormalizePriority(const std::string& priority) {
    if (priority.empty()) {
        return "medium";
    }
    std::string lower = ToLowerAscii(priority);
    if (lower == "low" || lower == "medium" || lower == "high") {
        return lower;
    }
    return "";
}

void SortTodos(std::vector<Todo>& todos) {
    std::stable_sort(todos.begin(), todos.end(), [](const Todo& a, const Todo& b) {
        if (a.dtstart != b.dtstart) {
            return a.dtstart < b.dtstart;
        }
        return a.id < b.id;
    });
}

bool StatusMatches(const Todo& todo, const std::string& filter) {
    if (filter.empty() || filter == "all") {
        return true;
    }
    if (filter == "pending") {
        return todo.status != kStatusCompleted && todo.status != kStatusCancelled;
    }
    return todo.status == filter;
}

bool HasTag(const Todo& todo, const std::string& tag) {
    return tag.empty() || Contains(todo.tags, tag);
}

}  // namespace

cJSON* TodoToJsonObject(const Todo& todo) {
    cJSON* object = cJSON_CreateObject();
    if (object == nullptr) {
        return nullptr;
    }
    AddString(object, "id", todo.id);
    AddString(object, "title", todo.title);
    AddString(object, "description", todo.description);
    AddString(object, "status", todo.status);
    AddString(object, "priority", todo.priority);
    AddString(object, "dtstart", todo.dtstart);
    AddBool(object, "has_time", todo.has_time);
    AddString(object, "rrule", todo.rrule);
    AddStringArray(object, "tags", todo.tags);
    AddString(object, "created_at", todo.created_at);
    AddString(object, "completed_at", todo.completed_at);
    AddString(object, "source", todo.source);
    AddString(object, "original_idea_id", todo.original_idea_id);
    AddStringArray(object, "completed_dates", todo.completed_dates);
    AddStringArray(object, "skipped_dates", todo.skipped_dates);

    DateTime dt;
    if (ParseIso(todo.dtstart, dt)) {
        AddString(object, "due_date", FormatDate(dt));
        AddString(object, "due_time", todo.has_time ? FormatTime(dt) : "");
    } else {
        AddString(object, "due_date", "");
        AddString(object, "due_time", "");
    }

    if (todo.is_instance) {
        AddBool(object, "is_instance", true);
        AddString(object, "instance_id", todo.instance_id);
        AddString(object, "occurrence_date", todo.occurrence_date);
    }
    return object;
}

std::string TodoToJson(const Todo& todo) {
    JsonPtr object(TodoToJsonObject(todo));
    return PrintJson(object.get());
}

std::string TodoListToJson(const std::vector<Todo>& todos) {
    cJSON* array = cJSON_CreateArray();
    for (const auto& todo : todos) {
        cJSON* item = TodoToJsonObject(todo);
        if (item != nullptr) {
            cJSON_AddItemToArray(array, item);
        }
    }
    std::string out = PrintJson(array);
    cJSON_Delete(array);
    return out;
}

Todo TodoFromJsonObject(const cJSON* object) {
    Todo todo;
    todo.id = JsonString(object, "id");
    todo.title = JsonString(object, "title");
    todo.description = JsonString(object, "description");
    todo.status = JsonString(object, "status", kStatusPending);
    todo.priority = JsonString(object, "priority", "medium");
    todo.dtstart = JsonString(object, "dtstart");
    todo.has_time = JsonBool(object, "has_time", true);
    todo.rrule = JsonString(object, "rrule");
    todo.tags = JsonStringArray(object, "tags");
    todo.created_at = JsonString(object, "created_at");
    todo.completed_at = JsonString(object, "completed_at");
    todo.source = JsonString(object, "source", "manual");
    todo.original_idea_id = JsonString(object, "original_idea_id");
    todo.completed_dates = JsonStringArray(object, "completed_dates");
    todo.skipped_dates = JsonStringArray(object, "skipped_dates");
    if (todo.dtstart.empty()) {
        std::string due_date = JsonString(object, "due_date");
        std::string due_time = JsonString(object, "due_time");
        if (!due_date.empty()) {
            todo.dtstart = due_date + (due_time.empty() ? "T00:00:00" : "T" + due_time + ":00");
            todo.has_time = !due_time.empty();
        }
    }
    return todo;
}

TodoManager::TodoManager(Storage& storage, Clock& clock, std::string root)
    : storage_(storage), clock_(clock), root_(std::move(root)) {
    if (root_.empty()) {
        root_ = "/sdcard";
    }
}

std::string TodoManager::TodosDir() const {
    return root_ + "/data/todos";
}

std::string TodoManager::MonthPath(const std::string& month) const {
    return TodosDir() + "/" + month + ".json";
}

std::string TodoManager::RecurringPath() const {
    return TodosDir() + "/recurring.json";
}

std::string TodoManager::MonthFromId(const std::string& id) const {
    if (id.size() >= 7 && (id[0] == 't' || id[0] == 'r')) {
        std::string month = id.substr(1, 6);
        bool digits = month.size() == 6;
        for (char c : month) {
            digits = digits && (c >= '0' && c <= '9');
        }
        if (digits) {
            return month.substr(0, 4) + "-" + month.substr(4, 2);
        }
    }
    return "";
}

bool TodoManager::Init(std::string& error) {
    (void)error;
    storage_.MakeDirs(TodosDir());
    return true;
}

bool TodoManager::LoadTodos(const std::string& path, std::vector<Todo>& out, bool& exists) {
    out.clear();
    exists = false;
    std::string text;
    if (!storage_.ReadFile(path, text)) {
        return true;
    }
    exists = true;
    JsonPtr root = ParseJson(text);
    if (!root) {
        // 主文件损坏时尝试 .bak
        std::string backup;
        if (!storage_.ReadFile(path + ".bak", backup)) {
            return false;
        }
        root = ParseJson(backup);
        if (!root) {
            return false;
        }
    }
    const cJSON* array = cJSON_IsArray(root.get()) ? root.get()
                                                  : cJSON_GetObjectItemCaseSensitive(root.get(), "todos");
    if (!cJSON_IsArray(array)) {
        return false;
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, array) {
        out.push_back(TodoFromJsonObject(item));
    }
    return true;
}

bool TodoManager::SaveTodos(const std::string& path, const std::vector<Todo>& todos,
                            const std::string& month) {
    cJSON* root = cJSON_CreateObject();
    if (root == nullptr) {
        return false;
    }
    if (!month.empty()) {
        AddString(root, "month", month);
    }
    cJSON* array = cJSON_AddArrayToObject(root, "todos");
    for (const auto& todo : todos) {
        cJSON* item = TodoToJsonObject(todo);
        if (item != nullptr) {
            cJSON_AddItemToArray(array, item);
        }
    }
    std::string text = PrintJson(root);
    cJSON_Delete(root);
    return storage_.WriteFileAtomic(path, text);
}

bool TodoManager::LoadRecurring(std::vector<Todo>& out) {
    bool exists = false;
    return LoadTodos(RecurringPath(), out, exists);
}

bool TodoManager::SaveRecurring(const std::vector<Todo>& todos) {
    return SaveTodos(RecurringPath(), todos, "");
}

namespace {

bool ResolveDueDate(const std::string& value, const Clock& clock, DateTime& out) {
    std::string text = Trim(value);
    if (text.empty()) {
        return false;
    }
    if (EqualsNoCase(text, "today") || text == "今天") {
        out = clock.Now();
        out.hour = out.minute = out.second = 0;
        return true;
    }
    if (EqualsNoCase(text, "tomorrow") || text == "明天") {
        out = AddDays(clock.Now(), 1);
        out.hour = out.minute = out.second = 0;
        return true;
    }
    return ParseDate(text, out);
}

}  // namespace

bool TodoManager::Create(const TodoDraft& draft, Todo& out, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();

    std::string title = Trim(draft.title);
    if (title.empty()) {
        error = "待办标题不能为空";
        return false;
    }

    DateTime start;
    if (!ResolveDueDate(draft.due_date, clock_, start)) {
        error = "due_date 格式应为 YYYY-MM-DD，收到: " + draft.due_date;
        return false;
    }

    bool has_time = !Trim(draft.due_time).empty();
    if (has_time) {
        DateTime time;
        if (!ParseTime(Trim(draft.due_time), time)) {
            error = "due_time 格式应为 HH:MM，收到: " + draft.due_time;
            return false;
        }
        start.hour = time.hour;
        start.minute = time.minute;
        start.second = 0;
    } else {
        start.hour = start.minute = start.second = 0;
    }

    std::string priority = NormalizePriority(Trim(draft.priority));
    if (priority.empty()) {
        error = "priority 只能是 low / medium / high";
        return false;
    }

    std::string rrule_text = Trim(draft.rrule);
    if (EqualsNoCase(rrule_text, "none") || rrule_text == "-" || rrule_text == "不重复") {
        rrule_text.clear();
    }
    RRule rule;
    if (!rrule_text.empty()) {
        std::string rule_error;
        if (!ParseRRule(rrule_text, rule, rule_error)) {
            error = "RRULE 无效: " + rule_error;
            return false;
        }
    }

    out = Todo();
    std::string month = FormatMonth(start);
    out.id = MakeId((rrule_text.empty() ? "t" : "r") + month.substr(0, 4) + month.substr(5, 2));
    out.title = title;
    out.description = Trim(draft.description);
    out.status = kStatusPending;
    out.priority = priority;
    out.dtstart = FormatIso(start);
    out.has_time = has_time;
    out.rrule = rule.freq == RRule::kNone ? "" : rrule_text;
    out.tags = SplitCsv(draft.tags);
    out.created_at = FormatIso(clock_.Now());
    out.source = draft.source.empty() ? "voice" : draft.source;
    out.original_idea_id = draft.original_idea_id;

    if (out.rrule.empty()) {
        std::vector<Todo> todos;
        bool exists = false;
        if (!LoadTodos(MonthPath(month), todos, exists)) {
            error = "读取待办文件失败";
            return false;
        }
        todos.push_back(out);
        if (!SaveTodos(MonthPath(month), todos, month)) {
            error = "写入 SD 卡失败";
            return false;
        }
    } else {
        std::vector<Todo> todos;
        if (!LoadRecurring(todos)) {
            error = "读取周期待办失败";
            return false;
        }
        todos.push_back(out);
        if (!SaveRecurring(todos)) {
            error = "写入 SD 卡失败";
            return false;
        }
    }
    return true;
}

bool TodoManager::SplitInstanceId(const std::string& id, std::string& base_id,
                                  std::string& date) {
    size_t at = id.find('@');
    if (at == std::string::npos || at == 0 || at + 1 >= id.size()) {
        return false;
    }
    base_id = id.substr(0, at);
    date = id.substr(at + 1);
    DateTime parsed;
    return ParseDate(date, parsed);
}

Todo TodoManager::MakeInstance(const Todo& base, const std::string& date) {
    Todo instance = base;
    instance.is_instance = true;
    instance.instance_id = base.id + "@" + date;
    instance.occurrence_date = date;
    DateTime base_dt;
    ParseIso(base.dtstart, base_dt);
    instance.dtstart = date + "T" + (base.has_time ? FormatTime(base_dt) + ":00" : "00:00:00");
    instance.status = InstanceCompleted(base, date) ? kStatusCompleted : kStatusPending;
    if (base.status == kStatusCompleted) {
        instance.status = kStatusCompleted;
    }
    instance.completed_at.clear();
    return instance;
}

bool TodoManager::InstanceCompleted(const Todo& base, const std::string& date) {
    return Contains(base.completed_dates, date);
}

bool TodoManager::FindBase(const std::string& id, Todo& out, bool& recurring, std::string& month) {
    recurring = false;
    month = MonthFromId(id);
    if (!id.empty() && id[0] == 'r') {
        recurring = true;
    }
    if (recurring || month.empty()) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            return false;
        }
        for (const auto& item : items) {
            if (item.id == id) {
                out = item;
                recurring = true;
                return true;
            }
        }
        if (recurring) {
            return false;
        }
    }
    if (!month.empty()) {
        std::vector<Todo> items;
        bool exists = false;
        if (!LoadTodos(MonthPath(month), items, exists)) {
            return false;
        }
        for (const auto& item : items) {
            if (item.id == id) {
                out = item;
                recurring = false;
                return true;
            }
        }
        return false;
    }
    // 兜底：扫描所有月份（兼容旧 ID）
    for (const auto& name : storage_.ListDir(TodosDir())) {
        if (name.size() < 8 || name.substr(name.size() - 5) != ".json" ||
            name == "recurring.json") {
            continue;
        }
        std::string file_month = name.substr(0, name.size() - 5);
        std::vector<Todo> items;
        bool exists = false;
        if (!LoadTodos(MonthPath(file_month), items, exists)) {
            continue;
        }
        for (const auto& item : items) {
            if (item.id == id) {
                out = item;
                recurring = false;
                month = file_month;
                return true;
            }
        }
    }
    return false;
}

bool TodoManager::Get(const std::string& id, Todo& out, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    std::string base_id;
    std::string date;
    if (SplitInstanceId(id, base_id, date)) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            error = "读取周期待办失败";
            return false;
        }
        for (const auto& item : items) {
            if (item.id == base_id) {
                if (Contains(item.skipped_dates, date)) {
                    error = "该周期实例已被删除";
                    return false;
                }
                out = MakeInstance(item, date);
                return true;
            }
        }
        error = "未找到周期待办";
        return false;
    }
    bool recurring = false;
    std::string month;
    if (!FindBase(id, out, recurring, month)) {
        error = "未找到待办: " + id;
        return false;
    }
    return true;
}

bool TodoManager::ResolveRange(const TodoQuery& query, DateTime& from, DateTime& to,
                               std::string& error) {
    DateTime today = clock_.Now();
    today.hour = today.minute = today.second = 0;
    std::string range = ToLowerAscii(Trim(query.range));
    DateTime base = today;
    if (!Trim(query.date).empty()) {
        if (!ResolveDueDate(query.date, clock_, base)) {
            error = "date 格式应为 YYYY-MM-DD";
            return false;
        }
    }
    if (range.empty()) {
        from = base;
        to = base;
        return true;
    }
    if (range == "today") {
        from = base;
        to = base;
    } else if (range == "tomorrow") {
        from = AddDays(base, 1);
        to = from;
    } else if (range == "week") {
        from = base;
        to = AddDays(base, 6);
    } else if (range == "month") {
        from = base;
        from.day = 1;
        to = from;
        to.month = from.month;
        to.day = DaysInMonth(from.year, from.month);
    } else {
        error = "range 只能是 today / tomorrow / week / month";
        return false;
    }
    return true;
}

bool TodoManager::List(const TodoQuery& query, std::vector<Todo>& out, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    out.clear();
    DateTime from;
    DateTime to;
    if (!ResolveRange(query, from, to, error)) {
        return false;
    }
    std::string status = query.status.empty() ? "pending" : ToLowerAscii(query.status);

    // 1) 一次性待办：加载覆盖范围内的月份文件
    DateTime cursor = from;
    cursor.day = 1;
    DateTime last = to;
    last.day = 1;
    while (true) {
        std::string month = FormatMonth(cursor);
        std::vector<Todo> items;
        bool exists = false;
        if (!LoadTodos(MonthPath(month), items, exists)) {
            error = "读取待办文件失败: " + month;
            return false;
        }
        for (const auto& item : items) {
            if (!item.rrule.empty()) {
                continue;  // 周期待办统一存于 recurring.json
            }
            DateTime dt;
            if (!ParseIso(item.dtstart, dt)) {
                continue;
            }
            if (!DateInRange(dt, from, to)) {
                continue;
            }
            if (!StatusMatches(item, status) || !HasTag(item, query.tag)) {
                continue;
            }
            out.push_back(item);
        }
        if (cursor.year == last.year && cursor.month == last.month) {
            break;
        }
        cursor = AddMonths(cursor, 1);
    }

    // 2) 周期待办：展开范围内的实例
    std::vector<Todo> recurring;
    if (!LoadRecurring(recurring)) {
        error = "读取周期待办失败";
        return false;
    }
    for (const auto& base : recurring) {
        if (base.status == kStatusCancelled || base.rrule.empty()) {
            continue;
        }
        RRule rule;
        std::string rule_error;
        if (!ParseRRule(base.rrule, rule, rule_error)) {
            continue;
        }
        DateTime start;
        if (!ParseIso(base.dtstart, start)) {
            continue;
        }
        OccurrenceIterator iterator(rule, start);
        for (const auto& occurrence : iterator.Between(from, to)) {
            std::string date = FormatDate(occurrence);
            if (Contains(base.skipped_dates, date)) {
                continue;
            }
            Todo instance = MakeInstance(base, date);
            if (base.status == kStatusCompleted) {
                instance.status = kStatusCompleted;
            }
            if (!StatusMatches(instance, status) || !HasTag(instance, query.tag)) {
                continue;
            }
            out.push_back(instance);
        }
    }

    SortTodos(out);
    if (query.limit > 0 && (int)out.size() > query.limit) {
        out.resize((size_t)query.limit);
    }
    return true;
}

bool TodoManager::SaveBase(const Todo& todo, bool recurring, const std::string& month,
                           std::string& error) {
    if (recurring) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            error = "读取周期待办失败";
            return false;
        }
        bool found = false;
        for (auto& item : items) {
            if (item.id == todo.id) {
                item = todo;
                found = true;
                break;
            }
        }
        if (!found) {
            items.push_back(todo);
        }
        if (!SaveRecurring(items)) {
            error = "写入 SD 卡失败";
            return false;
        }
        return true;
    }
    std::vector<Todo> items;
    bool exists = false;
    if (!LoadTodos(MonthPath(month), items, exists)) {
        error = "读取待办文件失败";
        return false;
    }
    bool found = false;
    for (auto& item : items) {
        if (item.id == todo.id) {
            item = todo;
            found = true;
            break;
        }
    }
    if (!found) {
        items.push_back(todo);
    }
    if (!SaveTodos(MonthPath(month), items, month)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

bool TodoManager::RemoveBase(const std::string& id, bool recurring, const std::string& month,
                             std::string& error) {
    if (recurring) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            error = "读取周期待办失败";
            return false;
        }
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&](const Todo& item) { return item.id == id; }),
                    items.end());
        if (!SaveRecurring(items)) {
            error = "写入 SD 卡失败";
            return false;
        }
        return true;
    }
    std::vector<Todo> items;
    bool exists = false;
    if (!LoadTodos(MonthPath(month), items, exists)) {
        error = "读取待办文件失败";
        return false;
    }
    items.erase(std::remove_if(items.begin(), items.end(),
                               [&](const Todo& item) { return item.id == id; }),
                items.end());
    if (!SaveTodos(MonthPath(month), items, month)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

bool TodoManager::Update(const std::string& id, const TodoDraft& patch, Todo& out,
                         std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    if (id.find('@') != std::string::npos) {
        error = "周期待办实例不支持直接修改，请修改整个系列";
        return false;
    }
    Todo todo;
    bool old_recurring = false;
    std::string old_month;
    if (!FindBase(id, todo, old_recurring, old_month)) {
        error = "未找到待办: " + id;
        return false;
    }

    if (!Trim(patch.title).empty()) {
        todo.title = Trim(patch.title);
    }
    if (!patch.description.empty()) {
        todo.description = Trim(patch.description);
    }
    if (!Trim(patch.priority).empty()) {
        std::string priority = NormalizePriority(patch.priority);
        if (priority.empty()) {
            error = "priority 只能是 low / medium / high";
            return false;
        }
        todo.priority = priority;
    }
    if (!patch.tags.empty()) {
        todo.tags = SplitCsv(patch.tags);
    }

    DateTime start;
    if (!ParseIso(todo.dtstart, start)) {
        error = "原待办时间格式损坏";
        return false;
    }
    if (!Trim(patch.due_date).empty()) {
        if (!ResolveDueDate(patch.due_date, clock_, start)) {
            error = "due_date 格式应为 YYYY-MM-DD";
            return false;
        }
    }
    if (!patch.due_time.empty()) {
        if (patch.due_time == "-") {
            todo.has_time = false;
            start.hour = start.minute = start.second = 0;
        } else {
            DateTime time;
            if (!ParseTime(Trim(patch.due_time), time)) {
                error = "due_time 格式应为 HH:MM";
                return false;
            }
            start.hour = time.hour;
            start.minute = time.minute;
            start.second = 0;
            todo.has_time = true;
        }
    }
    todo.dtstart = FormatIso(start);

    if (!Trim(patch.rrule).empty()) {
        std::string rrule_text = Trim(patch.rrule);
        if (EqualsNoCase(rrule_text, "none") || rrule_text == "-" || rrule_text == "不重复") {
            todo.rrule.clear();
        } else {
            RRule rule;
            std::string rule_error;
            if (!ParseRRule(rrule_text, rule, rule_error)) {
                error = "RRULE 无效: " + rule_error;
                return false;
            }
            todo.rrule = rrule_text;
        }
    }

    bool new_recurring = !todo.rrule.empty();
    std::string new_month = FormatMonth(start);
    if (old_recurring != new_recurring || (!old_recurring && old_month != new_month)) {
        if (!RemoveBase(id, old_recurring, old_month, error)) {
            return false;
        }
        if (!SaveBase(todo, new_recurring, new_month, error)) {
            return false;
        }
    } else {
        if (!SaveBase(todo, new_recurring, new_month, error)) {
            return false;
        }
    }
    out = todo;
    return true;
}

bool TodoManager::SetCompleted(const std::string& id, bool completed, Todo& out,
                               std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    std::string base_id;
    std::string date;
    if (SplitInstanceId(id, base_id, date)) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            error = "读取周期待办失败";
            return false;
        }
        for (auto& item : items) {
            if (item.id != base_id) {
                continue;
            }
            item.completed_dates.erase(std::remove(item.completed_dates.begin(),
                                                   item.completed_dates.end(), date),
                                       item.completed_dates.end());
            item.skipped_dates.erase(
                std::remove(item.skipped_dates.begin(), item.skipped_dates.end(), date),
                item.skipped_dates.end());
            if (completed) {
                item.completed_dates.push_back(date);
            }
            if (!SaveRecurring(items)) {
                error = "写入 SD 卡失败";
                return false;
            }
            out = MakeInstance(item, date);
            return true;
        }
        error = "未找到周期待办: " + base_id;
        return false;
    }

    Todo todo;
    bool recurring = false;
    std::string month;
    if (!FindBase(id, todo, recurring, month)) {
        error = "未找到待办: " + id;
        return false;
    }
    todo.status = completed ? kStatusCompleted : kStatusPending;
    todo.completed_at = completed ? FormatIso(clock_.Now()) : "";
    if (!SaveBase(todo, recurring, month, error)) {
        return false;
    }
    out = todo;
    return true;
}

bool TodoManager::Delete(const std::string& id, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    std::string base_id;
    std::string date;
    if (SplitInstanceId(id, base_id, date)) {
        std::vector<Todo> items;
        if (!LoadRecurring(items)) {
            error = "读取周期待办失败";
            return false;
        }
        for (auto& item : items) {
            if (item.id != base_id) {
                continue;
            }
            if (!Contains(item.skipped_dates, date)) {
                item.skipped_dates.push_back(date);
            }
            item.completed_dates.erase(std::remove(item.completed_dates.begin(),
                                                   item.completed_dates.end(), date),
                                       item.completed_dates.end());
            if (!SaveRecurring(items)) {
                error = "写入 SD 卡失败";
                return false;
            }
            return true;
        }
        error = "未找到周期待办: " + base_id;
        return false;
    }

    Todo todo;
    bool recurring = false;
    std::string month;
    if (!FindBase(id, todo, recurring, month)) {
        error = "未找到待办: " + id;
        return false;
    }
    return RemoveBase(id, recurring, month, error);
}

bool TodoManager::Calendar(const std::string& month, std::string& json, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    DateTime month_start;
    if (month.size() != 7 || month[4] != '-') {
        error = "month 格式应为 YYYY-MM";
        return false;
    }
    month_start.year = std::atoi(month.substr(0, 4).c_str());
    month_start.month = std::atoi(month.substr(5, 2).c_str());
    month_start.day = 1;
    if (month_start.month < 1 || month_start.month > 12) {
        error = "month 格式应为 YYYY-MM";
        return false;
    }
    int days = DaysInMonth(month_start.year, month_start.month);

    std::vector<TodoStats> stats((size_t)days);

    std::vector<Todo> items;
    bool exists = false;
    if (!LoadTodos(MonthPath(month), items, exists)) {
        error = "读取待办文件失败";
        return false;
    }
    for (const auto& item : items) {
        if (!item.rrule.empty()) {
            continue;
        }
        DateTime dt;
        if (!ParseIso(item.dtstart, dt) || dt.month != month_start.month ||
            dt.year != month_start.year) {
            continue;
        }
        if (dt.day < 1 || dt.day > days) {
            continue;
        }
        auto& stat = stats[(size_t)(dt.day - 1)];
        ++stat.total;
        if (item.status == kStatusCompleted) {
            ++stat.completed;
        }
        stat.pending = stat.total - stat.completed;
    }

    std::vector<Todo> recurring;
    if (!LoadRecurring(recurring)) {
        error = "读取周期待办失败";
        return false;
    }
    DateTime month_end = month_start;
    month_end.day = days;
    for (const auto& base : recurring) {
        if (base.rrule.empty() || base.status == kStatusCancelled) {
            continue;
        }
        RRule rule;
        std::string rule_error;
        if (!ParseRRule(base.rrule, rule, rule_error)) {
            continue;
        }
        DateTime start;
        if (!ParseIso(base.dtstart, start)) {
            continue;
        }
        OccurrenceIterator iterator(rule, start);
        for (const auto& occurrence : iterator.Between(month_start, month_end)) {
            std::string date = FormatDate(occurrence);
            if (Contains(base.skipped_dates, date)) {
                continue;
            }
            int day = occurrence.day;
            if (day < 1 || day > days) {
                continue;
            }
            auto& stat = stats[(size_t)(day - 1)];
            ++stat.total;
            if (InstanceCompleted(base, date)) {
                ++stat.completed;
            }
            stat.pending = stat.total - stat.completed;
        }
    }

    cJSON* root = cJSON_CreateObject();
    AddString(root, "month", month);
    cJSON* days_json = cJSON_AddObjectToObject(root, "days");
    for (int day = 1; day <= days; ++day) {
        char key[12];
        std::snprintf(key, sizeof(key), "%02d", day);
        cJSON* item = cJSON_AddObjectToObject(days_json, key);
        AddInt(item, "total", stats[(size_t)(day - 1)].total);
        AddInt(item, "completed", stats[(size_t)(day - 1)].completed);
    }
    json = PrintJson(root);
    cJSON_Delete(root);
    return true;
}

bool TodoManager::Upcoming(int minutes, std::vector<Todo>& out, std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    out.clear();
    DateTime now = clock_.Now();
    DateTime to = AddMinutes(now, minutes);
    TodoQuery query;
    query.date = FormatDate(now);
    query.range = SameDate(now, to) ? "" : "week";
    query.status = "pending";
    query.limit = 200;
    std::vector<Todo> candidates;
    if (!List(query, candidates, error)) {
        return false;
    }
    for (const auto& todo : candidates) {
        DateTime dt;
        if (!ParseIso(todo.dtstart, dt)) {
            continue;
        }
        if (Compare(dt, now) >= 0 && Compare(dt, to) <= 0) {
            out.push_back(todo);
        }
    }
    SortTodos(out);
    return true;
}

bool TodoManager::CountDay(const std::string& date, TodoStats& stats, std::string& error) {
    TodoQuery query;
    query.date = date;
    query.status = "all";
    query.limit = 500;
    std::vector<Todo> items;
    if (!List(query, items, error)) {
        return false;
    }
    stats = TodoStats();
    for (const auto& item : items) {
        ++stats.total;
        if (item.status == kStatusCompleted) {
            ++stats.completed;
        }
    }
    stats.pending = stats.total - stats.completed;
    return true;
}

bool TodoManager::Backup(std::string& error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    error.clear();
    DateTime now = clock_.Now();
    char stamp[24];
    std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d", now.year, now.month, now.day,
                  now.hour, now.minute, now.second);
    std::string dir = root_ + "/backup/" + stamp;
    if (!storage_.MakeDirs(dir)) {
        error = "创建备份目录失败";
        return false;
    }
    bool ok = true;
    auto copy = [&](const std::string& path, const std::string& name) {
        std::string content;
        if (storage_.ReadFile(path, content)) {
            if (!storage_.WriteFileAtomic(dir + "/" + name, content)) {
                ok = false;
            }
        }
    };
    copy(RecurringPath(), "recurring.json");
    for (const auto& name : storage_.ListDir(TodosDir())) {
        if (name.size() > 5 && name.substr(name.size() - 5) == ".json" &&
            name != "recurring.json") {
            copy(TodosDir() + "/" + name, name);
        }
    }
    copy(root_ + "/data/ideas.json", "ideas.json");
    copy(root_ + "/data/knowledge.json", "knowledge.json");
    if (!ok) {
        error = "部分文件备份失败";
    }
    return ok;
}

std::string TodoManager::ExportJson() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    cJSON* root = cJSON_CreateObject();
    cJSON* recurring_json = cJSON_AddArrayToObject(root, "recurring");
    std::vector<Todo> recurring;
    LoadRecurring(recurring);
    for (const auto& item : recurring) {
        cJSON_AddItemToArray(recurring_json, TodoToJsonObject(item));
    }
    cJSON* months_json = cJSON_AddArrayToObject(root, "months");
    std::vector<std::string> names = storage_.ListDir(TodosDir());
    std::sort(names.begin(), names.end());
    for (const auto& name : names) {
        if (name.size() < 8 || name.substr(name.size() - 5) != ".json" ||
            name == "recurring.json") {
            continue;
        }
        std::vector<Todo> items;
        bool exists = false;
        if (!LoadTodos(TodosDir() + "/" + name, items, exists)) {
            continue;
        }
        cJSON* month = cJSON_CreateObject();
        AddString(month, "month", name.substr(0, name.size() - 5));
        cJSON* todos_json = cJSON_AddArrayToObject(month, "todos");
        for (const auto& item : items) {
            cJSON_AddItemToArray(todos_json, TodoToJsonObject(item));
        }
        cJSON_AddItemToArray(months_json, month);
    }
    std::string out = PrintJson(root);
    cJSON_Delete(root);
    return out;
}

}  // namespace vm
