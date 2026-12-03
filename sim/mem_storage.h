#pragma once

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "vm_storage.h"

namespace vm {

class MemoryStorage : public Storage {
  public:
    bool ReadFile(const std::string& path, std::string& out) override {
        auto it = files_.find(path);
        if (it == files_.end()) {
            return false;
        }
        out = it->second;
        return true;
    }

    bool WriteFileAtomic(const std::string& path, const std::string& data) override {
        auto it = files_.find(path);
        if (it != files_.end()) {
            files_[path + ".bak"] = it->second;
        }
        files_[path] = data;
        return true;
    }

    bool Exists(const std::string& path) override {
        return files_.count(path) != 0 || dirs_.count(path) != 0;
    }

    bool RemoveFile(const std::string& path) override {
        files_.erase(path);
        return true;
    }

    bool Rename(const std::string& from, const std::string& to) override {
        auto it = files_.find(from);
        if (it == files_.end()) {
            return false;
        }
        files_[to] = it->second;
        files_.erase(it);
        return true;
    }

    bool MakeDirs(const std::string& path) override {
        std::string current;
        for (size_t i = 0; i < path.size(); ++i) {
            current.push_back(path[i]);
            if (path[i] == '/' && current.size() > 1) {
                dirs_.insert(current.substr(0, current.size() - 1));
            }
        }
        dirs_.insert(path);
        return true;
    }

    std::vector<std::string> ListDir(const std::string& path) override {
        std::vector<std::string> names;
        std::string prefix = path;
        if (!prefix.empty() && prefix.back() != '/') {
            prefix += "/";
        }
        for (const auto& entry : files_) {
            if (entry.first.compare(0, prefix.size(), prefix) != 0) {
                continue;
            }
            std::string rest = entry.first.substr(prefix.size());
            if (rest.find('/') != std::string::npos) {
                continue;
            }
            names.push_back(rest);
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    void Reset() {
        files_.clear();
        dirs_.clear();
    }

    const std::map<std::string, std::string>& files() const { return files_; }

  private:
    std::map<std::string, std::string> files_;
    std::set<std::string> dirs_;
};

}  // namespace vm
