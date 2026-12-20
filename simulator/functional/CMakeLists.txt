# 功能黄金模型：无 SystemC、无时序。每个硬件单元一个纯功能类，
# 外加 FunctionalModel 逐指令推进。所有源文件集中在 functional/ 下。
add_library(loongrisc_functional
    device.cc
    device_sram.cc
    dma_engine.cc
    functional_model.cc
    host_core.cc
    host_memory.cc
    host_ops.cc
    matrix_engine.cc
    scalar_core.cc
    system_bus.cc
    vector_engine.cc)
target_include_directories(loongrisc_functional PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
target_link_libraries(loongrisc_functional PUBLIC loongrisc_isa loongrisc_image)
