// The Linux app replacing the AppImage it runs from (apps/linux/src/appimage_update.hpp), on files in a folder of
// the test's own.
#include <doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "../../apps/linux/src/appimage_update.hpp"

namespace fs = std::filesystem;
using namespace firefin;

namespace {

// Something that passes for an AppImage: the ELF and AppImage marks, then what tells one from another.
std::string appImageBytes(const std::string& body) {
    std::string s("\x7f" "ELF\x02\x01\x01", 7);
    s += '\0';
    s += "\x41\x49\x02";
    s += std::string(53, '\0');
    return s + body;
}

void write(const fs::path& p, const std::string& data) {
    std::ofstream out(p, std::ios::binary);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct Folder {
    fs::path dir;
    Folder() {
        std::random_device rd;
        dir = fs::temp_directory_path() / ("firefin-appimage-test-" + std::to_string(rd()) + std::to_string(rd()));
        fs::create_directories(dir / "apps");
        fs::create_directories(dir / "data");
    }
    ~Folder() {
        std::error_code ec;
        fs::permissions(dir / "apps", fs::perms::owner_all, ec);
        fs::remove_all(dir, ec);
    }
    // Only the AppImage is in its folder: nothing is left beside it.
    std::vector<std::string> beside() const {
        std::vector<std::string> names;
        for (const auto& e : fs::directory_iterator(dir / "apps")) names.push_back(e.path().filename().string());
        std::sort(names.begin(), names.end());
        return names;
    }
};

} // namespace

TEST_CASE("what an AppImage looks like") {
    Folder f;
    write(f.dir / "a", appImageBytes("one"));
    CHECK(appimage::looksLikeAppImage(f.dir / "a"));
    write(f.dir / "zip", "PK\x03\x04 a zip file, long enough to hold the marks");
    CHECK_FALSE(appimage::looksLikeAppImage(f.dir / "zip"));
    write(f.dir / "elf", std::string("\x7f" "ELF\x02\x01\x01", 7) + std::string(60, '\0'));  // a program, not an AppImage
    CHECK_FALSE(appimage::looksLikeAppImage(f.dir / "elf"));
    write(f.dir / "short", "\x7f" "ELF");
    CHECK_FALSE(appimage::looksLikeAppImage(f.dir / "short"));
    CHECK_FALSE(appimage::looksLikeAppImage(f.dir / "missing"));
}

TEST_CASE("the running AppImage is replaced in one step") {
    Folder f;
    const fs::path app = f.dir / "apps" / "Firefin-x86_64.AppImage", download = f.dir / "data" / "Firefin-x86_64.AppImage";
    write(app, appImageBytes("the old version"));
    fs::permissions(app, fs::perms::owner_all | fs::perms::group_read | fs::perms::others_read);
    write(download, appImageBytes("the new version, which is longer"));
    fs::permissions(download, fs::perms::owner_read | fs::perms::owner_write);  // as downloaded: not runnable

    // The program that's running has the old file open.
    std::ifstream running(app, std::ios::binary);
    struct stat before {};
    REQUIRE(::stat(app.c_str(), &before) == 0);

    fs::path found;
    std::string why;
    REQUIRE(appimage::canReplace(app.string(), found, why));
    CHECK(found == fs::canonical(app));
    REQUIRE(appimage::replace(download, found, why));
    CHECK(why.empty());

    CHECK(read(app) == appImageBytes("the new version, which is longer"));
    struct stat after {};
    REQUIRE(::stat(app.c_str(), &after) == 0);
    CHECK(after.st_ino != before.st_ino);  // a new file under the old name, not the old one written over
    // Runnable, by everyone who could read the old one.
    const fs::perms mode = fs::status(app).permissions();
    CHECK((mode & fs::perms::owner_exec) != fs::perms::none);
    CHECK((mode & fs::perms::group_exec) != fs::perms::none);
    CHECK((mode & fs::perms::others_exec) != fs::perms::none);
    CHECK((mode & fs::perms::group_write) == fs::perms::none);
    CHECK(::access(app.c_str(), X_OK) == 0);
    // The running program still reads the old version to its end.
    std::stringstream old;
    old << running.rdbuf();
    CHECK(old.str() == appImageBytes("the old version"));
    // The download stays where the core keeps it (it removes it once the app runs the new version).
    CHECK(read(download) == appImageBytes("the new version, which is longer"));
    CHECK(f.beside() == std::vector<std::string>{"Firefin-x86_64.AppImage"});
}

TEST_CASE("a link to the AppImage: the file it points to is replaced") {
    Folder f;
    const fs::path app = f.dir / "apps" / "Firefin-x86_64.AppImage", link = f.dir / "firefin", download = f.dir / "data" / "new";
    write(app, appImageBytes("old"));
    fs::permissions(app, fs::perms::owner_all);
    fs::create_symlink(app, link);
    write(download, appImageBytes("new"));
    fs::path found;
    std::string why;
    REQUIRE(appimage::canReplace(link.string(), found, why));
    CHECK(found == fs::canonical(app));
    REQUIRE(appimage::replace(download, found, why));
    CHECK(fs::is_symlink(link));
    CHECK(read(link) == appImageBytes("new"));
}

TEST_CASE("when it can't be replaced nothing changes") {
    Folder f;
    const fs::path app = f.dir / "apps" / "Firefin-x86_64.AppImage", download = f.dir / "data" / "new";
    write(app, appImageBytes("old"));
    fs::permissions(app, fs::perms::owner_all);
    fs::path found;
    std::string why;

    // Not started from an AppImage at all (a build from source, a distribution's package).
    CHECK_FALSE(appimage::canReplace("", found, why));
    CHECK(why.find("AppImage") != std::string::npos);
    // The AppImage was moved or deleted while the app ran.
    CHECK_FALSE(appimage::canReplace((f.dir / "apps" / "gone.AppImage").string(), found, why));

    // The download isn't there, or isn't an AppImage (the wrong file, a page of text).
    CHECK_FALSE(appimage::replace(download, app, why));
    write(download, "<html>Not Found</html> and enough more of it to be longer than the marks");
    CHECK_FALSE(appimage::replace(download, app, why));
    CHECK(why == "The downloaded update isn't an AppImage");
    CHECK(read(app) == appImageBytes("old"));
    CHECK(f.beside() == std::vector<std::string>{"Firefin-x86_64.AppImage"});

    // A folder that can't be written to (in /opt, say). Root can write anywhere, so this is only told apart otherwise.
    write(download, appImageBytes("new"));
    fs::permissions(f.dir / "apps", fs::perms::owner_read | fs::perms::owner_exec);
    if (::geteuid() != 0) {
        CHECK_FALSE(appimage::canReplace(app.string(), found, why));
        CHECK(why.find("can't write") != std::string::npos);
        CHECK_FALSE(appimage::replace(download, app, why));
        CHECK(read(app) == appImageBytes("old"));
    }
    fs::permissions(f.dir / "apps", fs::perms::owner_all);
    CHECK(f.beside() == std::vector<std::string>{"Firefin-x86_64.AppImage"});

    // What an earlier try left beside it is cleared away by the next one.
    write(f.dir / "apps" / ".Firefin-x86_64.AppImage.update", "half a copy");
    REQUIRE(appimage::replace(download, app, why));
    CHECK(read(app) == appImageBytes("new"));
    CHECK(f.beside() == std::vector<std::string>{"Firefin-x86_64.AppImage"});
}
