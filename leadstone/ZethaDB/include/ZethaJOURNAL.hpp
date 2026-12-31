#pragma once

#include <algorithm>
#include <cstdint>
#include <istream>
#include <limits>
#include <map>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace zetha::journal {

enum class Errc {
  Io,
  Corrupt,
  InvalidArgument,
  JournalError,
};

struct Error {
  Errc code;
  std::string message;
};

template <class T>
using Expected = std::variant<T, Error>;

enum class KvJournalOp : std::uint8_t {
  Put = 1,
  Erase = 2,
  TxnBegin = 16,
  TxnEnd = 17,
  Defragment = 18,
};

// ZethaStorage's existing journal format: a packed v1 header followed by
// key_len key bytes and value_len value bytes. Retain its native byte order.
#pragma pack(push, 1)
struct KvJournalRecordHeader {
  std::uint8_t op = 0;
  std::uint8_t reserved = 0;
  std::uint16_t flags = 0;
  std::uint32_t key_len = 0;
  std::uint32_t value_len = 0;
  std::uint64_t lsn = 0;
  std::uint64_t txn_id = 0;
};
#pragma pack(pop)
static_assert(sizeof(KvJournalRecordHeader) == 28);

struct Position {
  std::uint64_t end;
  std::uint64_t lsn = 0;
  std::uint64_t txn_id = 0;
};

namespace detail {

inline constexpr auto max_offset = static_cast<std::uint64_t>(
    std::numeric_limits<std::streamoff>::max());
inline constexpr auto max_transfer = static_cast<std::uint64_t>(
    std::numeric_limits<std::streamsize>::max());
inline constexpr auto max_sequence = std::numeric_limits<std::uint64_t>::max();

inline bool valid_payload(KvJournalOp op, std::uint64_t key_size, std::uint64_t value_size) {
  switch (op) {
    case KvJournalOp::Put:
      return key_size != 0;
    case KvJournalOp::Erase:
      return key_size != 0 && value_size == 0;
    case KvJournalOp::TxnBegin:
    case KvJournalOp::TxnEnd:
    case KvJournalOp::Defragment:
      return key_size == 0 && value_size == 0;
  }
  return false;
}

} // namespace detail

// Write one record at a caller-managed offset. The caller serializes access,
// flushes the transaction, and publishes end only after its TxnEnd is written.
inline Expected<std::uint64_t> write_kv_record(
    std::ostream& out, std::uint64_t at, KvJournalOp op, std::string_view key,
    std::string_view value, std::uint64_t lsn, std::uint64_t txn_id) {
  constexpr auto max_field = std::numeric_limits<std::uint32_t>::max();
  if (key.size() > max_field || value.size() > max_field ||
      key.size() > detail::max_transfer || value.size() > detail::max_transfer)
    return Error{Errc::InvalidArgument, "journal entry too large"};
  if (!detail::valid_payload(op, key.size(), value.size()) || lsn == 0 || txn_id == 0)
    return Error{Errc::InvalidArgument, "invalid journal record"};

  const auto bytes = sizeof(KvJournalRecordHeader) + std::uint64_t{key.size()} + value.size();
  if (at > detail::max_offset || bytes > detail::max_offset - at ||
      lsn == detail::max_sequence || txn_id == detail::max_sequence)
    return Error{Errc::JournalError, "journal capacity exhausted"};

  KvJournalRecordHeader header{};
  header.op = static_cast<std::uint8_t>(op);
  header.key_len = static_cast<std::uint32_t>(key.size());
  header.value_len = static_cast<std::uint32_t>(value.size());
  header.lsn = lsn;
  header.txn_id = txn_id;
  out.seekp(static_cast<std::streamoff>(at), std::ios::beg);
  out.write(reinterpret_cast<const char*>(&header), sizeof(header));
  if (!key.empty()) out.write(key.data(), static_cast<std::streamsize>(key.size()));
  if (!value.empty()) out.write(value.data(), static_cast<std::streamsize>(value.size()));
  if (!out) return Error{Errc::Io, "journal write failed"};
  return at + bytes;
}

// Apply committed transactions from [begin, end) to rows. A truncated final
// transaction is ignored. The stream contents must be stable during replay.
// On error, discard rows; use a temporary map when publishing a snapshot.
inline Expected<Position> replay(std::istream& in, std::uint64_t begin, std::uint64_t end,
                                 std::map<std::string, std::string>& rows) {
  if (end < begin || end > detail::max_offset)
    return Error{Errc::Corrupt, "journal offsets"};
  Position committed{begin};
  if (begin == end) return committed;

  in.seekg(0, std::ios::end);
  const auto file_end = in.tellg();
  if (file_end < 0 || static_cast<std::uint64_t>(file_end) < begin)
    return Error{Errc::Io, "cannot read journal region"};
  const auto readable_end = std::min(end, static_cast<std::uint64_t>(file_end));
  in.seekg(static_cast<std::streamoff>(begin), std::ios::beg);
  if (!in) return Error{Errc::Io, "cannot seek to journal region"};

  std::uint64_t offset = begin;
  std::uint64_t last_lsn = 0;
  std::optional<std::uint64_t> txn_id;
  std::uint64_t first_record = begin;
  while (readable_end - offset >= sizeof(KvJournalRecordHeader)) {
    KvJournalRecordHeader header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in) return Error{Errc::Io, "journal header read failed"};
    offset += sizeof(header);
    const auto payload = static_cast<std::uint64_t>(header.key_len) + header.value_len;
    if (payload > end - offset) return Error{Errc::Corrupt, "journal entry bounds"};
    if (payload > readable_end - offset) break;

    const auto op = static_cast<KvJournalOp>(header.op);
    if (!detail::valid_payload(op, header.key_len, header.value_len))
      return Error{Errc::Corrupt, "invalid journal record"};
    if (header.lsn <= last_lsn || header.lsn == detail::max_sequence)
      return Error{Errc::Corrupt, "invalid journal lsn"};
    last_lsn = header.lsn;

    if (op == KvJournalOp::TxnBegin) {
      if (txn_id || header.txn_id <= committed.txn_id ||
          header.txn_id == detail::max_sequence)
        return Error{Errc::Corrupt, "invalid transaction sequence"};
      txn_id = static_cast<std::uint64_t>(header.txn_id);
      first_record = offset;
    } else if (!txn_id || *txn_id != header.txn_id) {
      return Error{Errc::Corrupt, "orphan journal record"};
    }

    if (op == KvJournalOp::TxnEnd) {
      // Re-read the validated transaction only after its commit marker. This
      // needs at most one record of scratch space, even for large compactions.
      const auto records_end = offset - sizeof(header);
      in.seekg(static_cast<std::streamoff>(first_record), std::ios::beg);
      if (!in) return Error{Errc::Io, "cannot seek to committed transaction"};
      while (first_record < records_end) {
        KvJournalRecordHeader record{};
        in.read(reinterpret_cast<char*>(&record), sizeof(record));
        if (!in) return Error{Errc::Io, "journal header read failed"};
        const auto record_op = static_cast<KvJournalOp>(record.op);
        std::string key(record.key_len, '\0');
        std::string value(record.value_len, '\0');
        if (!key.empty()) in.read(key.data(), static_cast<std::streamsize>(key.size()));
        if (!value.empty()) in.read(value.data(), static_cast<std::streamsize>(value.size()));
        if (!in) return Error{Errc::Io, "journal payload read failed"};
        if (record_op == KvJournalOp::Put) rows.insert_or_assign(std::move(key), std::move(value));
        if (record_op == KvJournalOp::Erase) rows.erase(key);
        first_record += sizeof(record) + std::uint64_t{record.key_len} + record.value_len;
      }
      in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
      if (!in) return Error{Errc::Io, "cannot seek past committed transaction"};
      txn_id.reset();
      committed = Position{offset, header.lsn, header.txn_id};
    } else if (payload != 0) {
      if (header.key_len > detail::max_transfer || header.value_len > detail::max_transfer ||
          header.key_len > std::string{}.max_size() || header.value_len > std::string{}.max_size())
        return Error{Errc::Corrupt, "journal entry too large"};
      offset += payload;
      in.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
      if (!in) return Error{Errc::Io, "cannot seek past journal payload"};
    }
  }
  return committed;
}

} // namespace zetha::journal
