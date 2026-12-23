#pragma once

#include <cerrno>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace polyflow::monitor_detail {

namespace fs = std::filesystem;

inline fs::path directory() {
  return fs::path("/tmp") / ("polyflow-" + std::to_string(::geteuid()));
}

inline bool valid_id(std::string_view id) {
  return !id.empty() && id.size() <= 128 &&
      id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") ==
          std::string_view::npos;
}

inline bool private_directory(const fs::path& path) {
  struct stat info{};
  return ::lstat(path.c_str(), &info) == 0 && S_ISDIR(info.st_mode) &&
      info.st_uid == ::geteuid() && (info.st_mode & 0777) == 0700;
}

inline std::string display_name(std::string name) {
  for (auto& ch : name) {
    const auto byte = static_cast<unsigned char>(ch);
    if (byte < 32 || byte == 127) ch = ' ';
  }
  return name;
}

struct task_status {
  std::uint64_t id;
  unsigned state;
  std::string name;
};

struct snapshot {
  pid_t pid;
  bool finished;
  std::vector<task_status> tasks;
};

inline std::optional<snapshot> read_snapshot(std::string_view id) {
  if (!valid_id(id) || !private_directory(directory())) return std::nullopt;
  const auto endpoint = directory() / id;
  if (!private_directory(endpoint)) return std::nullopt;

  std::ifstream input(endpoint / "state");
  std::string version;
  snapshot data{};
  if (!(input >> version >> data.pid >> data.finished) || version != "polyflow-1" ||
      data.pid <= 0 || (::kill(data.pid, 0) != 0 && errno != EPERM))
    return std::nullopt;

  task_status task{};
  while (input >> std::ws && input.peek() != std::char_traits<char>::eof()) {
    if (!(input >> task.id >> task.state >> std::quoted(task.name))) return std::nullopt;
    task.name = display_name(std::move(task.name));
    data.tasks.push_back(std::move(task));
  }
  if (input.bad()) return std::nullopt;
  return data;
}

class publisher {
  fs::path endpoint_;

public:
  explicit publisher(std::string_view id) {
    if (!valid_id(id)) throw std::invalid_argument("invalid taskflow ID");
    const auto base = directory();
    if ((::mkdir(base.c_str(), 0700) != 0 && errno != EEXIST) || !private_directory(base))
      throw std::runtime_error("could not open private Polyflow monitor directory");
    endpoint_ = base / id;
    if (::mkdir(endpoint_.c_str(), 0700) != 0)
      throw std::runtime_error("could not create monitor endpoint: " + endpoint_.string());
  }

  publisher(const publisher&) = delete;
  publisher& operator=(const publisher&) = delete;

  ~publisher() {
    std::error_code error;
    fs::remove(endpoint_ / "state.tmp", error);
    fs::remove(endpoint_ / "state", error);
    fs::remove(endpoint_, error);
  }

  void write(const snapshot& data) const {
    const auto temporary = endpoint_ / "state.tmp";
    std::ofstream output;
    output.exceptions(std::ios::failbit | std::ios::badbit);
    output.open(temporary);
    output << "polyflow-1 " << data.pid << ' ' << data.finished << '\n';
    for (const auto& task : data.tasks)
      output << task.id << ' ' << task.state << ' ' << std::quoted(display_name(task.name)) << '\n';
    output.close();
    fs::rename(temporary, endpoint_ / "state");
  }
};

} // namespace polyflow::monitor_detail
