#pragma once

#include <memory>
#include <string>
#include <vector>

#include "finstack/http.hpp"
#include "finstack/model.hpp"

namespace finstack {

struct SignInResult {
    ServerInfo server;
    std::string userId;
    std::string userName;
    std::string token;
};

// One server type. Adding a server to Finstack means writing one of these; screens do not change.
class Connector {
public:
    virtual ~Connector() = default;

    virtual ServerKind kind() const = 0;

    // Asks the server at this exact base URL who it is. Throws Error (Network, Http, Parse, Unsupported).
    virtual ServerInfo probe(const std::string& baseUrl) = 0;

    virtual SignInResult signIn(const ServerInfo& server, const std::string& username,
                                const std::string& password) = 0;

    // Tells the server the token is no longer needed. Failures are ignored by callers.
    virtual void signOut(const Session& session) = 0;

    // The user's top-level libraries, with their tab assigned.
    virtual std::vector<Library> libraries(const Session& session) = 0;

    // The artwork URL for a library ("" when none). Width in pixels, 0 for the original size.
    virtual std::string libraryImageUrl(const Session& session, const Library& library, int width) = 0;
};

// Picks the tab for a Jellyfin/Emby library from its collection type and name. Mixed libraries whose names say
// "game", "rom" or "emulat" go to Games, as Moonfin does.
Tab tabForCollection(const std::string& collectionType, const std::string& name);

std::unique_ptr<Connector> makeJellyfinConnector(HttpTransport& http, ClientIdentity identity);

// Probes the URLs candidateServerUrls() suggests until one answers as a known server. Throws the most useful
// error when none does.
ServerInfo discoverServer(HttpTransport& http, const ClientIdentity& identity, const std::string& typed);

} // namespace finstack
