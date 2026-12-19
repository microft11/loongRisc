add_library(loongrisc_device
    accelerator.cc
    dma_engine.cc
    scalar_core.cc
    vector_engine.cc
    matrix_engine.cc)
target_include_directories(loongrisc_device PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
target_link_libraries(loongrisc_device PUBLIC loongrisc_memory loongrisc_isa loongrisc_timing)
