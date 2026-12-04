#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

namespace finstack {

// A thin, safe wrapper over SQLite. One connection, guarded by one mutex: every public call locks it, so the
// database can be used from any thread. Schema changes are numbered migrations (PRAGMA user_version).
class Database {
public:
    // path: a file, or ":memory:".
    explicit Database(const std::string& path);
    ~Database();
    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    class Statement;

    // Runs SQL with no results and no parameters (several statements allowed).
    void exec(const std::string& sql);

    // A row as text values; NULL columns are std::nullopt.
    using Row = std::vector<std::optional<std::string>>;

    // Runs one statement with text/integer parameters bound in order, and returns every row.
    struct Param {
        enum class Kind { Null, Text, Int } kind = Kind::Null;
        std::string text;
        std::int64_t integer = 0;
        Param() = default;
        Param(const char* t) : kind(Kind::Text), text(t) {}
        Param(std::string t) : kind(Kind::Text), text(std::move(t)) {}
        Param(std::int64_t i) : kind(Kind::Int), integer(i) {}
        Param(int i) : kind(Kind::Int), integer(i) {}
        static Param null() { return {}; }
    };
    std::vector<Row> query(const std::string& sql, const std::vector<Param>& params = {});
    // Same, for statements without results; returns the number of changed rows.
    int run(const std::string& sql, const std::vector<Param>& params = {});

    // Several run() calls as one transaction, committed only if fn returns without throwing.
    template <class Fn> void transaction(Fn&& fn) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        execLocked("BEGIN IMMEDIATE");
        try {
            fn();
            execLocked("COMMIT");
        } catch (...) {
            execLocked("ROLLBACK");
            throw;
        }
    }

    int schemaVersion();
    static const char* sqliteVersion();

private:
    void execLocked(const std::string& sql);
    void migrate();

    sqlite3* db_ = nullptr;
    std::recursive_mutex mutex_;
};

} // namespace finstack
