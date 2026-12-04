#include "finstack/model.hpp"

#include "finstack/database.hpp"
#include "finstack/secrets.hpp"

namespace finstack {

const std::vector<Tab>& allTabs() {
    static const std::vector<Tab> tabs = {Tab::MoviesTv, Tab::Music,  Tab::Books,  Tab::Games,
                                          Tab::Photos,   Tab::Drive,  Tab::Profile};
    return tabs;
}

const char* tabId(Tab tab) {
    switch (tab) {
    case Tab::MoviesTv: return "movies_tv";
    case Tab::Music: return "music";
    case Tab::Books: return "books";
    case Tab::Games: return "games";
    case Tab::Photos: return "photos";
    case Tab::Drive: return "drive";
    case Tab::Profile: return "profile";
    }
    return "profile";
}

const char* tabTitle(Tab tab) {
    switch (tab) {
    case Tab::MoviesTv: return "Movies/TV";
    case Tab::Music: return "Music";
    case Tab::Books: return "Books";
    case Tab::Games: return "Games";
    case Tab::Photos: return "Photos";
    case Tab::Drive: return "Drive";
    case Tab::Profile: return "Profile";
    }
    return "Profile";
}

std::optional<Tab> tabFromId(const std::string& id) {
    for (Tab t : allTabs())
        if (id == tabId(t)) return t;
    return std::nullopt;
}

const char* serverKindId(ServerKind kind) {
    switch (kind) {
    case ServerKind::Jellyfin: return "jellyfin";
    case ServerKind::Emby: return "emby";
    case ServerKind::Plex: return "plex";
    case ServerKind::Silo: return "silo";
    case ServerKind::Navidrome: return "navidrome";
    case ServerKind::Audiobookshelf: return "audiobookshelf";
    case ServerKind::Unknown: return "unknown";
    }
    return "unknown";
}

const char* serverKindName(ServerKind kind) {
    switch (kind) {
    case ServerKind::Jellyfin: return "Jellyfin";
    case ServerKind::Emby: return "Emby";
    case ServerKind::Plex: return "Plex";
    case ServerKind::Silo: return "Silo";
    case ServerKind::Navidrome: return "Navidrome";
    case ServerKind::Audiobookshelf: return "Audiobookshelf";
    case ServerKind::Unknown: return "Unknown server";
    }
    return "Unknown server";
}

ServerKind serverKindFromId(const std::string& id) {
    for (ServerKind k : {ServerKind::Jellyfin, ServerKind::Emby, ServerKind::Plex, ServerKind::Silo,
                         ServerKind::Navidrome, ServerKind::Audiobookshelf})
        if (id == serverKindId(k)) return k;
    return ServerKind::Unknown;
}

// ---------------------------------------------------------------- the fallback secret store

std::optional<std::string> DatabaseSecretStore::get(const std::string& key) {
    auto rows = db_.query("SELECT value FROM secrets WHERE key = ?", {key});
    if (rows.empty() || !rows[0][0]) return std::nullopt;
    return rows[0][0];
}

void DatabaseSecretStore::put(const std::string& key, const std::string& value) {
    db_.run("INSERT INTO secrets(key, value) VALUES(?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value",
            {key, value});
}

void DatabaseSecretStore::remove(const std::string& key) { db_.run("DELETE FROM secrets WHERE key = ?", {key}); }

} // namespace finstack
