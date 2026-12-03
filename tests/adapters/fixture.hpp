#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>

namespace test {
namespace fs = std::filesystem;

inline void require(bool condition, const char* reason) {
  if (!condition) {
    throw std::runtime_error(reason);
  }
}

class Directory {
 public:
  Directory() {
    std::random_device random;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    path = fs::temp_directory_path() /
           ("wide-tree-e1-" + std::to_string(stamp) + "-" + std::to_string(random()));
    require(fs::create_directory(path), "fixture creation");
  }
  Directory(const Directory&) = delete;
  Directory& operator=(const Directory&) = delete;
  ~Directory() {
    std::error_code error;
    fs::remove_all(path, error);
  }

  fs::path path;
};

inline void touch(const fs::path& path) {
  std::ofstream out(path, std::ios::binary);
  out << "wide-tree filesystem fixture";
  out.close();
  require(static_cast<bool>(out), "fixture file write");
}
}  // namespace test
