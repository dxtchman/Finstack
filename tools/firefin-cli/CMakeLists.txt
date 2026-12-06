add_executable(firefin-cli main.cpp)
target_link_libraries(firefin-cli PRIVATE firefin::core firefin_warnings)
install(TARGETS firefin-cli RUNTIME DESTINATION bin)
