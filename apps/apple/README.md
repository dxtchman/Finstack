# Apple apps

Native SwiftUI apps over the C++ core, which they call through its C interface (`core/include/finstack/finstack.h`):
server requests go through URLSession and sign-in tokens live in the Keychain.

- **Mac** (`mac/`): built now. See [mac/README.md](mac/README.md).
- **iPhone and Apple TV**: Phase 4 and 6, the same way.
