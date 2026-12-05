#ifndef DYNAMO_ATOMIC_PUBLISH_HPP
#define DYNAMO_ATOMIC_PUBLISH_HPP

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <string>
#include <string_view>
#include <system_error>

#include <unistd.h>

namespace dynamo::io {

// Each writer owns a private file in the destination directory. Readers see
// the previous file or one complete replacement; concurrent writers commit
// in rename order. An interrupted writer's private file cannot block a retry.
inline bool atomic_publish(const std::filesystem::path &destination,
                           std::string_view contents, std::string &why) {
  why.clear();
  if (destination.filename().empty() || destination.native().find('\0') != std::string::npos) {
    why = "invalid publication path";
    return false;
  }
  const char *pattern = destination.filename().native().starts_with(".dynamo-publish-")
                            ? ".dynamo-stage-XXXXXX"
                            : ".dynamo-publish-XXXXXX";
  std::string temporary = (destination.parent_path() / pattern).string();
  int fd = ::mkstemp(temporary.data());
  if (fd < 0) {
    const int error = errno;
    why = "cannot create private file for '" + destination.string() + "': " +
          std::error_code(error, std::generic_category()).message();
    return false;
  }
  // Own only this call's private path, including during an exception.
  struct Pending {
    const std::string &path;
    int fd;
    bool committed = false;
    ~Pending() {
      if (fd >= 0) ::close(fd);
      if (!committed) ::unlink(path.c_str());
    }
  } pending{temporary, fd};
  auto fail = [&](const char *action, int error) {
    why = std::string(action) + " '" + destination.string() + "': " +
          std::error_code(error, std::generic_category()).message();
    return false;
  };
  while (!contents.empty()) {
    const auto count = std::min(contents.size(),
                                static_cast<std::size_t>(std::numeric_limits<ssize_t>::max()));
    const ssize_t written = ::write(fd, contents.data(), count);
    if (written < 0 && errno == EINTR) continue;
    if (written <= 0) return fail("cannot write", written == 0 ? EIO : errno);
    contents.remove_prefix(static_cast<std::size_t>(written));
  }
  int synced;
  do { synced = ::fsync(fd); } while (synced < 0 && errno == EINTR);
  if (synced < 0) return fail("cannot sync", errno);
  pending.fd = -1; // Linux releases the descriptor even on close failure.
  if (::close(fd) < 0) return fail("cannot close", errno);
  if (::rename(temporary.c_str(), destination.c_str()) < 0)
    return fail("cannot publish", errno);
  pending.committed = true;
  return true;
}

} // namespace dynamo::io

#endif
