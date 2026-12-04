#pragma once

#include <stdexcept>
#include <string>

namespace finstack {

// What went wrong, in a form every platform can show and act on. The code is stable (screens switch on it);
// the message is for people.
enum class ErrorCode {
    InvalidArgument,  // the caller sent something unusable
    Network,          // no answer: DNS, connection, TLS, timeout
    Http,             // the server answered with an unexpected status
    Auth,             // wrong credentials, or the token is no longer valid
    NotFound,         // no such account, library, theme, command...
    Parse,            // the server's answer could not be understood
    Unsupported,      // a server type or feature that is not built yet
    Database,         // the local database failed
    Internal,         // a bug
};

const char* errorCodeName(ErrorCode code);

class Error : public std::runtime_error {
public:
    Error(ErrorCode code, const std::string& message, int httpStatus = 0)
        : std::runtime_error(message), code_(code), httpStatus_(httpStatus) {}

    ErrorCode code() const { return code_; }
    int httpStatus() const { return httpStatus_; }

private:
    ErrorCode code_;
    int httpStatus_;
};

} // namespace finstack
