// finstack-cli: the Finstack core from a terminal. Phase 0's desktop build, and a handy way to try a server.
//
//   finstack-cli find <address>                       what server answers there
//   finstack-cli signin <address> <username>          signs in (asks for the password)
//   finstack-cli accounts                             signed-in accounts
//   finstack-cli tabs                                 the bottom-bar tabs your servers fill
//   finstack-cli libraries [--refresh]                every library, by tab
//   finstack-cli signout <account-id>
//   finstack-cli call <command> [json]                any core command, raw
//   finstack-cli info
//
// Data goes in --data <dir> (default: ~/.local/share/finstack-cli, or %APPDATA%\finstack-cli).
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <conio.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

#include "finstack/core.hpp"
#include "finstack/log.hpp"
#include "finstack/version.hpp"

using finstack::Json;

namespace {

std::string defaultDataDir() {
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    return std::string(appdata ? appdata : ".") + "\\finstack-cli";
#else
    if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) return std::string(xdg) + "/finstack-cli";
    const char* home = std::getenv("HOME");
    return std::string(home ? home : ".") + "/.local/share/finstack-cli";
#endif
}

std::string readPassword() {
    std::cerr << "Password: " << std::flush;
    std::string pw;
#ifdef _WIN32
    for (int c; (c = _getch()) != '\r' && c != '\n';) {
        if (c == '\b') {
            if (!pw.empty()) pw.pop_back();
        } else {
            pw += static_cast<char>(c);
        }
    }
#else
    termios old{};
    const bool tty = tcgetattr(STDIN_FILENO, &old) == 0;
    if (tty) {
        termios quiet = old;
        quiet.c_lflag &= ~static_cast<tcflag_t>(ECHO);
        tcsetattr(STDIN_FILENO, TCSANOW, &quiet);
    }
    std::getline(std::cin, pw);
    if (tty) tcsetattr(STDIN_FILENO, TCSANOW, &old);
#endif
    std::cerr << "\n";
    return pw;
}

void usage() {
    std::cerr << "finstack-cli " << FINSTACK_VERSION << "\n\n"
              << "  finstack-cli find <address>\n"
              << "  finstack-cli signin <address> <username>\n"
              << "  finstack-cli accounts\n"
              << "  finstack-cli tabs\n"
              << "  finstack-cli libraries [--refresh]\n"
              << "  finstack-cli signout <account-id>\n"
              << "  finstack-cli call <command> [json]\n"
              << "  finstack-cli info\n\n"
              << "Options: --data <dir>   where accounts and settings are kept\n"
              << "         --json         print the core's raw replies\n"
              << "         --verbose      show the core's log\n";
}

} // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args;
    std::string dataDir = defaultDataDir();
    bool raw = false;
    bool verbose = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--data" && i + 1 < argc) {
            dataDir = argv[++i];
        } else if (a == "--json") {
            raw = true;
        } else if (a == "--verbose") {
            finstack::log::setLevel(finstack::log::Level::Debug);
            verbose = true;
        } else {
            args.push_back(a);
        }
    }
    if (!verbose) finstack::log::setLevel(finstack::log::Level::Warn);
    if (args.empty() || args[0] == "help" || args[0] == "--help" || args[0] == "-h") {
        usage();
        return args.empty() ? 2 : 0;
    }

    finstack::CoreConfig config;
    config.dataDir = dataDir;
    config.deviceName = "finstack-cli";
    std::unique_ptr<finstack::Core> core;
    try {
        core = std::make_unique<finstack::Core>(config);
    } catch (const std::exception& e) {
        std::cerr << "Could not start: " << e.what() << "\n";
        return 1;
    }

    // Runs a command; prints the error and returns null on failure.
    const auto run = [&](const std::string& method, const Json& params) -> Json {
        Json r = core->call(method, params);
        if (raw) std::cout << r.dump(2) << "\n";
        if (r["ok"] != true) {
            if (!raw) std::cerr << "Error (" << r["error"]["code"].get<std::string>() << "): "
                                << r["error"]["message"].get<std::string>() << "\n";
            return nullptr;
        }
        return r["result"];
    };

    const std::string cmd = args[0];
    if (cmd == "info") {
        Json r = run("core.info", Json::object());
        if (r.is_null()) return 1;
        if (!raw) std::cout << r.dump(2) << "\n";
        return 0;
    }
    if (cmd == "find" && args.size() == 2) {
        Json s = run("server.discover", {{"address", args[1]}});
        if (s.is_null()) return 1;
        if (!raw) {
            std::cout << s["kindName"].get<std::string>() << " " << s["version"].get<std::string>() << " \""
                      << s["name"].get<std::string>() << "\" at " << s["url"].get<std::string>() << "\n";
            if (!s["note"].get<std::string>().empty()) std::cout << s["note"].get<std::string>() << "\n";
        }
        return 0;
    }
    if (cmd == "signin" && args.size() == 3) {
        Json s = run("server.discover", {{"address", args[1]}});
        if (s.is_null()) return 1;
        if (s["supported"] != true) {
            std::cerr << s["note"].get<std::string>() << "\n";
            return 1;
        }
        Json a = run("auth.signIn", {{"server", s}, {"username", args[2]}, {"password", readPassword()}});
        if (a.is_null()) return 1;
        if (!raw)
            std::cout << "Signed in to " << a["server"]["name"].get<std::string>() << " as "
                      << a["userName"].get<std::string>() << " (" << a["id"].get<std::string>() << ")\n";
        return 0;
    }
    if (cmd == "accounts") {
        Json list = run("accounts.list", Json::object());
        if (list.is_null()) return 1;
        if (!raw) {
            if (list.empty()) std::cout << "No accounts. Sign in with: finstack-cli signin <address> <username>\n";
            for (const Json& a : list)
                std::cout << a["id"].get<std::string>() << "  " << a["userName"].get<std::string>() << " on "
                          << a["server"]["name"].get<std::string>() << " (" << a["server"]["url"].get<std::string>()
                          << ")\n";
        }
        return 0;
    }
    if (cmd == "tabs") {
        Json t = run("tabs.available", Json::object());
        if (t.is_null()) return 1;
        if (!raw)
            for (const Json& tab : t["tabs"]) {
                std::cout << tab["title"].get<std::string>();
                if (tab["id"] != "profile") std::cout << "  (" << tab["libraryCount"].get<int>() << ")";
                std::cout << "\n";
            }
        return 0;
    }
    if (cmd == "libraries") {
        const bool refresh = args.size() > 1 && args[1] == "--refresh";
        Json r = run("libraries.list", {{"refresh", refresh}});
        if (r.is_null()) return 1;
        if (!raw) {
            Json tabs = run("tabs.available", Json::object());
            for (const Json& tab : tabs["tabs"]) {
                if (tab["id"] == "profile") continue;
                std::cout << tab["title"].get<std::string>() << "\n";
                for (const Json& l : r["libraries"])
                    if (l["tab"] == tab["id"])
                        std::cout << "  " << l["name"].get<std::string>() << "  ["
                                  << l["serverName"].get<std::string>() << "]\n";
            }
            for (const Json& e : r["errors"])
                std::cerr << "Couldn't refresh " << e["accountId"].get<std::string>() << ": "
                          << e["message"].get<std::string>() << "\n";
        }
        return 0;
    }
    if (cmd == "signout" && args.size() == 2) {
        return run("accounts.remove", {{"accountId", args[1]}}).is_null() ? 1 : 0;
    }
    if (cmd == "call" && args.size() >= 2) {
        Json r = core->call(args[1], args.size() > 2 ? Json::parse(args[2], nullptr, false) : Json::object());
        std::cout << r.dump(2) << "\n";
        return r["ok"] == true ? 0 : 1;
    }
    usage();
    return 2;
}
