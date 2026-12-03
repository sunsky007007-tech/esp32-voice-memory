#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "vm_storage.h"
#include "vm_time.h"
#include "vm_todo.h"
#include "vm_types.h"

namespace vm {

class IdeaManager {
  public:
    IdeaManager(Storage& storage, Clock& clock, std::string root);

    bool Init(std::string& error);
    bool Create(const std::string& content, const std::string& category, const std::string& tags,
                Idea& out, std::string& error);
    bool List(const std::string& category, const std::string& status, int limit,
              std::vector<Idea>& out, std::string& error);
    bool Get(const std::string& id, Idea& out, std::string& error);
    bool Convert(const std::string& id, const TodoDraft& schedule, TodoManager& todos, Todo& out,
                 std::string& error);
    bool Delete(const std::string& id, std::string& error);
    std::string ExportJson();

  private:
    std::string Path() const;
    bool Load(std::vector<Idea>& out);
    bool Save(const std::vector<Idea>& items);

    Storage& storage_;
    Clock& clock_;
    std::string root_;
    std::mutex mutex_;
};

cJSON* IdeaToJsonObject(const Idea& idea);
std::string IdeaListToJson(const std::vector<Idea>& ideas);
Idea IdeaFromJsonObject(const cJSON* object);

}  // namespace vm
