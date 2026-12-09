# Firefin for Linux: a native Qt 6 app over the C++ core (the same core as the phone). The window is Qt
# Quick; everything it shows comes from the core's commands (docs/core-commands.md) through Bridge.
cmake_minimum_required(VERSION 3.21)
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 DBus)
qt_standard_project_setup()

qt_add_executable(firefin-desktop
    src/main.cpp
    src/bridge.cpp
    src/bridge.hpp
    src/appimage_update.hpp
)
# The QML files sit beside the module's qmldir in the resources (qrc:/qt/qml/Firefin/Main.qml, not .../qml/Main.qml):
# from a subfolder the files can't see the module, so Theme isn't the singleton the compiled code expects and the
# window never finishes loading.
set(_ff_qml Main Theme AddServerPage AlbumPage AlbumRow ArtistPage BackBar Backdrop CardBadges Chip ChipRow Cover
    CoverView Credit DetailsPage DevicesSheet Edge EpisodeRow FilterChip FloatingGlass ForYou GenrePage GlassCard GlassDialog
    GlassField GlassIcon GlassMenu GlassScrollBar GlassSlider GlassSwitch GlassTabBar Header HeaderButton Icon
    IconButton ItemRow LetterScrubber LibraryGrid LibraryPage LinkText LyricsView MediaHome MediaSearch MediaTab
    MiniPlayer MixCard MixRow MusicGenres MusicGrid MusicLocal MusicPlaylists MusicRadio MusicSongs MusicTab
    NowPlaying NowTool PageShell PagedGrid PersonCard PillButton PlayShuffle PlaylistPicker PosterCard Press
    ProfileTab QueuePage QuickMovie SearchField Section SectionTitle ServerSetup SettingChoice SettingSlider
    SettingSwitch SettingsCard SideButton SleepDialog SongListPage SongRow SongsPage SpeedDialog Spinner Spotlight
    StatsPage TabSettings TastePage Tip Waveform SmoothArt SpinningDisc VizRing PlayRing AutomixRows AutomixDialog
    UpdatesCard UpdateBanner DjDeck)
set(_ff_qml_files)
foreach(_name IN LISTS _ff_qml)
    set_source_files_properties(qml/${_name}.qml PROPERTIES QT_RESOURCE_ALIAS ${_name}.qml)
    list(APPEND _ff_qml_files qml/${_name}.qml)
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(firefin-desktop
    URI Firefin
    VERSION 1.0
    RESOURCE_PREFIX /qt/qml
    QML_FILES ${_ff_qml_files}
)

target_link_libraries(firefin-desktop PRIVATE firefin_core Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus)
# DJ controllers through the ALSA sequencer (libasound), when it's there to build with.
find_package(ALSA)
if(ALSA_FOUND)
    target_sources(firefin-desktop PRIVATE src/midi_alsa.cpp src/midi_alsa.hpp)
    target_link_libraries(firefin-desktop PRIVATE ALSA::ALSA)
    target_compile_definitions(firefin-desktop PRIVATE FIREFIN_HAS_ALSA=1)
endif()
target_compile_definitions(firefin-desktop PRIVATE FIREFIN_DESKTOP_VERSION="${PROJECT_VERSION}" QT_NO_KEYWORDS)
set(_ff_desktop_name firefin)  # the build folder already has the QML module's Firefin/ beside it
set_target_properties(firefin-desktop PROPERTIES
    OUTPUT_NAME ${_ff_desktop_name}
)
# The window's icon, carried inside the program (:/icons/256x256/apps/firefin.png, ...): the menu entry's art.
qt_add_resources(firefin-desktop icons
    PREFIX /icons
    BASE icons/hicolor
    FILES icons/hicolor/256x256/apps/firefin.png icons/hicolor/512x512/apps/firefin.png
)
install(TARGETS firefin-desktop RUNTIME DESTINATION bin)
install(FILES firefin.desktop DESTINATION share/applications)
install(DIRECTORY icons/hicolor DESTINATION share/icons)
