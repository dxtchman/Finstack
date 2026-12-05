// The Movies/TV commands: home rows, browsing, details, shows, search and user data. Music has its own (music.*).
#include "quick_movie.hpp"
#include <ctime>
#include <random>
#include <set>
#include <future>
#include <map>
#include <optional>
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
        const std::string cacheKey = "cache.home." + tab;
        // "cached": the rows from last time, straight from the phone, so the page draws at once while the
        // servers are asked.
        if (optBool(p, "cached", false)) {
            Json cached = getSetting(cacheKey, nullptr);
            return Json{{"rows", cached.is_array() ? cached : Json::array()}, {"errors", Json::array()},
                        {"stale", true}};
        }
        const auto all = accounts();
        Json rows = Json::array();
        Json errors = Json::array();
        int failed = 0;
        for (const Account& a : all) {
            const std::string suffix = all.size() > 1 ? " · " + a.server.name : "";
            try {
                Open o = open(a.id);
                // Every row is asked for at the same time; over the internet each one is a round trip or more,
                // and one after another they added up to seconds.
                struct Pending {
                    std::string id, title;
                    const char* style;
                    bool required;
                    std::future<std::vector<MediaItem>> items;
                };
                std::vector<Pending> pending;
                const auto ask = [&](std::string id, std::string title, const char* style, bool required, auto fetch) {
                    pending.push_back(Pending{std::move(id), std::move(title), style, required,
                                              std::async(std::launch::async, fetch)});
                };
                if (tab == "movies_tv") {
                    ask("resume", "Continue watching", "wide", true,
                        [&o, limit] { return o.connector->resume(o.session, limit, false); });
                    ask("next_up", "Next up", "wide", true,
                        [&o, limit] { return o.connector->nextUp(o.session, limit, ""); });
                    // Films you haven't seen, a different few each time: the spotlight's picks too.
                    ask("picks", "Something to watch", "poster", false, [&o, limit] {
                        ItemQuery q;
                        q.types = {ItemType::Movie};
                        q.played = false;
                        q.sortBy = SortBy::Random;
                        q.limit = limit;
                        return o.connector->items(o.session, q).items;
                    });
                    // The genres and films picked the first time Media opened: a row for two of the genres, and films
                    // like one of the picked films.
                    const Json picks = getSetting("media.taste.picks." + a.id, Json::object());
                    std::vector<std::string> likedGenres;
                    for (const auto& g : picks.value("genres", Json::array()))
                        if (g.is_string()) likedGenres.push_back(g.get<std::string>());
                    std::mt19937 rnd(std::random_device{}());
                    std::shuffle(likedGenres.begin(), likedGenres.end(), rnd);
                    for (size_t gi = 0; gi < likedGenres.size() && gi < 2; gi++)
                        ask("because:" + likedGenres[gi], "Because you like " + likedGenres[gi], "poster", false, [&o, limit, g = likedGenres[gi]] {
                            ItemQuery q;
                            q.types = {ItemType::Movie};
                            q.genres = {g};
                            q.played = false;
                            q.sortBy = SortBy::Random;
                            q.limit = limit;
                            return o.connector->items(o.session, q).items;
                        });
                    const Json films = picks.value("films", Json::array());
                    if (films.is_array() && !films.empty()) {
                        const Json f = films[std::uniform_int_distribution<size_t>(0, films.size() - 1)(rnd)];
                        if (f.is_object() && !f.value("id", std::string()).empty())
                            ask("like:" + f.value("id", std::string()), "More like " + f.value("name", std::string("what you picked")), "poster", false,
                                [&o, limit, id = f.value("id", std::string())] { return o.connector->similar(o.session, id, limit); });
                    }
                    ask("favorites", "Your favorites", "poster", false, [&o, limit] {
                        ItemQuery q;
                        q.types = {ItemType::Movie, ItemType::Series};
                        q.favoritesOnly = true;
                        q.sortBy = SortBy::Random;
                        q.limit = limit;
                        return o.connector->items(o.session, q).items;
                    });
                }
                for (const Library& l : cachedLibraries(a.id)) {
                    if (tabId(l.tab) != tab) continue;
                    ask("latest:" + l.id, "Latest in " + l.name, "poster", false,
                        [&o, id = l.id, limit] { return o.connector->latest(o.session, id, limit); });
                }
                // Wait for every one before leaving (they use o), then report the first problem that matters.
                std::optional<Error> problem;
                // The spotlight at the top: the picks and the newest films and shows that have wide art, taking
                // turns, up to eight (the first server's, when there are several).
                std::vector<std::vector<MediaItem>> spotlightFrom;
                const size_t rowsBefore = rows.size();
                for (auto& r : pending) {
                    try {
                        auto items = r.items.get();
                        if (r.id == "picks" || r.id.rfind("latest:", 0) == 0) {
                            std::vector<MediaItem> wide;
                            for (const auto& m : items)
                                if (!m.images.backdrop.empty() && (m.type == ItemType::Movie || m.type == ItemType::Series)) wide.push_back(m);
                            if (!wide.empty()) spotlightFrom.push_back(std::move(wide));
                        }
                        if (items.empty()) continue;
                        rows.push_back(Json{{"id", r.id + ":" + a.id},
                                            {"accountId", a.id},
                                            {"title", r.title + suffix},
                                            {"style", r.style},
                                            {"items", listJson(items, a.id)}});
                    } catch (const Error& e) {
                        const bool serious = r.required || e.code() == ErrorCode::Auth || e.code() == ErrorCode::Network;
                        if (serious) {
                            if (!problem) problem = e;
                        } else {
                            log::warn(kTag, r.title + ": " + e.what());
                        }
                    }
                }
                if (problem) throw *problem;
                if (tab == "movies_tv" && !spotlightFrom.empty() && rowsBefore == 0) {
                    std::vector<MediaItem> spot;
                    std::set<std::string> seen;
                    for (size_t i = 0; spot.size() < 8; i++) {
                        bool any = false;
                        for (const auto& list : spotlightFrom) {
                            if (i >= list.size()) continue;
                            any = true;
                            if (spot.size() < 8 && seen.insert(list[i].id).second) spot.push_back(list[i]);
                        }
                        if (!any) break;
                    }
                    rows.insert(rows.begin(), Json{{"id", "spotlight:" + a.id}, {"accountId", a.id}, {"title", ""},
                                                   {"style", "hero"}, {"items", listJson(spot, a.id)}});
                }
            } catch (const Error& e) {
                ++failed;
                errors.push_back(errorJson(a.id, e));
            }
        }
        Json result{{"rows", rows}, {"errors", errors}, {"stale", false}};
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
        q.grid = optBool(p, "grid", false);
        ItemPage page = o.connector->items(o.session, q);
        for (auto& item : page.items) item.accountId = o.account.id;
        return toJson(page);
    };

    // Where each letter starts in a library sorted by name (the letter scrubber): how many come before it.
    commands_["items.letters"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        ItemQuery base;
        base.parentId = requireString(p, "parentId");
        base.types = typesFrom(p);
        if (base.types.empty())
            if (auto lib = cachedLibrary(o.account.id, base.parentId)) base.types = defaultTypes(lib->collectionType);
        base.recursive = !base.types.empty();
        base.played = optTriState(p, "played");
        base.favoritesOnly = optBool(p, "favorite", false);
        base.genres = optStrings(p, "genres");
        base.idsOnly = true;
        base.limit = 1;  // only the count is wanted
        std::vector<std::string> letters;
        for (char c = 'A'; c <= 'Z'; c++) letters.emplace_back(1, c);
        // Every letter at once: how many sort before it (the first of that letter's index).
        std::vector<std::future<int>> before;
        for (const auto& l : letters)
            before.push_back(std::async(std::launch::async, [&o, base, l] {
                ItemQuery q = base;
                q.nameLessThan = l;
                return o.connector->items(o.session, q).total;
            }));
        ItemQuery all = base;
        const int total = o.connector->items(o.session, all).total;
        std::vector<int> starts;
        for (auto& f : before) starts.push_back(f.get());
        Json out = Json::array();
        if (!starts.empty() && starts[0] > 0) out.push_back(Json::array({"#", 0}));
        for (size_t i = 0; i < letters.size(); i++) {
            const int next = i + 1 < starts.size() ? starts[i + 1] : total;
            if (next > starts[i]) out.push_back(Json::array({letters[i], starts[i]}));
        }
        return Json{{"letters", out}, {"total", total}};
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

    // ---- Media's taste: the genres and films picked the first time Media opens (rows on the home page follow them)
    commands_["media.taste.picker"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        Json genres = Json::array();
        for (const auto& g : o.connector->genres(o.session, "", {ItemType::Movie, ItemType::Series})) genres.push_back(g);
        ItemQuery q;
        q.types = {ItemType::Movie};
        q.sortBy = SortBy::Rating;
        q.descending = true;
        q.limit = 120;
        if (const auto g = optStrings(p, "genres"); !g.empty()) q.genres = g;
        auto items = o.connector->items(o.session, q).items;
        // Well known and well liked first, but not only the top of one list: a few at random from the best 120.
        std::shuffle(items.begin(), items.end(), std::mt19937(std::random_device{}()));
        std::stable_sort(items.begin(), items.end(), [](const MediaItem& a, const MediaItem& b) {
            return (a.images.primary.empty() ? 1 : 0) < (b.images.primary.empty() ? 1 : 0);
        });
        if (items.size() > 60) items.resize(60);
        return Json{{"genres", genres}, {"films", listJson(items, o.account.id)},
                    {"picks", getSetting("media.taste.picks." + o.account.id, Json::object())}};
    };
    commands_["media.taste.pick"] = [this](const Json& p) {
        const std::string accountId = requireString(p, "accountId");
        Json picks = getSetting("media.taste.picks." + accountId, Json::object());
        if (!picks.is_object()) picks = Json::object();
        picks["asked"] = true;
        if (!optBool(p, "skip", false)) {
            picks["genres"] = p.value("genres", Json::array());
            Json films = Json::array();
            for (const auto& f : p.value("films", Json::array()))
                if (f.is_object()) films.push_back(Json{{"id", f.value("id", std::string())}, {"name", f.value("name", std::string())}});
            picks["films"] = films;
        }
        setSetting("media.taste.picks." + accountId, picks);
        return picks;
    };
    commands_["media.taste.picks"] = [this](const Json& p) {
        return getSetting("media.taste.picks." + requireString(p, "accountId"), Json::object());
    };
    // ---- Quick movie: a film for right now from a sentence
    commands_["media.quick"] = [this](const Json& p) {
        Open o = open(requireString(p, "accountId"));
        const std::string text = optString(p, "text");
        std::set<std::string> skip;
        for (const auto& id : optStrings(p, "skip")) skip.insert(id);
        const auto serverGenres = o.connector->genres(o.session, "", {ItemType::Movie});
        const std::time_t now = std::time(nullptr);
        std::tm tm{};
#ifdef _WIN32
        gmtime_s(&tm, &now);
#else
        gmtime_r(&now, &tm);
#endif
        const quick_movie::Ask ask = quick_movie::parse(text, serverGenres, tm.tm_year + 1900);
        std::set<std::string> liked;
        for (const auto& g : getSetting("media.taste.picks." + o.account.id, Json::object()).value("genres", Json::array()))
            if (g.is_string()) {
                std::string l = g.get<std::string>();
                for (char& c : l) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                liked.insert(l);
            }
        const auto fetch = [&](bool withGenres, bool withYears) {
            ItemQuery q;
            q.types = {ItemType::Movie};
            if (!ask.rewatch) q.played = false;
            if (withGenres) q.genres = ask.genres;
            if (withYears) q.years = ask.years;
            q.sortBy = SortBy::Random;
            q.limit = 250;
            return o.connector->items(o.session, q).items;
        };
        std::mt19937 rnd(std::random_device{}());
        std::uniform_real_distribution<double> jitter(0.0, 1.0);
        const auto best = [&](const std::vector<MediaItem>& items) {
            std::vector<std::pair<double, const MediaItem*>> scored;
            for (const auto& m : items) {
                if (skip.count(m.id)) continue;
                const double sc = quick_movie::score(ask, m, liked, jitter(rnd));
                if (sc >= 0) scored.emplace_back(sc, &m);
            }
            std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            return scored;
        };
        auto items = fetch(true, true);
        auto scored = best(items);
        bool loose = false;
        if (scored.empty() && !ask.genres.empty()) {
            // Nothing fit everything: the closest without the genre filter on the server (the score still counts it).
            items = fetch(false, true);
            scored = best(items);
        }
        if (scored.empty()) {
            quick_movie::Ask any;
            any.rewatch = ask.rewatch;
            items = fetch(false, false);
            for (const auto& m : items)
                if (!skip.count(m.id)) {
                    const double sc = quick_movie::score(any, m, liked, jitter(rnd));
                    if (sc >= 0) scored.emplace_back(sc, &m);
                }
            std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
            loose = true;
        }
        if (scored.empty()) throw Error(ErrorCode::NotFound, "There are no films left to suggest");
        // A later part of a series whose earlier films you haven't seen isn't offered: the first one you haven't
        // seen is, when it fits what was asked; else the next film.
        std::map<std::string, const MediaItem*> firstUnseen;  // series -> the earliest unseen film among those asked for
        for (const auto& x : items)
            if (!x.userData.played)
                if (const std::string f = quick_movie::franchise(x.name); !f.empty()) {
                    auto& slot = firstUnseen[f];
                    if (!slot || (x.year > 0 && (slot->year == 0 || x.year < slot->year))) slot = &x;
                }
        const auto earlierUnseen = [&](const MediaItem& m, bool askServer) -> std::optional<MediaItem> {
            const std::string f = quick_movie::franchise(m.name);
            if (f.empty()) return std::nullopt;
            std::optional<MediaItem> earliest;
            const auto consider = [&](const MediaItem& x) {
                if (x.id == m.id || x.userData.played || quick_movie::franchise(x.name) != f) return;
                if (m.year <= 0 || x.year <= 0 || x.year >= m.year) return;
                if (!earliest || x.year < earliest->year) earliest = x;
            };
            if (const auto it = firstUnseen.find(f); it != firstUnseen.end()) consider(*it->second);
            if (askServer) {
                try {
                    ItemQuery sq;
                    sq.types = {ItemType::Movie};
                    sq.search = f;
                    sq.limit = 25;
                    for (const auto& x : o.connector->items(o.session, sq).items) consider(x);
                } catch (const std::exception&) {
                }
            }
            return earliest;
        };
        std::optional<MediaItem> chosen;
        bool firstOfSeries = false;
        for (size_t i = 0; i < scored.size() && i < 8 && !chosen; i++) {
            const MediaItem& c = *scored[i].second;
            const auto first = earlierUnseen(c, true);
            if (!first) {
                chosen = c;
            } else if (!skip.count(first->id) && quick_movie::score(loose ? quick_movie::Ask{} : ask, *first, liked, 0.5) >= 0) {
                chosen = *first;
                firstOfSeries = true;
            }
        }
        if (!chosen) chosen = *scored.front().second;
        const MediaItem& pick = *chosen;
        std::vector<MediaItem> others;
        for (size_t i = 0; i < scored.size() && others.size() < 4; i++) {
            const MediaItem& c = *scored[i].second;
            const std::string cf = quick_movie::franchise(c.name);
            if (c.id == pick.id || (!cf.empty() && cf == quick_movie::franchise(pick.name))) continue;
            if (earlierUnseen(c, false)) continue;
            others.push_back(c);
        }
        MediaItem pickCopy = pick;
        pickCopy.accountId = o.account.id;
        std::string line = quick_movie::reply(ask, pick);
        if (firstOfSeries) line += " It's the first of its series you haven't seen.";
        if (loose) line = "Nothing matched all of that, so here's something different. " + line;
        return Json{{"pick", toJson(pickCopy)}, {"others", listJson(others, o.account.id)}, {"understood", ask.summary()},
                    {"reply", line}, {"exact", !loose}};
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
