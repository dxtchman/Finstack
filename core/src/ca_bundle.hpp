#pragma once
// Where this computer keeps the certificate authorities it trusts, for the built-in HTTPS client on Linux.
// OpenSSL's own default is the folder it was built for. The AppImage carries Ubuntu's OpenSSL, which looks in
// /usr/lib/ssl; Fedora, openSUSE and others keep theirs elsewhere, and every https server then fails to verify.

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

namespace finstack {

// The bundle file to load, or "" to leave it to OpenSSL (not Linux, or SSL_CERT_DIR names a folder to use).
inline const std::string& caBundleFile() {
    static const std::string path = [] {
#ifdef __linux__
        auto isFile = [](const char* p) {
            std::error_code ec;
            return p && *p && std::filesystem::is_regular_file(p, ec);
        };
        auto isDir = [](const char* p) {
            std::error_code ec;
            return p && *p && std::filesystem::is_directory(p, ec);
        };
        if (const char* file = std::getenv("SSL_CERT_FILE"); isFile(file)) return std::string(file);
        if (isDir(std::getenv("SSL_CERT_DIR"))) return std::string();
        static const char* const bundles[] = {
            "/etc/ssl/certs/ca-certificates.crt",                // Debian, Ubuntu, Arch, Gentoo
            "/etc/pki/tls/certs/ca-bundle.crt",                  // Fedora, RHEL
            "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem", // RHEL, CentOS
            "/etc/ssl/ca-bundle.pem",                            // openSUSE
            "/etc/ssl/cert.pem",                                 // Alpine, Void
        };
        for (const char* p : bundles)
            if (isFile(p)) return std::string(p);
#endif
        return std::string();
    }();
    return path;
}

} // namespace finstack
