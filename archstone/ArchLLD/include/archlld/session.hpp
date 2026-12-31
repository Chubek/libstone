#pragma once
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace archlld {

struct OutputRecord {
    std::string artifact;
    std::map<std::string,std::string> dependencies;
    bool operator==(const OutputRecord&) const = default;
};

struct Snapshot {
    std::uint64_t revision=0;
    std::string session;
    std::uint64_t parent=0;
    std::map<std::string,std::string> inputs;
    std::map<std::string,OutputRecord> outputs;
    std::uint64_t source=0;
    std::string operation;
    bool operator==(const Snapshot&) const = default;
};

struct SessionDiff {
    std::vector<std::string> inputs, outputs;
    bool operator==(const SessionDiff&) const = default;
};

// Sessions share an immutable SHA-256 artifact store. Every public store
// operation acquires a process-shared lock and replays the durable journal.
class SessionStore {
public:
    explicit SessionStore(std::filesystem::path directory);
    std::string put(std::string_view bytes) const;
    std::string get(std::string_view digest) const;
    // Batch operations replay once; put_many appends one durable record per
    // new artifact and is not an all-or-nothing transaction.
    std::vector<std::string> put_many(const std::vector<std::string_view>& bytes) const;
    std::vector<std::string> get_many(const std::vector<std::string_view>& digests) const;
    Snapshot head(std::string_view name) const; // absent: revision == 0
    Snapshot snapshot(std::uint64_t revision) const;
    std::vector<Snapshot> history(std::string_view name) const;
    Snapshot commit(std::string_view name,std::uint64_t expected_revision,Snapshot next) const;
    Snapshot fork(std::string_view name,std::uint64_t revision) const;
    Snapshot restore(std::string_view name,std::uint64_t expected_revision,std::uint64_t revision) const;
    static SessionDiff compare(const Snapshot& a,const Snapshot& b);
    // Remove outputs referencing absent or changed dependencies recursively.
    static std::vector<std::string> invalidate(Snapshot& snapshot);
private:
    std::filesystem::path directory_;
};
}
