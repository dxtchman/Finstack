// The Movies/TV commands: home rows, browsing, details, shows, search and user data. Music has its own (music.*).
#include <set>

#include "finstack/core.hpp"
#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "params.hpp"

namespace finstack {
namespace {

using namespace params;

const char* kTag = "media";

// What a library holds when nobody says: the top-level items people browse by.
std::vector<ItemType> defaultTypes(const std::string& collectionType) {
    if (collectionType == "movies") return {ItemType::Movie};
    if (collectionType == "tvshows") return {ItemType::Series};
    if (collectionType == "boxsets") return {ItemType::BoxSet};
    if (collectionType == "musicvideos") return {ItemType::MusicVideo};
    if (collectionType == "homevideos") return {ItemType::Video};
    if (collectionType == "music") return {ItemType::MusicAlbum};
    return {};
}

std::vector<ItemType> typesFrom(const Json& p) {
    std::vector<ItemType> out;
    for (const auto& id : optStrings(p, "types")) {
        ItemType t = itemTypeFromId(id);
        if (t == ItemType::Unknown) throw Error(ErrorCode::InvalidArgument, "Unknown item type \"" + id + "\"");
        out.push_back(t);
    }
    return out;
}

Json listJson(const std::vector<MediaItem>& items, const std::string& accountId) {
    Json arr = Json::array();
    for (auto item : items) {
        item.accountId = accountId;
        arr.push_back(toJson(item));
    }
    return arr;
}

Json errorJson(const std::string& accountId, const Error& e) {
    return Json{{"accountId", accountId}, {"code", errorCodeName(e.code())}, {"message", e.what()}};
}

} // namespace

void Core::registerMediaCommands() {
    // ---- the Movies/TV home page: Continue watching, Next up, then the newest in each library
    commands_["home.rows"] = [this](const Json& p) {
        const std::string tab = optString(p, "tab", "movies_tv");
        const int limit = static_cast<int>(optInt(p, "limit", 16));
        const auto all = accounts();
        Json rows = Json::array();
        Json errors = Json::array();
        int failed = 0;
        for (const Account& a : all) {
            const std::string suffix = all.size() > 1 ? " · " + a.server.name : "";
            const auto addRow = [&](const std::string& id, const std::string& title, const char* style,
                                    const std::vector<MediaItem>& items) {
                if (items.empty()) return;
                rows.push_back(Json{{"id", id + ":" + a.id},
                                    {"accountId", a.id},
                                    {"title", title + suffix},
                                    {"style", style},
                                    {"items", listJson(items, a.id)}});
            };
            try {
                Open o = open(a.id);
                if (tab == "movies_tv") {
                    addRow("resume", "Continue watching", "wide", o.connector->resume(o.session, limit, false));
                    addRow("next_up", "Next up", "wide", o.connector->nextUp(o.session, limit, ""));
                }
                for (const Library& l : cachedLibraries(a.id)) {
                    if (tabId(l.tab) != tab) continue;
                    try {
                        addRow("latest:" + l.id, "Latest in " + l.name, "poster",
                               o.connector->latest(o.session, l.id, limit));
                    } catch (const Error& e) {
                        if (e.code() == ErrorCode::Auth || e.code() == ErrorCode::Network) throw;
                        log::warn(kTag, "Latest in " + l.name + ": " + e.what());
                    }
                }
            } catch (const Error& e) {
                ++failed;
                errors.push_back(errorJson(a.id, e));
            }
        }
        Json result{{"rows", rows}, {"errors", errors}, {"stale", false}};
        const std::string cacheKey = "cache.home." + tab;
        if (!all.empty() && failed == static_cast<int>(all.size())) {
            // Every server unreachable: show what was there last time.
            Json cached = getSetting(cacheKey, nullptr);
            if (cached.is_array()) {
                result["rows"] = cached;
                result["stale"] = true;
            }
        } else if (failed == 0) {
            setSetting(cacheKey, rows);
        }
        return result;
    };

    // ---- a page of a library, folder, box set or person's work
    commands_["items.list"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        ItemQuery q;
        q.parentId = optString(p, "parentId");
        q.types = typesFrom(p);
        q.recursive = optBool(p, "recursive", true);
        if (q.types.empty() && !q.parentId.empty() && optString(p, "personId").empty()) {
            if (auto lib = cachedLibrary(o.account.id, q.parentId)) {
                q.types = defaultTypes(lib->collectionType);
                // Plain folders are browsed folder by folder.
                if (q.types.empty()) q.recursive = optBool(p, "recursive", false);
            }
        }
        const std::string sort = optString(p, "sortBy", "name");
        auto sortBy = sortByFromId(sort);
        if (!sortBy) throw Error(ErrorCode::InvalidArgument, "Unknown sort \"" + sort + "\"");
        q.sortBy = *sortBy;
        q.descending = optBool(p, "descending", false);
        q.played = optTriState(p, "played");
        q.favoritesOnly = optBool(p, "favorite", false);
        q.resumableOnly = optBool(p, "resumable", false);
        q.genres = optStrings(p, "genres");
        q.years = optInts(p, "years");
        q.search = optString(p, "search");
        q.nameStartsWith = optString(p, "startsWith");
        q.personId = optString(p, "personId");
        q.artistId = optString(p, "artistId");
        q.albumId = optString(p, "albumId");
        q.ids = optStrings(p, "ids");
        q.start = static_cast<int>(std::max<long long>(0, optInt(p, "start", 0)));
        q.limit = static_cast<int>(std::clamp<long long>(optInt(p, "limit", 100), 1, 500));
        ItemPage page = o.connector->items(o.session, q);
        for (auto& item : page.items) item.accountId = o.account.id;
        return toJson(page);
    };

    commands_["items.get"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        MediaItem item = o.connector->item(o.session, requireString(p, "id"));
        item.accountId = o.account.id;
        return toJson(item);
    };

    commands_["items.similar"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        auto items = o.connector->similar(o.session, requireString(p, "id"), static_cast<int>(optInt(p, "limit", 12)));
        return Json{{"items", listJson(items, o.account.id)}};
    };

    commands_["items.genres"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        const std::string parent = optString(p, "parentId");
        std::vector<ItemType> types = typesFrom(p);
        if (types.empty() && !parent.empty())
            if (auto lib = cachedLibrary(o.account.id, parent)) types = defaultTypes(lib->collectionType);
        return Json{{"genres", o.connector->genres(o.session, parent, types)}};
    };

    commands_["items.setPlayed"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        UserData u = o.connector->setPlayed(o.session, requireString(p, "id"), requireBool(p, "played"));
        return Json{{"userData", toJson(u)}};
    };

    commands_["items.setFavorite"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        UserData u = o.connector->setFavorite(o.session, requireString(p, "id"), requireBool(p, "favorite"));
        return Json{{"userData", toJson(u)}};
    };

    // ---- shows
    commands_["tv.seasons"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        return Json{{"items", listJson(o.connector->seasons(o.session, requireString(p, "seriesId")), o.account.id)}};
    };

    commands_["tv.episodes"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        auto items = o.connector->episodes(o.session, requireString(p, "seriesId"), optString(p, "seasonId"));
        return Json{{"items", listJson(items, o.account.id)}};
    };

    // The episode a show's Play button starts: the next one in progress, else the first not yet watched, else the
    // first.
    commands_["tv.nextUp"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        const std::string series = requireString(p, "seriesId");
        auto next = o.connector->nextUp(o.session, 1, series);
        std::optional<MediaItem> pick;
        if (!next.empty()) {
            pick = next.front();
        } else {
            auto eps = o.connector->episodes(o.session, series, "");
            for (const auto& e : eps) {
                if (e.parentIndex == 0) continue;  // specials last
                if (e.userData.positionMs > 0 || !e.userData.played) {
                    pick = e;
                    break;
                }
            }
            if (!pick && !eps.empty()) pick = eps.front();
        }
        if (!pick) return Json{{"item", nullptr}};
        pick->accountId = o.account.id;
        return Json{{"item", toJson(*pick)}};
    };

    // ---- search across every server
    commands_["search"] = [this](const Json& p) {
        const std::string text = requireString(p, "query");
        const int limit = static_cast<int>(optInt(p, "limit", 24));
        const std::string only = optString(p, "accountId");
        struct Group {
            const char* key;
            std::vector<ItemType> types;
        };
        const std::vector<Group> groups = {{"movies", {ItemType::Movie}},
                                           {"series", {ItemType::Series}},
                                           {"episodes", {ItemType::Episode}},
                                           {"collections", {ItemType::BoxSet}},
                                           {"people", {ItemType::Person}}};
        Json results = Json::object();
        for (const auto& g : groups) results[g.key] = Json::array();
        Json errors = Json::array();
        if (text.empty()) return Json{{"results", results}, {"errors", errors}};
        for (const Account& a : accounts()) {
            if (!only.empty() && a.id != only) continue;
            try {
                Open o = open(a.id);
                for (const auto& g : groups) {
                    ItemQuery q;
                    q.types = g.types;
                    q.search = text;
                    q.limit = limit;
                    q.recursive = true;
                    ItemPage page = o.connector->items(o.session, q);
                    for (auto& item : page.items) {
                        item.accountId = a.id;
                        results[g.key].push_back(toJson(item));
                    }
                }
            } catch (const Error& e) {
                errors.push_back(errorJson(a.id, e));
            }
        }
        return Json{{"results", results}, {"errors", errors}};
    };
}

} // namespace finstack
