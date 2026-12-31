#include "ZethaJOURNAL.hpp"

#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>

namespace {

using zetha::journal::Errc;
using zetha::journal::Error;
using zetha::journal::KvJournalOp;
using zetha::journal::Position;
using zetha::journal::replay;
using zetha::journal::write_kv_record;

template <class T>
bool has_error(const std::variant<T, Error>& result, Errc expected) {
  const auto* error = std::get_if<Error>(&result);
  return error && error->code == expected;
}

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(EXIT_FAILURE);
  }
}

struct Journal {
  std::ostringstream stream{"preamble", std::ios::out | std::ios::binary};
  const std::uint64_t begin = stream.str().size();
  std::uint64_t end = begin;
  std::uint64_t lsn = 41;

  void append(KvJournalOp op, std::uint64_t txn, std::string_view key = {},
              std::string_view value = {}) {
    const auto result = write_kv_record(stream, end, op, key, value, lsn++, txn);
    expect(std::holds_alternative<std::uint64_t>(result), "journal record write failed");
    end = std::get<std::uint64_t>(result);
  }
};

} // namespace

int main() {
  Journal journal;
  const std::string key(64, 'k');
  const std::string value{"a\0b", 3};
  journal.append(KvJournalOp::TxnBegin, 5);
  journal.append(KvJournalOp::Put, 5, "old", "data");
  journal.append(KvJournalOp::TxnEnd, 5);
  const auto first_end = journal.end;
  journal.append(KvJournalOp::TxnBegin, 6);
  journal.append(KvJournalOp::Put, 6, key, value);
  journal.append(KvJournalOp::Erase, 6, "old");
  journal.append(KvJournalOp::Defragment, 6);
  journal.append(KvJournalOp::TxnEnd, 6);

  const auto bytes = journal.stream.str();
  const auto legacy_header = bytes.data() + journal.begin;
  const std::uint64_t legacy_lsn = 41;
  const std::uint64_t legacy_txn = 5;
  expect(legacy_header[0] == 16 && std::string_view(legacy_header + 1, 11) ==
                                      std::string_view("\0\0\0\0\0\0\0\0\0\0\0", 11) &&
             std::memcmp(legacy_header + 12, &legacy_lsn, sizeof(legacy_lsn)) == 0 &&
             std::memcmp(legacy_header + 20, &legacy_txn, sizeof(legacy_txn)) == 0,
         "record bytes differ from the legacy format");

  std::istringstream input(bytes);
  std::map<std::string, std::string> rows;
  auto result = replay(input, journal.begin, journal.end, rows);
  const auto* last = std::get_if<Position>(&result);
  expect(last && last->end == journal.end && last->lsn == 48 && last->txn_id == 6,
         "last committed position is incorrect");
  expect(rows.size() == 1 && rows.contains(key) && rows.at(key) == value,
         "transaction replay should apply the put and erase in order");

  for (auto size = first_end; size < journal.end; ++size) {
    std::istringstream truncated(bytes.substr(0, size));
    rows.clear();
    result = replay(truncated, journal.begin, journal.end, rows);
    last = std::get_if<Position>(&result);
    expect(last && last->end == first_end && last->lsn == 43 && last->txn_id == 5,
           "replay should recover the commit before the truncated tail");
    expect(rows.size() == 1 && rows.contains("old"), "uncommitted changes leaked through replay");
  }

  rows.clear();
  result = replay(input, journal.begin, first_end, rows);
  last = std::get_if<Position>(&result);
  expect(last && last->end == first_end && rows.size() == 1 && rows.contains("old"),
         "replay read beyond the published end");

  auto corrupted_bytes = bytes;
  corrupted_bytes[first_end] = static_cast<char>(KvJournalOp::TxnEnd);
  std::istringstream orphaned(corrupted_bytes);
  rows.clear();
  expect(has_error(replay(orphaned, journal.begin, journal.end, rows), Errc::Corrupt),
         "orphan commit must be rejected");

  const auto record_header_size = sizeof(zetha::journal::KvJournalRecordHeader);
  std::istringstream malformed_bounds(bytes);
  rows.clear();
  expect(has_error(replay(malformed_bounds, journal.begin, first_end - record_header_size - 1, rows),
                   Errc::Corrupt),
         "payload crossing the logical journal end must be rejected");

  const auto invalid = write_kv_record(journal.stream, journal.end, KvJournalOp::Erase,
                                      "old", "unexpected value", 49, 7);
  expect(has_error(invalid, Errc::InvalidArgument) && journal.stream.str() == bytes,
         "invalid write must leave the journal unchanged");
  const auto exhausted = write_kv_record(journal.stream, journal.end, KvJournalOp::TxnBegin,
                                        {}, {}, std::numeric_limits<std::uint64_t>::max(), 7);
  expect(has_error(exhausted, Errc::JournalError) && journal.stream.str() == bytes,
         "sequence exhaustion must leave the journal unchanged");
}
