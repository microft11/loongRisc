add_library(loongrisc_core cpu.cc)
target_include_directories(loongrisc_core PUBLIC ${CMAKE_SOURCE_DIR}/sim)
target_link_libraries(loongrisc_core PUBLIC loongrisc_bus)
