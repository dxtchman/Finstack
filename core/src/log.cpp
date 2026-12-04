#include "finstack/log.hpp"

#include <atomic>
#include <cstdio>
#include <mutex>

#include "finstack/error.hpp"

namespace finstack {

const char* errorCodeName(ErrorCode code) {
    switch (code) {
    case ErrorCode::InvalidArgument: return "invalid_argument";
    case ErrorCode::Network: return "network";
    case ErrorCode::Http: return "http";
    case ErrorCode::Auth: return "auth";
    case ErrorCode::NotFound: return "not_found";
    case ErrorCode::Parse: return "parse";
    case ErrorCode::Unsupported: return "unsupported";
    case ErrorCode::Database: return "database";
    case ErrorCode::Internal: return "internal";
    }
    return "internal";
}

namespace log {
namespace {

std::mutex g_mutex;
Sink g_sink = nullptr;
void* g_user = nullptr;
std::atomic<int> g_level{static_cast<int>(Level::Info)};

const char* levelName(Level level) {
    switch (level) {
    case Level::Debug: return "D";
    case Level::Info: return "I";
    case Level::Warn: return "W";
    case Level::Error: return "E";
    }
    return "?";
}

} // namespace

void setSink(Sink sink, void* user) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_sink = sink;
    g_user = user;
}

void setLevel(Level minLevel) { g_level.store(static_cast<int>(minLevel)); }

void write(Level level, const char* tag, const std::string& message) {
    if (static_cast<int>(level) < g_level.load()) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_sink) {
        g_sink(g_user, static_cast<int>(level), tag, message.c_str());
    } else {
        std::fprintf(stderr, "%s/%s: %s\n", levelName(level), tag, message.c_str());
    }
}

} // namespace log
} // namespace finstack
