add_library(loongrisc_memory host_memory.cc)
target_include_directories(loongrisc_memory PUBLIC ${CMAKE_SOURCE_DIR}/sim)
