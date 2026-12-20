include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(loongrisc_sim_ut main.cc sim_ut.cc e2e_ut.cc)
target_link_libraries(loongrisc_sim_ut PRIVATE loongrisc_capi loongrisc_cmodel loongrisc_functional GTest::gtest)
target_include_directories(loongrisc_sim_ut PRIVATE ${CMAKE_SOURCE_DIR}/simulator)
target_compile_definitions(loongrisc_sim_ut PRIVATE
    LOONGRISC_SIM_PATH="$<TARGET_FILE:loongrisc_sim>")
add_dependencies(loongrisc_sim_ut loongrisc_sim)

include(GoogleTest)
gtest_discover_tests(loongrisc_sim_ut)
