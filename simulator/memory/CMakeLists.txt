add_library(loongrisc_memory host_memory.cc device_sram.cc)
target_include_directories(loongrisc_memory PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
