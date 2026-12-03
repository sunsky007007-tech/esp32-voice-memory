#include "vm_idea.h"

#include <algorithm>

#include "vm_util.h"

namespace vm {
namespace {

const char* kStatusActive = "active";

}  // namespace

cJSON* IdeaToJsonObject(const Idea& idea) {
    cJSON* object = cJSON_CreateObject();
    if (object == nullptr) {
        return nullptr;
    }
    AddString(object, "id", idea.id);
    AddString(object, "content", idea.content);
    AddString(object, "category", idea.category);
    AddStringArray(object, "tags", idea.tags);
    AddString(object, "status", idea.status);
    AddString(object, "created_at", idea.created_at);
    AddString(object, "converted_todo_id", idea.converted_todo_id);
    return object;
}

std::string IdeaListToJson(const std::vector<Idea>& ideas) {
    cJSON* array = cJSON_CreateArray();
    for (const auto& idea : ideas) {
        cJSON_AddItemToArray(array, IdeaToJsonObject(idea));
    }
    std::string out = PrintJson(array);
    cJSON_Delete(array);
    return out;
}

Idea IdeaFromJsonObject(const cJSON* object) {
    Idea idea;
    idea.id = JsonString(object, "id");
    idea.content = JsonString(object, "content");
    idea.category = JsonString(object, "category");
    idea.tags = JsonStringArray(object, "tags");
    idea.status = JsonString(object, "status", kStatusActive);
    idea.created_at = JsonString(object, "created_at");
    idea.converted_todo_id = JsonString(object, "converted_todo_id");
    return idea;
}

IdeaManager::IdeaManager(Storage& storage, Clock& clock, std::string root)
    : storage_(storage), clock_(clock), root_(std::move(root)) {
    if (root_.empty()) {
        root_ = "/sdcard";
    }
}

std::string IdeaManager::Path() const {
    return root_ + "/data/ideas.json";
}

bool IdeaManager::Init(std::string& error) {
    (void)error;
    storage_.MakeDirs(root_ + "/data");
    return true;
}

bool IdeaManager::Load(std::vector<Idea>& out) {
    out.clear();
    std::string text;
    if (!storage_.ReadFile(Path(), text)) {
        return true;
    }
    JsonPtr root = ParseJson(text);
    if (!root) {
        std::string backup;
        if (!storage_.ReadFile(Path() + ".bak", backup)) {
            return false;
        }
        root = ParseJson(backup);
        if (!root) {
            return false;
        }
    }
    const cJSON* array = cJSON_IsArray(root.get()) ? root.get()
                                                  : cJSON_GetObjectItemCaseSensitive(root.get(), "ideas");
    if (!cJSON_IsArray(array)) {
        return false;
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, array) {
        out.push_back(IdeaFromJsonObject(item));
    }
    return true;
}

bool IdeaManager::Save(const std::vector<Idea>& items) {
    cJSON* root = cJSON_CreateObject();
    cJSON* array = cJSON_AddArrayToObject(root, "ideas");
    for (const auto& item : items) {
        cJSON_AddItemToArray(array, IdeaToJsonObject(item));
    }
    std::string text = PrintJson(root);
    cJSON_Delete(root);
    return storage_.WriteFileAtomic(Path(), text);
}

bool IdeaManager::Create(const std::string& content, const std::string& category,
                         const std::string& tags, Idea& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::string text = Trim(content);
    if (text.empty()) {
        error = "想法内容不能为空";
        return false;
    }
    std::vector<Idea> items;
    if (!Load(items)) {
        error = "读取想法文件失败";
        return false;
    }
    out = Idea();
    out.id = MakeId("i");
    out.content = text;
    out.category = Trim(category);
    out.tags = SplitCsv(tags);
    out.status = kStatusActive;
    out.created_at = FormatIso(clock_.Now());
    items.push_back(out);
    if (!Save(items)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

bool IdeaManager::List(const std::string& category, const std::string& status, int limit,
                       std::vector<Idea>& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    error.clear();
    std::vector<Idea> items;
    if (!Load(items)) {
        error = "读取想法文件失败";
        return false;
    }
    for (const auto& item : items) {
        if (!category.empty() && item.category != category) {
            continue;
        }
        if (!status.empty() && item.status != status) {
            continue;
        }
        out.push_back(item);
    }
    std::stable_sort(out.begin(), out.end(), [](const Idea& a, const Idea& b) {
        return a.created_at > b.created_at;
    });
    if (limit > 0 && (int)out.size() > limit) {
        out.resize((size_t)limit);
    }
    return true;
}

bool IdeaManager::Get(const std::string& id, Idea& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Idea> items;
    if (!Load(items)) {
        error = "读取想法文件失败";
        return false;
    }
    for (const auto& item : items) {
        if (item.id == id) {
            out = item;
            return true;
        }
    }
    error = "未找到想法: " + id;
    return false;
}

bool IdeaManager::Convert(const std::string& id, const TodoDraft& schedule, TodoManager& todos,
                          Todo& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Idea> items;
    if (!Load(items)) {
        error = "读取想法文件失败";
        return false;
    }
    Idea* target = nullptr;
    for (auto& item : items) {
        if (item.id == id) {
            target = &item;
            break;
        }
    }
    if (target == nullptr) {
        error = "未找到想法: " + id;
        return false;
    }
    if (!target->converted_todo_id.empty()) {
        error = "该想法已经转换为待办";
        return false;
    }

    TodoDraft draft = schedule;
    draft.title = target->content;
    draft.source = "idea";
    draft.original_idea_id = target->id;
    if (!todos.Create(draft, out, error)) {
        return false;
    }
    target->status = "converted";
    target->converted_todo_id = out.id;
    if (!Save(items)) {
        error = "想法已转待办，但更新想法状态失败";
        return false;
    }
    return true;
}

bool IdeaManager::Delete(const std::string& id, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Idea> items;
    if (!Load(items)) {
        error = "读取想法文件失败";
        return false;
    }
    size_t before = items.size();
    items.erase(std::remove_if(items.begin(), items.end(),
                               [&](const Idea& item) { return item.id == id; }),
                items.end());
    if (items.size() == before) {
        error = "未找到想法: " + id;
        return false;
    }
    if (!Save(items)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

std::string IdeaManager::ExportJson() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Idea> items;
    Load(items);
    return IdeaListToJson(items);
}

}  // namespace vm
