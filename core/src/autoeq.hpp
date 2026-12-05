// AutoEQ's files (github.com/jaakkopasanen/AutoEq): its list of measured headphones, and each one's correction as
// parametric filters. Ported from the Sonica app's AutoEqFormat.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "finstack/json.hpp"
#include "sonica/autoeq.hpp"

namespace finstack::autoeq {

constexpr const char* kRaw = "https://raw.githubusercontent.com/jaakkopasanen/AutoEq/master/results/";

// One measured headphone: path is its folder under results/, as the index writes it (URL-encoded).
struct Entry {
    std::string name, source, path;
};

// results/INDEX.md: "- [Name](./source/rig/Name%20Encoded) by source on rig" lines.
std::vector<Entry> parseIndex(const std::string& text);
// Where a headphone's parametric EQ file is, under results/.
std::string parametricPath(const Entry& e);
// "Preamp: -6.0 dB" then "Filter 1: ON PK Fc 514 Hz Gain -4.4 dB Q 0.68" lines; nothing when none is usable.
std::optional<sonica::AutoEqProfile> parseParametric(const std::string& name, const std::string& source,
                                                     const std::string& text);
// Headphones for a search: every word found first (the brand optional), then the closest partial matches; the
// plainest name and the most trusted measurements first. Up to 200.
std::vector<Entry> matches(const std::vector<Entry>& all, const std::string& query);

Json toJson(const sonica::AutoEqProfile& p);
std::optional<sonica::AutoEqProfile> profileFrom(const Json& j);

} // namespace finstack::autoeq
