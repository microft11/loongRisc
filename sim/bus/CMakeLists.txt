add_library(loongrisc_bus system_bus.cc)
target_include_directories(loongrisc_bus PUBLIC ${CMAKE_SOURCE_DIR}/sim)
target_link_libraries(loongrisc_bus PUBLIC loongrisc_memory loongrisc_device)
