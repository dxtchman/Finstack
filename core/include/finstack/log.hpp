#pragma once

#include <string>

namespace finstack::log {

enum class Level { Debug = 0, Info = 1, Warn = 2, Error = 3 };

using Sink = void (*)(void* user, int level, const char* tag, const char* message);

// One sink for the whole process. nullptr sends lines to stderr.
void setSink(Sink sink, void* user);
void setLevel(Level minLevel);

void write(Level level, const char* tag, const std::string& message);

inline void debug(const char* tag, const std::string& m) { write(Level::Debug, tag, m); }
inline void info(const char* tag, const std::string& m) { write(Level::Info, tag, m); }
inline void warn(const char* tag, const std::string& m) { write(Level::Warn, tag, m); }
inline void error(const char* tag, const std::string& m) { write(Level::Error, tag, m); }

} // namespace finstack::log
