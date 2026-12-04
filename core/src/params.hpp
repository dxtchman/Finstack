#pragma once

// Reading command parameters (inside the core only). Missing or mistyped required parameters are InvalidArgument
// errors; optional ones fall back quietly.
#include <optional>
#include <string>
#include <vector>

#include "finstack/error.hpp"
#include "finstack/json.hpp"

namespace finstack::params {

inline const Json& required(const Json& p, const char* key) {
    if (!p.is_object() || !p.contains(key) || p[key].is_null())
        throw Error(ErrorCode::InvalidArgument, std::string("Missing parameter \"") + key + "\"");
    return p[key];
}

inline std::string requireString(const Json& p, const char* key) {
    const Json& v = required(p, key);
    if (!v.is_string()) throw Error(ErrorCode::InvalidArgument, std::string("\"") + key + "\" must be text");
    return v.get<std::string>();
}

inline bool requireBool(const Json& p, const char* key) {
    const Json& v = required(p, key);
    if (!v.is_boolean()) throw Error(ErrorCode::InvalidArgument, std::string("\"") + key + "\" must be true or false");
    return v.get<bool>();
}

inline long long requireInt(const Json& p, const char* key) {
    const Json& v = required(p, key);
    if (!v.is_number()) throw Error(ErrorCode::InvalidArgument, std::string("\"") + key + "\" must be a number");
    return v.is_number_float() ? static_cast<long long>(v.get<double>()) : v.get<long long>();
}

inline std::string optString(const Json& p, const char* key, const std::string& fallback = {}) {
    if (!p.is_object() || !p.contains(key) || !p[key].is_string()) return fallback;
    return p[key].get<std::string>();
}

inline long long optInt(const Json& p, const char* key, long long fallback) {
    if (!p.is_object() || !p.contains(key) || !p[key].is_number()) return fallback;
    if (p[key].is_number_float()) return static_cast<long long>(p[key].get<double>());
    return p[key].get<long long>();
}

inline double optDouble(const Json& p, const char* key, double fallback) {
    if (!p.is_object() || !p.contains(key) || !p[key].is_number()) return fallback;
    return p[key].get<double>();
}

inline bool optBool(const Json& p, const char* key, bool fallback) {
    if (!p.is_object() || !p.contains(key) || !p[key].is_boolean()) return fallback;
    return p[key].get<bool>();
}

// true / false, or nothing when absent or null.
inline std::optional<bool> optTriState(const Json& p, const char* key) {
    if (!p.is_object() || !p.contains(key) || !p[key].is_boolean()) return std::nullopt;
    return p[key].get<bool>();
}

inline std::vector<std::string> optStrings(const Json& p, const char* key) {
    std::vector<std::string> out;
    if (!p.is_object() || !p.contains(key) || !p[key].is_array()) return out;
    for (const auto& v : p[key])
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

inline std::vector<int> optInts(const Json& p, const char* key) {
    std::vector<int> out;
    if (!p.is_object() || !p.contains(key) || !p[key].is_array()) return out;
    for (const auto& v : p[key])
        if (v.is_number_integer()) out.push_back(v.get<int>());
    return out;
}

} // namespace finstack::params
