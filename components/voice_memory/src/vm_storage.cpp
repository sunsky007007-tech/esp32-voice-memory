#include "vm_storage.h"

#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>

namespace vm {
namespace {

bool PathExists(const std::string& path) {
    struct stat st;
    return ::stat(path.c_str(), &st) == 0;
}

bool WriteAll(const std::string& path, const std::string& data) {
    FILE* file = std::fopen(path.c_str(), "wb");
    if (file == nullptr) {
        return false;
    }
    size_t written = data.empty() ? 0 : std::fwrite(data.data(), 1, data.size(), file);
    bool ok = (written == data.size());
    if (std::fflush(file) != 0) {
        ok = false;
    }
    if (::fsync(fileno(file)) != 0) {
        ok = false;
    }
    if (std::fclose(file) != 0) {
        ok = false;
    }
    return ok;
}

}  // namespace

bool PosixStorage::ReadFile(const std::string& path, std::string& out) {
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        return false;
    }
    out.clear();
    char buffer[4096];
    while (true) {
        size_t n = std::fread(buffer, 1, sizeof(buffer), file);
        if (n > 0) {
            out.append(buffer, n);
        }
        if (n < sizeof(buffer)) {
            break;
        }
    }
    std::fclose(file);
    return true;
}

bool PosixStorage::WriteFileAtomic(const std::string& path, const std::string& data) {
    std::string tmp = path + ".tmp";
    std::string bak = path + ".bak";
    bool had_original = PathExists(path);
    bool backed_up = false;
    if (had_original) {
        std::remove(bak.c_str());
        backed_up = (std::rename(path.c_str(), bak.c_str()) == 0);
        if (!backed_up) {
            // 无法移动原文件时不冒险覆盖
            return false;
        }
    }
    if (!WriteAll(tmp, data)) {
        std::remove(tmp.c_str());
        if (backed_up) {
            std::rename(bak.c_str(), path.c_str());
        }
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        if (backed_up) {
            std::rename(bak.c_str(), path.c_str());
        }
        return false;
    }
    return true;
}

bool PosixStorage::Exists(const std::string& path) {
    return PathExists(path);
}

bool PosixStorage::RemoveFile(const std::string& path) {
    if (!PathExists(path)) {
        return true;
    }
    return std::remove(path.c_str()) == 0;
}

bool PosixStorage::Rename(const std::string& from, const std::string& to) {
    return std::rename(from.c_str(), to.c_str()) == 0;
}

bool PosixStorage::MakeDirs(const std::string& path) {
    if (path.empty() || path == "/") {
        return true;
    }
    std::string current;
    size_t i = 0;
    if (path[0] == '/') {
        current = "/";
        i = 1;
    }
    while (i <= path.size()) {
        size_t next = path.find('/', i);
        if (next == std::string::npos) {
            next = path.size();
        }
        std::string part = path.substr(i, next - i);
        if (!part.empty()) {
            if (!current.empty() && current.back() != '/') {
                current += "/";
            }
            current += part;
            if (!PathExists(current)) {
                if (::mkdir(current.c_str(), 0777) != 0 && errno != EEXIST) {
                    return false;
                }
            }
        }
        if (next == path.size()) {
            break;
        }
        i = next + 1;
    }
    return true;
}

std::vector<std::string> PosixStorage::ListDir(const std::string& path) {
    std::vector<std::string> names;
    DIR* dir = ::opendir(path.c_str());
    if (dir == nullptr) {
        return names;
    }
    struct dirent* entry = nullptr;
    while ((entry = ::readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        names.push_back(name);
    }
    ::closedir(dir);
    return names;
}

}  // namespace vm
