# Finstack for Linux and macOS: a native Qt 6 app over the C++ core (the same core as the phone). The window is Qt
# Quick; everything it shows comes from the core's commands (docs/core-commands.md) through Bridge.
cmake_minimum_required(VERSION 3.21)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2)
qt_standard_project_setup()

qt_add_executable(finstack-desktop
    src/main.cpp
    src/bridge.cpp
    src/bridge.hpp
)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(finstack-desktop
    URI Finstack
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/Glass.qml
        qml/Sidebar.qml
        qml/SideRow.qml
        qml/ServerSetup.qml
        qml/MediaHome.qml
        qml/PosterRow.qml
        qml/Poster.qml
        qml/MusicPage.qml
        qml/SongRow.qml
        qml/AlbumPage.qml
        qml/PlayerBar.qml
        qml/NowPlaying.qml
        qml/Settings.qml
        qml/IconButton.qml
        qml/Chip.qml
)

target_link_libraries(finstack-desktop PRIVATE finstack_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2)
target_compile_definitions(finstack-desktop PRIVATE FINSTACK_DESKTOP_VERSION="${PROJECT_VERSION}" QT_NO_KEYWORDS)
# "Finstack" on the Mac (the app bundle); "finstack" on Linux, where the build folder already has the QML module's
# Finstack/ directory beside it.
if(APPLE)
    set(_fs_desktop_name Finstack)
else()
    set(_fs_desktop_name finstack)
endif()
set_target_properties(finstack-desktop PROPERTIES
    OUTPUT_NAME ${_fs_desktop_name}
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_GUI_IDENTIFIER com.andy.finstack
    MACOSX_BUNDLE_BUNDLE_NAME Finstack
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)
if(UNIX AND NOT APPLE)
    install(TARGETS finstack-desktop RUNTIME DESTINATION bin)
    install(FILES finstack.desktop DESTINATION share/applications)
endif()
