# Apple apps

iPhone and Apple TV (SwiftUI) arrive in Phase 4 and 6; the Mac app is the Qt one in [apps/desktop](../desktop/README.md), shared with Linux. They call the core through `core/include/finstack/finstack.h`, with HTTP from URLSession and tokens in the Keychain.
