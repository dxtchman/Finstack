# Firefin for the Mac: a SwiftUI app over the C++ core, through its C interface (core/include/firefin/firefin.h).
# Server requests go through URLSession and sign-in tokens live in the Keychain; the players read through the core.
cmake_minimum_required(VERSION 3.21)
enable_language(Swift)

# The C header as a Swift module ("import CFirefin").
configure_file(CFirefin/module.modulemap.in ${CMAKE_CURRENT_BINARY_DIR}/CFirefin/module.modulemap @ONLY)

add_executable(firefin-mac MACOSX_BUNDLE
    Sources/App.swift
    Sources/Core.swift
    Sources/Model.swift
    Sources/Glass.swift
    Sources/Images.swift
    Sources/Parts.swift
    Sources/Window.swift
    Sources/MediaTab.swift
    Sources/Details.swift
    Sources/MusicTab.swift
    Sources/MusicPages.swift
    Sources/Stats.swift
    Sources/NowPlaying.swift
    Sources/NowPlayingViz.swift
    Sources/Settings.swift
    Sources/ServerSetup.swift
    Sources/Video.swift
    Sources/Connect.swift
    Sources/Updates.swift
    Sources/DjDeck.swift
    Sources/DjMidi.swift
)
target_compile_options(firefin-mac PRIVATE
    "$<$<COMPILE_LANGUAGE:Swift>:-parse-as-library>"
    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-swift-version 5>"
    "$<$<COMPILE_LANGUAGE:Swift>:SHELL:-I ${CMAKE_CURRENT_BINARY_DIR}/CFirefin>")
# Only the core's libraries: its C++ compile settings (definitions with values) mean nothing to Swift.
target_link_libraries(firefin-mac PRIVATE "$<LINK_ONLY:firefin_core>" c++ "-framework CoreMIDI")
set_target_properties(firefin-mac PROPERTIES
    OUTPUT_NAME Firefin
    MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/Info.plist
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION_PATCH}
    XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER com.andy.firefin
)
# The helper that swaps a new version in as the app quits (Updates.swift), in the app's Resources.
add_custom_command(TARGET firefin-mac POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:firefin-mac>/Resources"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_CURRENT_SOURCE_DIR}/update-helper.sh"
            "$<TARGET_BUNDLE_CONTENT_DIR:firefin-mac>/Resources/update-helper.sh"
    VERBATIM)
