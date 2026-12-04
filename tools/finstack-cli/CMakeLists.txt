add_executable(finstack-cli main.cpp)
target_link_libraries(finstack-cli PRIVATE finstack::core finstack_warnings)
install(TARGETS finstack-cli RUNTIME DESTINATION bin)
