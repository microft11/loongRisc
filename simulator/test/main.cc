#include <gtest/gtest.h>

// SystemC 库自带调用 sc_main 的入口，这里提供自己的 main 运行 gtest，
// 同时保留 sc_main 桩以满足动态加载器的符号解析。
extern "C" int sc_main(int, char**) {
  return 0;
}

int main(int argc, char** argv) {
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}
