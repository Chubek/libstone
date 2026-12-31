#include "ZethaSESSION.hpp"
#include "ZethaMEM.hpp"
#include "ZethaRDB.hpp"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <type_traits>
#include <utility>

namespace {

namespace fs = std::filesystem;
using zetha::session::ZethaSession;

int failures = 0;

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    ++failures;
  }
}

void test_mem_session(const fs::path& directory) {
  using namespace zethamem::memv2;

  ZethaSession<MemDB> session;
  static_assert(!std::is_copy_constructible_v<decltype(session)>);
  expect(!session.is_open() && session.get() == nullptr, "new session is closed");
  session.emplace(Mode::PureRAM);
  auto* original = session.get();
  expect(session->put("/kept", {}).is_ok(), "write to in-memory backend");

  const auto open_mmap = [&](const fs::path& path) {
    return session.open_with(
        [&](MemDB& candidate) { return candidate.open_mmap(path.string()); },
        [](const auto& status) { return status.is_ok(); },
        Mode::MMapBacked);
  };
  const auto failed = open_mmap(directory / "missing-parent" / "data.bin");
  expect(failed.is_err(), "failed open returns the backend error");
  expect(session.get() == original, "failed open preserves the active backend");
  auto kept = session->get("/kept");
  expect(kept.is_ok() && kept.unwrap().has_value(), "failed open preserves active data");

  auto opened = open_mmap(directory / "data.bin");
  expect(opened.is_ok() && session.is_open(), "successful open activates the mapped backend");
  auto old = session->get("/kept");
  expect(old.is_ok() && !old.unwrap().has_value(), "successful open replaces the active data");
  expect(session->put("/persisted", {}).is_ok(), "write to mapped backend");

  auto moved = std::move(session);
  expect(!session.is_open() && moved.is_open(), "move transfers the handle and closes the source");
  moved.close();
  moved.close();
  expect(!moved.is_open() && moved.get() == nullptr, "close releases the handle and is idempotent");

  opened = open_mmap(directory / "data.bin");
  expect(opened.is_ok(), "mapped data reopens");
  if (opened.is_ok()) {
    auto persisted = session->get("/persisted");
    expect(persisted.is_ok() && persisted.unwrap().has_value(), "mapped write survives close and reopen");
  }
}

void test_rdb_session(const fs::path& directory) {
  using namespace zetha::rdb;

  const auto path = (directory / "data.zdb").string();
  CreateOptions options;
  options.schema_text = "database app; table users (id text primary key);";
  auto created = ZethaRDB::create(path, options);
  expect(static_cast<bool>(created), "RDB factory creates the database");
  if (!created) return;

  ZethaSession<ZethaRDB> session;
  session.emplace(std::move(*created.value));
  auto inserted = session->insert("users", {{"id", Value::Text("one")}});
  expect(static_cast<bool>(inserted), "RDB session writes through to active backend");
  session.close();

  auto reopened = ZethaRDB::open(path, {.read_only = true});
  expect(static_cast<bool>(reopened), "RDB factory reopens the database");
  if (!reopened) return;
  session.emplace(std::move(*reopened.value));
  auto row = session->get("users", "one");
  expect(row && row.value->has_value(), "RDB session retrieves the persisted row");
  auto rejected = session->insert("users", {{"id", Value::Text("two")}});
  expect(!rejected && rejected.error->code == RdbErrc::Unsupported, "RDB session preserves read-only mode");
}

} // namespace

int main() {
  std::string pattern = (fs::temp_directory_path() / "zetha-session-XXXXXX").string();
  const char* directory = ::mkdtemp(pattern.data());
  if (!directory) {
    std::cerr << "cannot create session test directory\n";
    return EXIT_FAILURE;
  }
  const fs::path workspace(directory);
  test_mem_session(workspace);
  test_rdb_session(workspace);
  std::error_code cleanup_error;
  fs::remove_all(workspace, cleanup_error);
  expect(!cleanup_error, "cannot clean up session test directory");
  return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
