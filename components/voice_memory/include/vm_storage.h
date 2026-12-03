#pragma once

#include <string>
#include <vector>

namespace vm {

// 文件存储抽象。设备端用 FATFS（POSIX 兼容），测试端用内存实现。
class Storage {
  public:
    virtual ~Storage() = default;

    virtual bool ReadFile(const std::string& path, std::string& out) = 0;
    virtual bool WriteFileAtomic(const std::string& path, const std::string& data) = 0;
    virtual bool Exists(const std::string& path) = 0;
    virtual bool RemoveFile(const std::string& path) = 0;
    virtual bool Rename(const std::string& from, const std::string& to) = 0;
    virtual bool MakeDirs(const std::string& path) = 0;
    // 返回目录下的文件名（不含路径）。目录不存在时返回空。
    virtual std::vector<std::string> ListDir(const std::string& path) = 0;
};

// POSIX 实现：ESP-IDF FATFS 与 macOS/Linux 均可直接用。
class PosixStorage : public Storage {
  public:
    bool ReadFile(const std::string& path, std::string& out) override;
    bool WriteFileAtomic(const std::string& path, const std::string& data) override;
    bool Exists(const std::string& path) override;
    bool RemoveFile(const std::string& path) override;
    bool Rename(const std::string& from, const std::string& to) override;
    bool MakeDirs(const std::string& path) override;
    std::vector<std::string> ListDir(const std::string& path) override;
};

}  // namespace vm
