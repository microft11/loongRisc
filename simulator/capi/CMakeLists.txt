add_library(loongrisc_capi loongrisc_sim.cc)
target_include_directories(loongrisc_capi PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
target_link_libraries(loongrisc_capi PUBLIC loongrisc_cmodel)
