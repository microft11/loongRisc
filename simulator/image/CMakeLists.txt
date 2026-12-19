add_library(loongrisc_image program_image.cc)
target_include_directories(loongrisc_image PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
