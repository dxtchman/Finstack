// The Linux app updating itself: the AppImage it runs from is replaced by the new one the core downloaded and
// checked. Plain C++ with no Qt, so the tests can run it on files of their own (tests/linux/appimage_update_tests.cpp).
#pragma once

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include <fcntl.h>
#include <unistd.h>

namespace firefin::appimage {

// An AppImage is an ELF program with the AppImage mark at byte 8: the bytes 0x41 0x49, then its type (1 or 2).
inline bool looksLikeAppImage(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    unsigned char head[11] = {};
    in.read(reinterpret_cast<char*>(head), sizeof(head));
    if (in.gcount() != static_cast<std::streamsize>(sizeof(head))) return false;
    return head[0] == 0x7f && head[1] == 'E' && head[2] == 'L' && head[3] == 'F' && head[8] == 'A' && head[9] == 'I' &&
           (head[10] == 1 || head[10] == 2);
}

// The AppImage this program runs from can be replaced: appImage ($APPIMAGE) names a file, and its folder can be
// written to. When not, why says what to tell the person. A link to the AppImage is followed to the file itself.
inline bool canReplace(const std::string& appImage, std::filesystem::path& file, std::string& why) {
    if (appImage.empty()) {
        why = "Firefin isn't running from its AppImage, so it can't replace itself";
        return false;
    }
    std::error_code ec;
    file = std::filesystem::canonical(appImage, ec);
    if (ec || !std::filesystem::is_regular_file(file, ec)) {
        why = "The AppImage Firefin started from isn't there any more";
        return false;
    }
    if (::access(file.parent_path().c_str(), W_OK | X_OK) != 0) {
        why = "Firefin can't write to " + file.parent_path().string() + ", where its AppImage is";
        return false;
    }
    return true;
}

// Puts download in appImage's place. It's copied beside the old one first (so the last step stays on one disk),
// written all the way out, made runnable like the old one, and then renamed over it in a single step: at every
// moment the name holds a whole AppImage, the old or the new. A program still running from the old file keeps it
// until it exits. When it fails nothing has changed, and why says what went wrong.
inline bool replace(const std::filesystem::path& download, const std::filesystem::path& appImage, std::string& why) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_regular_file(download, ec)) {
        why = "The downloaded update isn't there";
        return false;
    }
    if (!looksLikeAppImage(download)) {
        why = "The downloaded update isn't an AppImage";
        return false;
    }
    if (!fs::is_regular_file(appImage, ec)) {
        why = "The AppImage to replace isn't there";
        return false;
    }
    const fs::path temp = appImage.parent_path() / ("." + appImage.filename().string() + ".update");
    fs::remove(temp, ec);
    ec.clear();
    fs::copy_file(download, temp, fs::copy_options::overwrite_existing, ec);
    if (ec) {
        why = "Couldn't copy the update beside the AppImage: " + ec.message();
        fs::remove(temp, ec);
        return false;
    }
    const auto fail = [&](const std::string& text) {
        std::error_code gone;
        fs::remove(temp, gone);
        why = text;
        return false;
    };
    if (fs::file_size(temp, ec) != fs::file_size(download, ec) || ec) return fail("The update's copy came out short");
    // On the disk before it takes the name, so a power cut can't leave an empty file under it.
    const int fd = ::open(temp.c_str(), O_RDONLY);
    if (fd < 0 || ::fsync(fd) != 0) {
        if (fd >= 0) ::close(fd);
        return fail("Couldn't finish writing the update");
    }
    ::close(fd);
    // As runnable as the old one: whoever could read it can run it.
    fs::perms mode = fs::status(appImage, ec).permissions();
    if (ec) mode = fs::perms::owner_read | fs::perms::owner_write;
    mode |= fs::perms::owner_read | fs::perms::owner_write | fs::perms::owner_exec;
    if ((mode & fs::perms::group_read) != fs::perms::none) mode |= fs::perms::group_exec;
    if ((mode & fs::perms::others_read) != fs::perms::none) mode |= fs::perms::others_exec;
    mode &= fs::perms::all;
    fs::permissions(temp, mode, ec);
    if (ec) return fail("Couldn't make the update runnable: " + ec.message());
    fs::rename(temp, appImage, ec);
    if (ec) return fail("Couldn't put the update in the AppImage's place: " + ec.message());
    return true;
}

} // namespace firefin::appimage
