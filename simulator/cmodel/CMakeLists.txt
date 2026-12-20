find_package(SystemCLanguage CONFIG REQUIRED)

# SystemC 周期模型：每个 sc_module 一个文件，cmodel.cc 只做 Simulator 装配。
# 通过组合 functional/ 下的功能 Engine 复用计算，自身只加时序 FSM。
add_library(loongrisc_cmodel
    cmodel.cc
    device_module.cc
    dma_module.cc
    dram_module.cc
    host_core_module.cc
    matrix_module.cc
    mmio_module.cc
    scalar_module.cc
    sram_module.cc
    system_bus_module.cc
    vector_module.cc)
target_include_directories(loongrisc_cmodel PUBLIC ${CMAKE_SOURCE_DIR}/simulator)
target_link_libraries(loongrisc_cmodel PUBLIC SystemC::systemc loongrisc_functional)
