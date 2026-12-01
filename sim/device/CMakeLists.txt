add_library(loongrisc_device accelerator.cc)
target_include_directories(loongrisc_device PUBLIC ${CMAKE_SOURCE_DIR}/sim)
target_link_libraries(loongrisc_device PUBLIC loongrisc_memory)
