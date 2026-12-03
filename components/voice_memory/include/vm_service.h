#pragma once

#include <string>

#include "vm_idea.h"
#include "vm_knowledge.h"
#include "vm_storage.h"
#include "vm_time.h"
#include "vm_todo.h"

namespace vm {

class Service {
  public:
    Service(Storage& storage, Clock& clock, std::string root);

    bool Init(std::string& error);

    TodoManager& todos() { return todos_; }
    IdeaManager& ideas() { return ideas_; }
    KnowledgeManager& knowledge() { return knowledge_; }
    Clock& clock() { return clock_; }
    const std::string& root() const { return root_; }

    // 今日概览：待办、想法、知识数量
    std::string SummaryJson(const std::string& date, std::string& error);
    bool Backup(std::string& error);
    std::string ExportJson();

    // 把待办渲染成墨水屏状态卡文本
    std::string StatusCardText(const std::string& date);

  private:
    Clock& clock_;
    std::string root_;
    TodoManager todos_;
    IdeaManager ideas_;
    KnowledgeManager knowledge_;
};

}  // namespace vm
