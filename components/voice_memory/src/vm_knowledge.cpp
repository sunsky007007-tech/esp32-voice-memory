#include "vm_knowledge.h"

#include <algorithm>

#include "vm_util.h"

namespace vm {

cJSON* KnowledgeToJsonObject(const Knowledge& item) {
    cJSON* object = cJSON_CreateObject();
    if (object == nullptr) {
        return nullptr;
    }
    AddString(object, "id", item.id);
    AddString(object, "title", item.title);
    AddString(object, "content", item.content);
    AddString(object, "category", item.category);
    AddString(object, "sub_category", item.sub_category);
    AddStringArray(object, "keywords", item.keywords);
    AddStringArray(object, "tags", item.tags);
    AddInt(object, "importance", item.importance);
    AddString(object, "created_at", item.created_at);
    AddString(object, "updated_at", item.updated_at);
    AddInt(object, "access_count", item.access_count);
    if (item.score > 0) {
        AddInt(object, "score", item.score);
    }
    return object;
}

std::string KnowledgeListToJson(const std::vector<Knowledge>& items) {
    cJSON* array = cJSON_CreateArray();
    for (const auto& item : items) {
        cJSON_AddItemToArray(array, KnowledgeToJsonObject(item));
    }
    std::string out = PrintJson(array);
    cJSON_Delete(array);
    return out;
}

Knowledge KnowledgeFromJsonObject(const cJSON* object) {
    Knowledge item;
    item.id = JsonString(object, "id");
    item.title = JsonString(object, "title");
    item.content = JsonString(object, "content");
    item.category = JsonString(object, "category");
    item.sub_category = JsonString(object, "sub_category");
    item.keywords = JsonStringArray(object, "keywords");
    item.tags = JsonStringArray(object, "tags");
    item.importance = JsonInt(object, "importance", 3);
    item.created_at = JsonString(object, "created_at");
    item.updated_at = JsonString(object, "updated_at");
    item.access_count = JsonInt(object, "access_count", 0);
    return item;
}

KnowledgeManager::KnowledgeManager(Storage& storage, Clock& clock, std::string root)
    : storage_(storage), clock_(clock), root_(std::move(root)) {
    if (root_.empty()) {
        root_ = "/sdcard";
    }
}

std::string KnowledgeManager::Path() const {
    return root_ + "/data/knowledge.json";
}

bool KnowledgeManager::Init(std::string& error) {
    (void)error;
    storage_.MakeDirs(root_ + "/data");
    return true;
}

bool KnowledgeManager::Load(std::vector<Knowledge>& out) {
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
    const cJSON* array = cJSON_IsArray(root.get())
                             ? root.get()
                             : cJSON_GetObjectItemCaseSensitive(root.get(), "knowledge");
    if (!cJSON_IsArray(array)) {
        return false;
    }
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, array) {
        out.push_back(KnowledgeFromJsonObject(item));
    }
    return true;
}

bool KnowledgeManager::Save(const std::vector<Knowledge>& items) {
    cJSON* root = cJSON_CreateObject();
    cJSON* array = cJSON_AddArrayToObject(root, "knowledge");
    for (const auto& item : items) {
        cJSON_AddItemToArray(array, KnowledgeToJsonObject(item));
    }
    std::string text = PrintJson(root);
    cJSON_Delete(root);
    return storage_.WriteFileAtomic(Path(), text);
}

bool KnowledgeManager::Create(const KnowledgeDraft& draft, Knowledge& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::string title = Trim(draft.title);
    std::string content = Trim(draft.content);
    if (title.empty() && content.empty()) {
        error = "知识标题和内容不能同时为空";
        return false;
    }
    if (title.empty()) {
        title = content.size() > 20 ? content.substr(0, 20) : content;
    }
    int importance = draft.importance;
    if (importance < 1) {
        importance = 1;
    }
    if (importance > 5) {
        importance = 5;
    }
    std::vector<Knowledge> items;
    if (!Load(items)) {
        error = "读取知识库失败";
        return false;
    }
    out = Knowledge();
    out.id = MakeId("k");
    out.title = title;
    out.content = content;
    out.category = Trim(draft.category);
    out.sub_category = Trim(draft.sub_category);
    out.keywords = SplitCsv(draft.keywords);
    out.tags = SplitCsv(draft.tags);
    out.importance = importance;
    out.created_at = FormatIso(clock_.Now());
    out.updated_at = out.created_at;
    items.push_back(out);
    if (!Save(items)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

int KnowledgeManager::Score(const Knowledge& item, const std::vector<std::string>& tokens,
                            const std::string& category) {
    if (!category.empty() && item.category != category) {
        return 0;
    }
    if (tokens.empty()) {
        return item.importance * 2 + std::min(item.access_count, 10) + 1;
    }
    int score = 0;
    bool matched = false;
    for (const auto& token : tokens) {
        for (const auto& keyword : item.keywords) {
            if (EqualsNoCase(keyword, token)) {
                score += 120;
                matched = true;
            } else if (ContainsNoCase(keyword, token) || ContainsNoCase(token, keyword)) {
                score += 70;
                matched = true;
            }
        }
        if (ContainsNoCase(item.title, token)) {
            score += 60;
            matched = true;
        }
        if (ContainsNoCase(item.content, token)) {
            score += 25;
            matched = true;
        }
        for (const auto& tag : item.tags) {
            if (EqualsNoCase(tag, token)) {
                score += 40;
                matched = true;
            }
        }
        if (EqualsNoCase(item.category, token) || ContainsNoCase(item.sub_category, token)) {
            score += 20;
            matched = true;
        }
    }
    if (!matched) {
        return 0;
    }
    return score + item.importance * 2 + std::min(item.access_count, 10);
}

bool KnowledgeManager::Search(const std::string& query, const std::string& category, int limit,
                              std::vector<Knowledge>& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.clear();
    error.clear();
    std::vector<Knowledge> items;
    if (!Load(items)) {
        error = "读取知识库失败";
        return false;
    }
    std::string text = Trim(query);
    std::vector<std::string> tokens = SplitQuery(text);
    if (tokens.empty() && !text.empty()) {
        tokens.push_back(text);
    }
    if (limit <= 0) {
        limit = 10;
    }

    for (auto& item : items) {
        int score = Score(item, tokens, category);
        if (score > 0) {
            item.score = score;
            out.push_back(item);
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Knowledge& a, const Knowledge& b) {
        if (a.score != b.score) {
            return a.score > b.score;
        }
        return a.updated_at > b.updated_at;
    });
    if ((int)out.size() > limit) {
        out.resize((size_t)limit);
    }

    // 记录访问热度，用于后续排序
    if (!out.empty()) {
        std::vector<std::string> hit_ids;
        for (const auto& hit : out) {
            hit_ids.push_back(hit.id);
        }
        for (auto& item : items) {
            if (Contains(hit_ids, item.id)) {
                ++item.access_count;
            }
        }
        Save(items);
    }
    return true;
}

bool KnowledgeManager::Get(const std::string& id, Knowledge& out, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Knowledge> items;
    if (!Load(items)) {
        error = "读取知识库失败";
        return false;
    }
    for (const auto& item : items) {
        if (item.id == id) {
            out = item;
            return true;
        }
    }
    error = "未找到知识: " + id;
    return false;
}

bool KnowledgeManager::Update(const std::string& id, const KnowledgeDraft& patch, Knowledge& out,
                              std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Knowledge> items;
    if (!Load(items)) {
        error = "读取知识库失败";
        return false;
    }
    for (auto& item : items) {
        if (item.id != id) {
            continue;
        }
        if (!Trim(patch.title).empty()) {
            item.title = Trim(patch.title);
        }
        if (!patch.content.empty()) {
            item.content = Trim(patch.content);
        }
        if (!patch.category.empty()) {
            item.category = Trim(patch.category);
        }
        if (!patch.sub_category.empty()) {
            item.sub_category = Trim(patch.sub_category);
        }
        if (!patch.keywords.empty()) {
            item.keywords = SplitCsv(patch.keywords);
        }
        if (!patch.tags.empty()) {
            item.tags = SplitCsv(patch.tags);
        }
        if (patch.importance >= 1 && patch.importance <= 5) {
            item.importance = patch.importance;
        }
        item.updated_at = FormatIso(clock_.Now());
        out = item;
        if (!Save(items)) {
            error = "写入 SD 卡失败";
            return false;
        }
        return true;
    }
    error = "未找到知识: " + id;
    return false;
}

bool KnowledgeManager::Delete(const std::string& id, std::string& error) {
    std::lock_guard<std::mutex> lock(mutex_);
    error.clear();
    std::vector<Knowledge> items;
    if (!Load(items)) {
        error = "读取知识库失败";
        return false;
    }
    size_t before = items.size();
    items.erase(std::remove_if(items.begin(), items.end(),
                               [&](const Knowledge& item) { return item.id == id; }),
                items.end());
    if (items.size() == before) {
        error = "未找到知识: " + id;
        return false;
    }
    if (!Save(items)) {
        error = "写入 SD 卡失败";
        return false;
    }
    return true;
}

int KnowledgeManager::Count() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Knowledge> items;
    Load(items);
    return (int)items.size();
}

std::string KnowledgeManager::ExportJson() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Knowledge> items;
    Load(items);
    return KnowledgeListToJson(items);
}

}  // namespace vm
