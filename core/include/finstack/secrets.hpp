#pragma once

#include <optional>
#include <string>

namespace finstack {

class Database;

// Where sign-in tokens live. Apps pass the platform's own (Android Keystore, Apple Keychain, Windows Credential
// Manager, Secret Service on Linux) through finstack.h; without one, DatabaseSecretStore keeps them in the
// core's database, which is only meant for development tools.
class SecretStore {
public:
    virtual ~SecretStore() = default;
    virtual std::optional<std::string> get(const std::string& key) = 0;
    virtual void put(const std::string& key, const std::string& value) = 0;
    virtual void remove(const std::string& key) = 0;
};

class DatabaseSecretStore : public SecretStore {
public:
    explicit DatabaseSecretStore(Database& db) : db_(db) {}
    std::optional<std::string> get(const std::string& key) override;
    void put(const std::string& key, const std::string& value) override;
    void remove(const std::string& key) override;

private:
    Database& db_;
};

} // namespace finstack
