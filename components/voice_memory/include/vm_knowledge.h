#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "vm_json.h"
#include "vm_storage.h"
#include "vm_time.h"
#include "vm_types.h"

namespace vm {

class KnowledgeManager {
  public:
    KnowledgeManager(Storage& storage, Clock& clock, std::string root);

    bool Init(std::string& error);
    bool Create(const KnowledgeDraft& draft, Knowledge& out, std::string& error);
    bool Search(const std::string& query, const std::string& category, int limit,
                std::vector<Knowledge>& out, std::string& error);
    bool Get(const std::string& id, Knowledge& out, std::string& error);
    bool Update(const std::string& id, const KnowledgeDraft& patch, Knowledge& out,
                std::string& error);
    bool Delete(const std::string& id, std::string& error);
    int Count();
    std::string ExportJson();

  private:
    std::string Path() const;
    bool Load(std::vector<Knowledge>& out);
    bool Save(const std::vector<Knowledge>& items);
    static int Score(const Knowledge& item, const std::vector<std::string>& tokens,
                     const std::string& category);

    Storage& storage_;
    Clock& clock_;
    std::string root_;
    std::mutex mutex_;
};

cJSON* KnowledgeToJsonObject(const Knowledge& item);
std::string KnowledgeListToJson(const std::vector<Knowledge>& items);
Knowledge KnowledgeFromJsonObject(const cJSON* object);

}  // namespace vm
