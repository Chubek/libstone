#pragma once

/*
  ZethaLOG.hpp
  ------------
  Append-only, log-structured durability store for ZethaDB.

  Features:
    - Monotonically increasing sequence numbers and timestamps per record.
    - Opaque byte payloads (callers serialize; e.g. SerdeTk upstream).
    - Framed records: length prefix + CRC32 checksum + payload.
    - Checksum mismatch or truncated frame => corruption stops iteration.
    - Crash recovery: scan tail of active segment, truncate partial records.
    - Segmented storage: directory of fixed-size segment files with rollover.
    - Retention policies: max age, max segment count, max total size.
    - Sequential and range iteration from seq or timestamp.
    - Replay hooks for cache warm-up (e.g. repopulating ZethaMEM).
    - Configurable sync mode: buffered (default) or fsync-on-append.
    - ZethaQUERY integration for range scans by seq / timestamp.

  Notes:
    - Header-only, no new third-party dependencies.
    - In-place updates/deletes, secondary indexes, random-access lookups,
      compression, and networking are out of scope.
    - Follows ZethaDB conventions: zetha::log namespace, Errc/Error/Expected
      error model, C++ native DSL configuration.
*/

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "ZethaQUERY.hpp"

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#else
#include <fcntl.h>
#include <io.h>
#endif

namespace zetha::log {

// ============================================================
// 1) Error model
// ============================================================

enum class Errc : std::uint16_t {
    Ok = 0,
    IoError,
    Corrupt,
    InvalidArgument,
    NotFound,
    SegmentFull,
    Unsupported,
    InternalError,
};

struct Error {
    Errc code{Errc::Ok};
    std::string message;

    explicit operator bool() const noexcept { return code != Errc::Ok; }
};

template <class T>
struct ExpectedType {
    using type = std::variant<T, Error>;
};
template <>
struct ExpectedType<void> {
    using type = std::optional<Error>;
};
template <class T>
using Expected = typename ExpectedType<T>::type;

inline bool holds_error(const Expected<void>& e) {
    return e.has_value();
}
template <class T>
inline bool holds_error(const Expected<T>& e) {
    return std::holds_alternative<Error>(e);
}

// ============================================================
// 2) CRC32 (table-driven, no external deps)
// ============================================================

namespace detail {

constexpr std::uint32_t crc32_table[256] = {
    0x00000000u, 0x77073096u, 0xEE0E612Cu, 0x990951BAu,
    0x076DC419u, 0x706AF48Fu, 0xE963A535u, 0x9E6495A3u,
    0x0EDB8832u, 0x79DCB8A4u, 0xE0D5E91Eu, 0x97D2D988u,
    0x09B64C2Bu, 0x7EB17CBDu, 0xE7B82D07u, 0x90BF1D91u,
    0x1DB71064u, 0x6AB020F2u, 0xF3B97148u, 0x84BE41DEu,
    0x1ADAD47Du, 0x6DDDE4EBu, 0xF4D4B551u, 0x83D385C7u,
    0x136C9856u, 0x646BA8C0u, 0xFD62F97Au, 0x8A65C9ECu,
    0x14015C4Fu, 0x63066CD9u, 0xFA0F3D63u, 0x8D080DF5u,
    0x3B6E20C8u, 0x4C69105Eu, 0xD56041E4u, 0xA2677172u,
    0x3C03E4D1u, 0x4B04D447u, 0xD20D85FDu, 0xA50AB56Bu,
    0x35B5A8FAu, 0x42B2986Cu, 0xDBBBC9D6u, 0xACBCF940u,
    0x32D86CE3u, 0x45DF5C75u, 0xDCD60DCFu, 0xABD13D59u,
    0x26D930ACu, 0x51DE003Au, 0xC8D75180u, 0xBFD06116u,
    0x21B4F4B5u, 0x56B3C423u, 0xCFBA9599u, 0xB8BDA50Fu,
    0x2802B89Eu, 0x5F058808u, 0xC60CD9B2u, 0xB10BE924u,
    0x2F6F7C87u, 0x58684C11u, 0xC1611DABu, 0xB6662D3Du,
    0x76DC4190u, 0x01DB7106u, 0x98D220BCu, 0xEFD5102Au,
    0x71B18589u, 0x06B6B51Fu, 0x9FBFE4A5u, 0xE8B8D433u,
    0x7807C9A2u, 0x0F00F934u, 0x9609A88Eu, 0xE10E9818u,
    0x7F6A0DBBu, 0x086D3D2Du, 0x91646C97u, 0xE6635C01u,
    0x6B6B51F4u, 0x1C6C6162u, 0x856530D8u, 0xF262004Eu,
    0x6C0695EDu, 0x1B01A57Bu, 0x8208F4C1u, 0xF50FC457u,
    0x65B0D9C6u, 0x12B7E950u, 0x8BBEB8EAu, 0xFCB9887Cu,
    0x62DD1DDFu, 0x15DA2D49u, 0x8CD37CF3u, 0xFBD44C65u,
    0x4DB26158u, 0x3AB551CEu, 0xA3BC0074u, 0xD4BB30E2u,
    0x4ADFA541u, 0x3DD895D7u, 0xA4D1C46Du, 0xD3D6F4FBu,
    0x4369E96Au, 0x346ED9FCu, 0xAD678846u, 0xDA60B8D0u,
    0x44042D73u, 0x33031DE5u, 0xAA0A4C5Fu, 0xDD0D7CC9u,
    0x5005713Cu, 0x270241AAu, 0xBE0B1010u, 0xC90C2086u,
    0x5768B525u, 0x206F85B3u, 0xB966D409u, 0xCE61E49Fu,
    0x5EDEF90Eu, 0x29D9C998u, 0xB0D09822u, 0xC7D7A8B4u,
    0x59B33D17u, 0x2EB40D81u, 0xB7BD5C3Bu, 0xC0BA6CADu,
    0xEDB88320u, 0x9ABFB3B6u, 0x03B6E20Cu, 0x74B1D29Au,
    0xEAD54739u, 0x9DD277AFu, 0x04DB2615u, 0x73DC1683u,
    0xE3630B12u, 0x94643B84u, 0x0D6D6A3Eu, 0x7A6A5AA8u,
    0xE40ECF0Bu, 0x9309FF9Du, 0x0A00AE27u, 0x7D079EB1u,
    0xF00F9344u, 0x8708A3D2u, 0x1E01F268u, 0x6906C2FEu,
    0xF762575Du, 0x806567CBu, 0x196C3671u, 0x6E6B06E7u,
    0xFED41B76u, 0x89D32BE0u, 0x10DA7A5Au, 0x67DD4ACCu,
    0xF9B9DF6Fu, 0x8EBEEFF9u, 0x17B7BE43u, 0x60B08ED5u,
    0xD6D6A3E8u, 0xA1D1937Eu, 0x38D8C2C4u, 0x4FDFF252u,
    0xD1BB67F1u, 0xA6BC5767u, 0x3FB506DDu, 0x48B2364Bu,
    0xD80D2BDAu, 0xAF0A1B4Cu, 0x36034AF6u, 0x41047A60u,
    0xDF60EFC3u, 0xA867DF55u, 0x316E8EEFu, 0x4669BE79u,
    0xCB61B38Cu, 0xBC66831Au, 0x256FD2A0u, 0x5268E236u,
    0xCC0C7795u, 0xBB0B4703u, 0x220216B9u, 0x5505262Fu,
    0xC5BA3BBEu, 0xB2BD0B28u, 0x2BB45A92u, 0x5CB30A04u,
    0xC2D7FFA7u, 0xB5D0CF31u, 0x2CD99E8Bu, 0x5BDEAE1Du,
    0x9B64C2B0u, 0xEC63F226u, 0x756AA39Cu, 0x026D930Au,
    0x9C0906A9u, 0xEB0E363Fu, 0x72076785u, 0x05005713u,
    0x95BF4A82u, 0xE2B87A14u, 0x7BB12BAEu, 0x0CB61B38u,
    0x92D28E9Bu, 0xE5D5BE0Du, 0x7CDCEFB7u, 0x0BDBDF21u,
    0x86D3D2D4u, 0xF1D4E242u, 0x68DDB3F8u, 0x1FDA836Eu,
    0x81BE16CDu, 0xF6B9265Bu, 0x6FB077E1u, 0x18B74777u,
    0x88085AE6u, 0xFF0F6A70u, 0x66063BCAu, 0x11010B5Cu,
    0x8F659EFFu, 0xF862AE69u, 0x616BFFD3u, 0x166CCF45u,
    0xA00AE278u, 0xD70DD2EEu, 0x4E048354u, 0x3903B3C2u,
    0xA7672661u, 0xD06016F7u, 0x4969474Du, 0x3E6E77DBu,
    0xAED16A4Au, 0xD9D65ADCu, 0x40DF0B66u, 0x37D83BF0u,
    0xA9BCAE53u, 0xDEBB9EC5u, 0x47B2CF7Fu, 0x30B5FFE9u,
    0xBDBDF21Cu, 0xCABAC28Au, 0x53B39330u, 0x24B4A3A6u,
    0xBAD03605u, 0xCDD70693u, 0x54DE5729u, 0x23D967BFu,
    0xB3667A2Eu, 0xC4614AB8u, 0x5D681B02u, 0x2A6F2B94u,
    0xB40BBE37u, 0xC30C8EA1u, 0x5A05DF1Bu, 0x2D02EF8Du,
};

inline std::uint32_t crc32_update(std::uint32_t crc, const std::uint8_t* data, std::size_t len) noexcept {
    crc = ~crc;
    for (std::size_t i = 0; i < len; ++i) {
        crc = crc32_table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

inline std::uint32_t crc32(const std::uint8_t* data, std::size_t len) noexcept {
    return crc32_update(0, data, len);
}

inline std::uint32_t crc32(std::string_view sv) noexcept {
    return crc32(reinterpret_cast<const std::uint8_t*>(sv.data()), sv.size());
}

template <class UInt>
inline UInt read_le(const std::uint8_t* bytes) {
    UInt value = 0;
    for (std::size_t i = 0; i < sizeof(UInt); ++i)
        value |= static_cast<UInt>(bytes[i]) << (8 * i);
    return value;
}

template <class UInt>
inline void write_le(std::uint8_t* bytes, UInt value) {
    for (std::size_t i = 0; i < sizeof(UInt); ++i)
        bytes[i] = static_cast<std::uint8_t>(value >> (8 * i));
}

} // namespace detail

// ============================================================
// 3) On-disk frame format
// ============================================================
// Each frame: [len:u32 LE][crc32:u32 LE][payload: len bytes]
// where payload = [seq:u64 LE][ts_ns:u64 LE][user_bytes: len-16 bytes]

#pragma pack(push, 1)
struct FrameHeader {
    std::uint32_t len;   // payload length (including seq+ts+user)
    std::uint32_t crc32; // CRC32 of the payload
};
#pragma pack(pop)
static_assert(sizeof(FrameHeader) == 8, "FrameHeader size mismatch");
static_assert(std::is_trivially_copyable_v<FrameHeader>);

#pragma pack(push, 1)
struct RecordMeta {
    std::uint64_t seq;   // monotonically increasing sequence number
    std::uint64_t ts_ns; // timestamp in nanoseconds since epoch
};
#pragma pack(pop)
static_assert(sizeof(RecordMeta) == 16, "RecordMeta size mismatch");
static_assert(std::is_trivially_copyable_v<RecordMeta>);

constexpr std::size_t kFrameOverhead = sizeof(FrameHeader);
constexpr std::size_t kRecordMetaOverhead = sizeof(RecordMeta);
constexpr std::size_t kMinPayloadSize = kRecordMetaOverhead;
constexpr std::size_t kMaxPayloadSize = (1u << 24) - 1; // 16MB-1 max payload

// ============================================================
// 4) Segment file naming
// ============================================================

namespace detail {

inline std::string segment_filename(std::uint64_t start_seq) {
    return "segment_" + std::to_string(start_seq) + ".zlog";
}

inline std::optional<std::uint64_t> parse_segment_start_seq(const std::string& name) {
    if (!name.starts_with("segment_") || !name.ends_with(".zlog") || name.size() < 14)
        return std::nullopt;
    const auto* first = name.data() + 8;
    const auto* last = name.data() + name.size() - 5;
    if (*first == '0') return std::nullopt;
    std::uint64_t seq = 0;
    const auto [end, ec] = std::from_chars(first, last, seq);
    if (ec != std::errc{} || end != last) return std::nullopt;
    return seq;
}

} // namespace detail

// ============================================================
// 5) Config DSL
// ============================================================

enum class SyncMode : std::uint8_t {
    Buffered,       // writes go to OS buffer; fsync only on explicit sync()
    FsyncOnAppend,  // fsync after every append
};

struct RetentionPolicy {
    std::optional<std::uint64_t> max_age_sec;       // drop segments older than this
    std::optional<std::uint64_t> max_segment_count; // keep at most N segments
    std::optional<std::uint64_t> max_total_size;    // keep at most total size in bytes
};

struct Config {
    std::string directory;
    std::uint64_t segment_size = 64 * 1024 * 1024; // 64 MiB default
    SyncMode sync_mode = SyncMode::Buffered;
    RetentionPolicy retention;

    Config() = default;
    explicit Config(std::string dir) : directory(std::move(dir)) {}

    Config& with_segment_size(std::uint64_t sz) {
        segment_size = sz;
        return *this;
    }
    Config& with_sync_mode(SyncMode sm) {
        sync_mode = sm;
        return *this;
    }
    Config& with_max_age_sec(std::uint64_t age) {
        retention.max_age_sec = age;
        return *this;
    }
    Config& with_max_segment_count(std::uint64_t count) {
        retention.max_segment_count = count;
        return *this;
    }
    Config& with_max_total_size(std::uint64_t sz) {
        retention.max_total_size = sz;
        return *this;
    }
    Config& with_retention(RetentionPolicy rp) {
        retention = std::move(rp);
        return *this;
    }
};

// ============================================================
// 6) Record type returned by iterators
// ============================================================

struct Record {
    std::uint64_t seq;
    std::uint64_t ts_ns;
    std::vector<std::uint8_t> payload;
};

// ============================================================
// 7) Forward iterator
// ============================================================

class LogIterator {
public:
    using iterator_category = std::forward_iterator_tag;
    using value_type = Record;
    using difference_type = std::ptrdiff_t;
    using pointer = const Record*;
    using reference = const Record&;

    LogIterator() = default;
    LogIterator(const LogIterator& other)
        : state_(other.state_), segment_(other.segment_), offset_(other.offset_),
          next_seq_(other.next_seq_), current_(other.current_), error_(other.error_), done_(other.done_) {}
    LogIterator& operator=(const LogIterator& other) { return *this = LogIterator(other); }
    LogIterator(LogIterator&&) = default;
    LogIterator& operator=(LogIterator&&) = default;

    reference operator*() const { return current_; }
    pointer operator->() const { return &current_; }

    LogIterator& operator++() {
        advance();
        return *this;
    }

    LogIterator operator++(int) {
        LogIterator tmp = *this;
        advance();
        return tmp;
    }

    bool operator==(const LogIterator& other) const {
        if (done_ || other.done_) return done_ == other.done_;
        return state_->directory == other.state_->directory && current_.seq == other.current_.seq;
    }
    bool operator!=(const LogIterator& other) const { return !(*this == other); }

    bool valid() const noexcept { return !done_; }

private:
    friend class ZethaLog;

    struct SegmentRange {
        std::string filename;
        std::uint64_t start_seq;
        std::uint64_t end_seq;
    };

    struct SharedState {
        std::string directory;
        std::vector<SegmentRange> segments;
        std::uint64_t seq_hint = 0;
        std::uint64_t ts_hint = 0;
        std::uint64_t end_seq = 0;
    };

    std::shared_ptr<const SharedState> state_;
    std::ifstream stream_;
    std::size_t segment_ = 0;
    std::streamoff offset_ = 0;
    std::uint64_t next_seq_ = 0;
    Record current_{};
    std::optional<Error> error_;
    bool done_ = true;

    void advance();
};

// ============================================================
// 8) Replay callback interface
// ============================================================

using ReplayCallback = std::function<void(const Record&)>;

// ============================================================
// 9) ZethaLog — main class
// ============================================================

class ZethaLog {
public:
    ZethaLog() = default;
    ~ZethaLog() { close(); }

    ZethaLog(const ZethaLog&) = delete;
    ZethaLog& operator=(const ZethaLog&) = delete;
    ZethaLog(ZethaLog&& other) noexcept { *this = std::move(other); }
    ZethaLog& operator=(ZethaLog&& other) noexcept {
        if (this == &other) return *this;
        close();
        config_ = std::move(other.config_);
        next_seq_ = other.next_seq_;
        segments_ = std::move(other.segments_);
        active_stream_ = std::move(other.active_stream_);
        active_filename_ = std::move(other.active_filename_);
        active_start_seq_ = other.active_start_seq_;
        active_bytes_written_ = other.active_bytes_written_;
        is_open_ = other.is_open_;
        other.is_open_ = false;
        other.active_stream_.close();
        return *this;
    }

    // --- open / create ---

    static Expected<ZethaLog> open(Config cfg);
    static Expected<ZethaLog> create(Config cfg);

    void close();
    bool is_open() const noexcept { return is_open_; }

    // --- append ---

    Expected<std::uint64_t> append(std::span<const std::uint8_t> payload);
    Expected<std::uint64_t> append(std::string_view payload);

    // --- reads ---

    LogIterator read_from(std::uint64_t start_seq);
    LogIterator read_from(std::chrono::system_clock::time_point ts);
    LogIterator begin();
    LogIterator end();

    // --- management ---

    Expected<void> truncate_before(std::uint64_t seq);
    Expected<void> sync();
    Expected<void> replay(ReplayCallback cb);
    Expected<void> replay(ReplayCallback cb, std::uint64_t start_seq);

    // --- info ---

    std::uint64_t next_sequence() const noexcept { return next_seq_; }
    std::size_t segment_count() const noexcept { return segments_.size(); }
    const Config& config() const noexcept { return config_; }

    // --- ZethaQUERY range scan ---

    Expected<std::vector<Record>> query_range(std::uint64_t from_seq, std::uint64_t to_seq);
    Expected<std::vector<Record>> query_range(
        std::chrono::system_clock::time_point from_ts,
        std::chrono::system_clock::time_point to_ts);

    Expected<std::vector<Record>> query(const zetha::query::Query& q);

    static Expected<Record> read_frame_(std::ifstream& stream);

private:
    struct SegmentInfo {
        std::string filename;
        std::uint64_t start_seq = 0;
        std::uint64_t end_seq = 0; // exclusive
        std::uint64_t file_size = 0;
    };

    Config config_;
    std::uint64_t next_seq_ = 1;
    std::vector<SegmentInfo> segments_;

    std::ofstream active_stream_;
    std::string active_filename_;
    std::uint64_t active_start_seq_ = 0;
    std::uint64_t active_bytes_written_ = 0;
    bool is_open_ = false;

    // --- internal helpers ---

    Expected<void> open_internal_(Config cfg, bool create_if_missing);
    Expected<void> scan_directory_();
    Expected<void> recover_active_segment_();
    Expected<void> rollover_();
    Expected<void> apply_retention_();
    Expected<void> write_frame_(std::span<const std::uint8_t> payload);
    Expected<void> open_active_segment_(bool reuse);
    Expected<void> flush_active_();
    Expected<void> fsync_file_(const std::string& filename);
    Expected<void> sync_directory_();
    LogIterator read_from_(std::uint64_t seq, std::uint64_t ts_ns);
    Expected<std::vector<Record>> query_range_ns_(std::uint64_t from, std::uint64_t to);

};

// ============================================================
// 10) Implementation — LogIterator::advance
// ============================================================

inline void LogIterator::advance() {
    if (done_ || !state_) return;
    done_ = true;
    if (current_.seq + 1 >= state_->end_seq) return;

    while (segment_ < state_->segments.size()) {
        const auto& segment = state_->segments[segment_];
        if (!stream_.is_open()) {
            stream_.open(state_->directory + "/" + segment.filename, std::ios::binary);
            stream_.seekg(offset_);
            if (offset_ == 0) next_seq_ = segment.start_seq;
        }
        if (next_seq_ == state_->end_seq) return;
        auto record = ZethaLog::read_frame_(stream_);
        if (const auto* error = std::get_if<Error>(&record)) {
            if (error->code != Errc::NotFound) {
                error_ = *error;
                return;
            }
            if (next_seq_ != segment.end_seq) {
                error_ = Error{Errc::Corrupt, "segment ends before its recorded sequence range"};
                return;
            }
            stream_.close();
            offset_ = 0;
            ++segment_;
            continue;
        }

        offset_ = stream_.tellg();
        auto& rec = std::get<Record>(record);
        if (rec.seq != next_seq_ || rec.seq >= segment.end_seq) {
            error_ = Error{Errc::Corrupt, "invalid sequence in segment"};
            return;
        }
        ++next_seq_;
        if (rec.seq < state_->seq_hint || rec.ts_ns < state_->ts_hint) continue;
        current_ = std::move(rec);
        done_ = false;
        return;
    }
}

// ============================================================
// 11) Implementation — open / create
// ============================================================

inline Expected<ZethaLog> ZethaLog::open(Config cfg) {
    ZethaLog log;
    auto err = log.open_internal_(std::move(cfg), false);
    if (err.has_value()) return err.value();
    return log;
}

inline Expected<ZethaLog> ZethaLog::create(Config cfg) {
    ZethaLog log;
    auto err = log.open_internal_(std::move(cfg), true);
    if (err.has_value()) return err.value();
    return log;
}

inline void ZethaLog::close() {
    if (active_stream_.is_open()) {
        active_stream_.flush();
        active_stream_.close();
    }
    is_open_ = false;
    segments_.clear();
    next_seq_ = 1;
    active_bytes_written_ = 0;
}

inline Expected<void> ZethaLog::open_internal_(Config cfg, bool create_if_missing) {
    if (cfg.directory.empty()) {
        return Error{Errc::InvalidArgument, "directory path is empty"};
    }
    if (cfg.segment_size == 0) {
        return Error{Errc::InvalidArgument, "segment size must be > 0"};
    }
    if (cfg.segment_size < 4096) {
        return Error{Errc::InvalidArgument, "segment size too small (min 4096)"};
    }

    std::error_code ec;
    const auto dir_path = std::filesystem::path(cfg.directory);
    const bool exists = std::filesystem::exists(dir_path, ec);
    if (ec) return Error{Errc::IoError, "cannot stat directory: " + cfg.directory};

    if (!exists) {
        if (create_if_missing) {
            std::filesystem::create_directories(dir_path, ec);
            if (ec) return Error{Errc::IoError, "cannot create directory: " + cfg.directory};
        } else {
            return Error{Errc::NotFound, "directory does not exist: " + cfg.directory};
        }
    } else {
        if (!std::filesystem::is_directory(dir_path, ec)) {
            return Error{Errc::InvalidArgument, "path is not a directory: " + cfg.directory};
        }
    }

    config_ = std::move(cfg);

    auto sd_err = scan_directory_();
    if (sd_err.has_value()) return sd_err;

    if (segments_.empty()) {
        next_seq_ = 1;
    } else {
        auto rec_err = recover_active_segment_();
        if (rec_err.has_value()) return rec_err;
        const auto& last = segments_.back();
        next_seq_ = last.end_seq;
    }

    if (auto err = open_active_segment_(!segments_.empty()); err) return err;

    is_open_ = true;

    auto ret_err = apply_retention_();
    if (ret_err.has_value()) return ret_err;

    return std::nullopt;
}

// ============================================================
// 12) Implementation — directory scanning
// ============================================================

inline Expected<void> ZethaLog::scan_directory_() {
    segments_.clear();

    std::error_code ec;
    std::vector<std::pair<std::uint64_t, std::string>> found;
    for (std::filesystem::directory_iterator it(config_.directory, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        const auto fname = it->path().filename().string();
        auto start_seq = detail::parse_segment_start_seq(fname);
        if (start_seq) found.emplace_back(*start_seq, fname);
    }
    if (ec) return Error{Errc::IoError, "cannot scan directory: " + config_.directory};

    std::sort(found.begin(), found.end());

    for (std::size_t i = 0; i < found.size(); ++i) {
        SegmentInfo info;
        info.filename = found[i].second;
        info.start_seq = found[i].first;
        info.end_seq = (i + 1 < found.size())
            ? found[i + 1].first
            : std::numeric_limits<std::uint64_t>::max();

        info.file_size = std::filesystem::file_size(config_.directory + "/" + info.filename, ec);
        if (ec) return Error{Errc::IoError, "cannot stat segment: " + info.filename};

        segments_.push_back(std::move(info));
    }

    return std::nullopt;
}

// ============================================================
// 13) Implementation — crash recovery
// ============================================================

inline Expected<void> ZethaLog::recover_active_segment_() {
    if (segments_.empty()) return std::nullopt;

    auto& last = segments_.back();
    const auto full_path = config_.directory + "/" + last.filename;

    std::ifstream input(full_path, std::ios::binary);
    if (!input) return Error{Errc::IoError, "cannot open segment for recovery: " + full_path};

    std::uintmax_t last_valid_end = 0;
    std::uint64_t next = last.start_seq;

    while (true) {
        auto record = read_frame_(input);
        if (const auto* error = std::get_if<Error>(&record)) {
            if (error->code != Errc::NotFound && !input.eof()) return *error;
            break;
        }
        const auto& rec = std::get<Record>(record);
        if (rec.seq != next || next == std::numeric_limits<std::uint64_t>::max())
            return Error{Errc::Corrupt, "invalid sequence in active segment"};
        last_valid_end = static_cast<std::uintmax_t>(input.tellg());
        ++next;
    }
    input.close();

    if (last_valid_end != last.file_size) {
        std::error_code ec;
        std::filesystem::resize_file(full_path, last_valid_end, ec);
        if (ec) return Error{Errc::IoError, "cannot truncate segment during recovery: " + full_path};
    }
    last.end_seq = next;
    last.file_size = last_valid_end;

    return std::nullopt;
}

// ============================================================
// 14) Implementation — read_frame_
// ============================================================

inline Expected<Record> ZethaLog::read_frame_(std::ifstream& stream) {
    if (!stream) return Error{Errc::IoError, "stream not ready"};

    std::array<std::uint8_t, kFrameOverhead> header{};
    stream.read(reinterpret_cast<char*>(header.data()), header.size());
    if (!stream) {
        if (stream.bad()) return Error{Errc::IoError, "failed to read frame header"};
        if (stream.eof() && stream.gcount() == 0) return Error{Errc::NotFound, "end of segment"};
        if (stream.eof()) return Error{Errc::Corrupt, "truncated frame header"};
        return Error{Errc::IoError, "failed to read frame header"};
    }

    const auto len = detail::read_le<std::uint32_t>(header.data());
    const auto crc = detail::read_le<std::uint32_t>(header.data() + sizeof(len));
    if (len < kMinPayloadSize) {
        return Error{Errc::Corrupt, "frame payload too small: " + std::to_string(len)};
    }
    if (len > kMaxPayloadSize) {
        return Error{Errc::Corrupt, "frame payload too large: " + std::to_string(len)};
    }

    std::vector<std::uint8_t> payload(len);
    stream.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(len));
    if (!stream) {
        if (stream.bad()) return Error{Errc::IoError, "failed to read frame payload"};
        return Error{Errc::Corrupt, "truncated frame payload"};
    }

    const auto computed_crc = detail::crc32(payload.data(), payload.size());
    if (computed_crc != crc) {
        return Error{Errc::Corrupt, "CRC32 mismatch"};
    }

    Record rec{};
    rec.seq = detail::read_le<std::uint64_t>(payload.data());
    rec.ts_ns = detail::read_le<std::uint64_t>(payload.data() + sizeof(rec.seq));
    rec.payload.assign(payload.begin() + kRecordMetaOverhead, payload.end());

    return rec;
}

// ============================================================
// 15) Implementation — write_frame_
// ============================================================

inline Expected<void> ZethaLog::write_frame_(std::span<const std::uint8_t> payload) {
    if (payload.size() < kMinPayloadSize) {
        return Error{Errc::InvalidArgument, "payload too small"};
    }
    if (payload.size() > kMaxPayloadSize) {
        return Error{Errc::InvalidArgument, "payload too large"};
    }

    std::array<std::uint8_t, kFrameOverhead> header{};
    const auto len = static_cast<std::uint32_t>(payload.size());
    detail::write_le(header.data(), len);
    detail::write_le(header.data() + sizeof(len), detail::crc32(payload.data(), payload.size()));

    active_stream_.write(reinterpret_cast<const char*>(header.data()), header.size());
    active_stream_.write(reinterpret_cast<const char*>(payload.data()),
                         static_cast<std::streamsize>(payload.size()));

    if (!active_stream_) {
        return Error{Errc::IoError, "failed to write frame"};
    }

    active_bytes_written_ += header.size() + payload.size();
    return std::nullopt;
}

inline Expected<void> ZethaLog::flush_active_() {
    active_stream_.flush();
    if (!active_stream_) return Error{Errc::IoError, "failed to flush active segment"};
    return std::nullopt;
}

inline Expected<void> ZethaLog::fsync_file_(const std::string& filename) {
    const auto path = config_.directory + "/" + filename;
#if defined(_WIN32)
    const int fd = ::_open(path.c_str(), _O_RDWR | _O_BINARY);
    if (fd < 0) return Error{Errc::IoError, "cannot open segment for sync: " + path};
    const int result = ::_commit(fd);
    ::_close(fd);
#else
    const int fd = ::open(path.c_str(), O_RDONLY);
    if (fd < 0) return Error{Errc::IoError, "cannot open segment for sync: " + path};
    const int result = ::fsync(fd);
    ::close(fd);
#endif
    if (result != 0) return Error{Errc::IoError, "cannot sync segment: " + path};
    return std::nullopt;
}

inline Expected<void> ZethaLog::sync_directory_() {
#if !defined(_WIN32)
    const int fd = ::open(config_.directory.c_str(), O_RDONLY | O_DIRECTORY);
    if (fd < 0) return Error{Errc::IoError, "cannot open log directory for sync"};
    const int result = ::fsync(fd);
    ::close(fd);
    if (result != 0) return Error{Errc::IoError, "cannot sync log directory"};
#endif
    return std::nullopt;
}

// ============================================================
// 16) Implementation — append
// ============================================================

inline Expected<std::uint64_t> ZethaLog::append(std::span<const std::uint8_t> payload) {
    if (!is_open_) return Error{Errc::IoError, "log is not open"};
    if (payload.size() > kMaxPayloadSize - kRecordMetaOverhead)
        return Error{Errc::InvalidArgument, "payload too large"};
    if (next_seq_ == std::numeric_limits<std::uint64_t>::max())
        return Error{Errc::SegmentFull, "sequence numbers exhausted"};
    const auto frame_size = kFrameOverhead + kRecordMetaOverhead + payload.size();
    if (frame_size > config_.segment_size)
        return Error{Errc::SegmentFull, "frame exceeds segment capacity"};

    const auto now = std::chrono::system_clock::now();
    const auto ts_ns = static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(now.time_since_epoch()).count());

    std::vector<std::uint8_t> frame_payload(kRecordMetaOverhead + payload.size());
    detail::write_le(frame_payload.data(), next_seq_);
    detail::write_le(frame_payload.data() + sizeof(next_seq_), ts_ns);
    if (!payload.empty())
        std::memcpy(frame_payload.data() + kRecordMetaOverhead, payload.data(), payload.size());

    if (active_bytes_written_ > config_.segment_size - frame_size) {
        auto roll_err = rollover_();
        if (roll_err.has_value()) return roll_err.value();
    }

    if (auto err = write_frame_(frame_payload); err) {
        close();
        return *err;
    }

    const auto assigned_seq = next_seq_++;
    segments_.back().end_seq = next_seq_;
    segments_.back().file_size = active_bytes_written_;

    if (config_.sync_mode == SyncMode::FsyncOnAppend) {
        if (auto err = flush_active_(); err) {
            close();
            return *err;
        }
        if (auto err = fsync_file_(active_filename_); err) return *err;
        if (auto err = sync_directory_(); err) return *err;
    }

    return assigned_seq;
}

inline Expected<std::uint64_t> ZethaLog::append(std::string_view payload) {
    return append(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(payload.data()), payload.size()));
}

// ============================================================
// 17) Implementation — rollover
// ============================================================

inline Expected<void> ZethaLog::rollover_() {
    if (auto err = flush_active_(); err) {
        close();
        return err;
    }
    active_stream_.close();
    if (!active_stream_) {
        close();
        return Error{Errc::IoError, "cannot close active segment"};
    }
    if (auto err = open_active_segment_(false); err) {
        close();
        return err;
    }
    return apply_retention_();
}

inline Expected<void> ZethaLog::open_active_segment_(bool reuse) {
    if (!reuse) {
        segments_.push_back(SegmentInfo{detail::segment_filename(next_seq_), next_seq_, next_seq_, 0});
    }
    const auto& segment = segments_.back();
    active_start_seq_ = segment.start_seq;
    active_filename_ = segment.filename;
    active_bytes_written_ = segment.file_size;

    const auto full_path = config_.directory + "/" + active_filename_;
    active_stream_.open(full_path, std::ios::binary | std::ios::app);
    if (!active_stream_) {
        return Error{Errc::IoError, "cannot create new segment: " + full_path};
    }
    return std::nullopt;
}

// ============================================================
// 18) Implementation — retention
// ============================================================

inline Expected<void> ZethaLog::apply_retention_() {
    const auto& rp = config_.retention;

    std::size_t dropped = 0;
    std::optional<Error> error;
    std::uint64_t total_size = 0;
    for (const auto& segment : segments_) total_size += segment.file_size;

    for (std::size_t i = 0; i < segments_.size(); ++i) {
        if (segments_[i].start_seq == active_start_seq_) continue;

        bool drop = false;

        if (rp.max_segment_count.has_value()) {
            const auto active_count = segments_.size() - i;
            if (active_count > *rp.max_segment_count) {
                drop = true;
            }
        }

        if (!drop && rp.max_total_size.has_value()) {
            if (total_size > *rp.max_total_size) {
                drop = true;
            }
        }

        if (!drop && rp.max_age_sec.has_value()) {
            const auto full_path = config_.directory + "/" + segments_[i].filename;
            std::error_code ec;
            const auto ftime = std::filesystem::last_write_time(
                std::filesystem::path(full_path), ec);
            if (!ec) {
                const auto age = std::chrono::duration_cast<std::chrono::seconds>(
                    std::filesystem::file_time_type::clock::now() - ftime).count();
                if (age >= 0 && static_cast<std::uint64_t>(age) > *rp.max_age_sec) {
                    drop = true;
                }
            }
        }

        if (!drop) break;
        const auto full_path = config_.directory + "/" + segments_[i].filename;
        std::error_code ec;
        std::filesystem::remove(full_path, ec);
        if (ec) {
            error = Error{Errc::IoError, "cannot remove segment: " + full_path};
            break;
        }
        total_size -= segments_[i].file_size;
        ++dropped;
    }

    segments_.erase(segments_.begin(), segments_.begin() + dropped);
    return error;
}

// ============================================================
// 19) Implementation — truncate_before
// ============================================================

inline Expected<void> ZethaLog::truncate_before(std::uint64_t seq) {
    if (!is_open_) return Error{Errc::IoError, "log is not open"};

    while (segments_.front().start_seq != active_start_seq_ && segments_.front().end_seq <= seq) {
        const auto full_path = config_.directory + "/" + segments_.front().filename;
        std::error_code ec;
        std::filesystem::remove(full_path, ec);
        if (ec) return Error{Errc::IoError, "cannot remove segment: " + full_path};
        segments_.erase(segments_.begin());
    }

    return std::nullopt;
}

// ============================================================
// 20) Implementation — sync
// ============================================================

inline Expected<void> ZethaLog::sync() {
    if (!is_open_) return Error{Errc::IoError, "log is not open"};
    if (auto err = flush_active_(); err) return err;
    for (const auto& segment : segments_) {
        if (auto err = fsync_file_(segment.filename); err) return err;
    }
    return sync_directory_();
}

// ============================================================
// 21) Implementation — begin / end / read_from
// ============================================================

inline LogIterator ZethaLog::begin() {
    return read_from(1);
}

inline LogIterator ZethaLog::end() {
    return {};
}

inline LogIterator ZethaLog::read_from(std::uint64_t start_seq) {
    return read_from_(start_seq, 0);
}

inline LogIterator ZethaLog::read_from(std::chrono::system_clock::time_point ts) {
    const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(ts.time_since_epoch());
    return read_from_(1, static_cast<std::uint64_t>(std::max(ns, std::chrono::nanoseconds::zero()).count()));
}

inline LogIterator ZethaLog::read_from_(std::uint64_t seq, std::uint64_t ts_ns) {
    LogIterator it;
    if (!is_open_) {
        it.error_ = Error{Errc::IoError, "log is not open"};
        return it;
    }
    if (seq >= next_seq_) return it;
    if (auto err = flush_active_(); err) {
        it.error_ = std::move(err);
        return it;
    }
    auto state = std::make_shared<LogIterator::SharedState>();
    state->directory = config_.directory;
    state->seq_hint = seq;
    state->ts_hint = ts_ns;
    state->end_seq = next_seq_;
    for (const auto& segment : segments_) {
        if (segment.end_seq > seq && segment.start_seq < next_seq_)
            state->segments.push_back({segment.filename, segment.start_seq, segment.end_seq});
    }
    it.state_ = std::move(state);
    it.done_ = false;
    it.advance();
    return it;
}

// ============================================================
// 22) Implementation — replay
// ============================================================

inline Expected<void> ZethaLog::replay(ReplayCallback cb) {
    return replay(std::move(cb), 1);
}

inline Expected<void> ZethaLog::replay(ReplayCallback cb, std::uint64_t start_seq) {
    if (!cb) return Error{Errc::InvalidArgument, "replay callback is null"};

    auto it = read_from(start_seq);
    auto end_it = this->end();

    while (it != end_it) {
        cb(*it);
        ++it;
    }

    return it.error_;
}

// ============================================================
// 24) Implementation — ZethaQUERY range scans
// ============================================================

inline Expected<std::vector<Record>> ZethaLog::query_range(
    std::uint64_t from_seq, std::uint64_t to_seq) {
    if (from_seq > to_seq) {
        return Error{Errc::InvalidArgument, "from_seq > to_seq"};
    }

    std::vector<Record> results;
    auto it = read_from(from_seq);
    auto end_it = this->end();

    while (it != end_it) {
        if (it->seq > to_seq) break;
        results.push_back(*it);
        if (it->seq == to_seq) break;
        ++it;
    }

    if (it.error_) return *it.error_;
    return results;
}

inline Expected<std::vector<Record>> ZethaLog::query_range(
    std::chrono::system_clock::time_point from_ts,
    std::chrono::system_clock::time_point to_ts) {

    if (from_ts > to_ts) {
        return Error{Errc::InvalidArgument, "from_ts > to_ts"};
    }
    const auto from_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(from_ts.time_since_epoch());
    const auto to_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(to_ts.time_since_epoch());
    if (to_ns.count() < 0) return std::vector<Record>{};
    return query_range_ns_(std::max<std::int64_t>(0, from_ns.count()), to_ns.count());
}

inline Expected<std::vector<Record>> ZethaLog::query_range_ns_(std::uint64_t from, std::uint64_t to) {
    if (from > to) return Error{Errc::InvalidArgument, "from_ts > to_ts"};
    std::vector<Record> results;
    auto it = read_from_(1, from);
    while (it.valid()) {
        if (it->ts_ns <= to) results.push_back(*it);
        ++it;
    }

    if (it.error_) return *it.error_;
    return results;
}

// ============================================================
// 25) ZethaQUERY integration — query()
// ============================================================
// Supports:
//   /log/record[@seq >= N and @seq <= M]
//   /log/record[@ts >= N and @ts <= M]
// where N and M are literal numbers.

inline Expected<std::vector<Record>> ZethaLog::query(const zetha::query::Query& q) {
    namespace ast = zetha::query;
    constexpr auto max = std::numeric_limits<std::uint64_t>::max();
    std::uint64_t seq_from = 1, seq_to = max, ts_from = 0, ts_to = max;
    bool empty = false;
    if (q.path.steps.empty()) return Error{Errc::InvalidArgument, "empty query path"};

    auto apply = [&](const auto& self, const ast::Expr& expr) -> bool {
        if (const auto* both = std::get_if<ast::BoolBin>(&expr.v))
            return both->op == ast::BoolOp::And && both->lhs && both->rhs &&
                   self(self, *both->lhs) && self(self, *both->rhs);
        const auto* cmp = std::get_if<ast::Compare>(&expr.v);
        if (!cmp || !cmp->lhs || !cmp->rhs) return false;
        const auto* attr = std::get_if<ast::AttributeRef>(&cmp->lhs->v);
        const auto* lit = std::get_if<ast::Literal>(&cmp->rhs->v);
        const auto* num = lit ? std::get_if<double>(&lit->value) : nullptr;
        if (!attr || !num || !std::isfinite(*num) || *num < 0 ||
            *num >= 0x1p64 || std::trunc(*num) != *num) return false;
        if (attr->name != "seq" && attr->name != "ts") return false;
        auto& from = attr->name == "seq" ? seq_from : ts_from;
        auto& to = attr->name == "seq" ? seq_to : ts_to;
        const auto value = static_cast<std::uint64_t>(*num);
        switch (cmp->op) {
            case ast::CmpOp::Eq:
                from = std::max(from, value);
                to = std::min(to, value);
                break;
            case ast::CmpOp::Ge: from = std::max(from, value); break;
            case ast::CmpOp::Gt: from = std::max(from, value + 1); break;
            case ast::CmpOp::Le: to = std::min(to, value); break;
            case ast::CmpOp::Lt:
                if (value == 0) empty = true;
                else to = std::min(to, value - 1);
                break;
            default: return false;
        }
        return true;
    };

    for (const auto& step : q.path.steps) {
        for (const auto& pred : step.predicates) {
            if (!apply(apply, pred.expr))
                return Error{Errc::InvalidArgument, "unsupported log range predicate"};
        }
    }

    std::vector<Record> results;
    if (empty || seq_from > seq_to || ts_from > ts_to) return results;
    auto it = read_from_(seq_from, ts_from);
    while (it.valid() && it->seq <= seq_to) {
        if (it->ts_ns <= ts_to) results.push_back(*it);
        if (it->seq == seq_to) break;
        ++it;
    }
    if (it.error_) return *it.error_;
    return results;
}

// ============================================================
// 26) ZethaQUERY text parser integration
// ============================================================

namespace query {

// Text syntax follows ZethaQUERY's parser; range expressions can also be passed as a Query.
inline Expected<std::vector<Record>> exec(ZethaLog& log, std::string_view query_text) {
    auto parsed = zetha::query::text::Parser{}.parse(query_text);
    if (parsed.is_err()) {
        return Error{Errc::InvalidArgument, "query parse error"};
    }
    return log.query(parsed.unwrap());
}

} // namespace query

} // namespace zetha::log
