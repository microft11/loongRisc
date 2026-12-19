add_library(loongrisc_isa decoder.cc)
target_include_directories(loongrisc_isa PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
