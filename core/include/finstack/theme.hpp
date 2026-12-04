#pragma once

#include <string>
#include <vector>

#include "finstack/json.hpp"

namespace finstack {

// Themes are JSON documents (themes/*.json, format in themes/README.md). The core ships the built-in ones,
// checks theme files people make or import, and hands the JSON to each platform's screens.
struct ThemeSummary {
    std::string id;
    std::string name;
    std::string tagline;
};

const std::vector<Json>& builtinThemes();
std::vector<ThemeSummary> themeSummaries();
// Throws Error(NotFound) for an unknown id.
const Json& builtinTheme(const std::string& id);

// Everything wrong with a theme document; empty when it is valid.
std::vector<std::string> validateTheme(const Json& theme);

} // namespace finstack
