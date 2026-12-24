#!/usr/bin/env bash
# 配置并构建精简后的 LLVM/Clang 工具链。
#
# 用法：
#   scripts/build-compiler.sh              # 默认构建 clang/opt/llc 等核心工具
#   scripts/build-compiler.sh clang opt    # 只构建指定目标
#   RECONFIGURE=1 scripts/build-compiler.sh  # 强制重新运行 cmake configure
#   JOBS=8 scripts/build-compiler.sh       # 指定并行度
#
# 产物：
#   build/llvm/bin/clang, opt, llc, llvm-as, llvm-dis, llvm-mc, llvm-objdump, llvm-config
#   build/llvm/compile_commands.json（供 clangd 使用，compiler/.clangd 已指向该目录）
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SRC_DIR="${ROOT_DIR}/compiler/llvm"
BUILD_DIR="${LLVM_BUILD_DIR:-${ROOT_DIR}/build/llvm}"
JOBS="${JOBS:-$(sysctl -n hw.ncpu 2>/dev/null || nproc 2>/dev/null || echo 4)}"
DEFAULT_TARGETS=(clang opt llc llvm-as llvm-dis llvm-mc llvm-objdump llvm-config)

if [ "$#" -gt 0 ]; then
    TARGETS=("$@")
else
    TARGETS=("${DEFAULT_TARGETS[@]}")
fi

CMAKE_ARGS=(
    -S "${SRC_DIR}"
    -B "${BUILD_DIR}"
    -DCMAKE_BUILD_TYPE=Release
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
    -DLLVM_ENABLE_ASSERTIONS=ON
    -DLLVM_ENABLE_PROJECTS=clang
    -DLLVM_TARGETS_TO_BUILD=""
    -DLLVM_INCLUDE_TESTS=OFF
    -DLLVM_INCLUDE_EXAMPLES=OFF
    -DLLVM_INCLUDE_BENCHMARKS=OFF
    -DLLVM_INCLUDE_DOCS=OFF
    -DLLVM_INCLUDE_RUNTIMES=OFF
    -DLLVM_ENABLE_BINDINGS=OFF
    -DLLVM_ENABLE_ZLIB=OFF
    -DLLVM_ENABLE_ZSTD=OFF
    -DLLVM_ENABLE_LIBXML2=OFF
    -DLLVM_ENABLE_LIBEDIT=OFF
    -DLLVM_ENABLE_LIBPFM=OFF
    -DLLVM_ENABLE_CURL=OFF
    -DLLVM_ENABLE_HTTPLIB=OFF
    -DLLVM_BUILD_LLVM_DYLIB=OFF
    -DCLANG_ENABLE_CIR=OFF
)

if [ "${RECONFIGURE:-0}" = "1" ] || [ ! -f "${BUILD_DIR}/CMakeCache.txt" ]; then
    echo "[build-compiler] configure: ${SRC_DIR} -> ${BUILD_DIR}"
    cmake "${CMAKE_ARGS[@]}"
else
    echo "[build-compiler] reuse build dir: ${BUILD_DIR}（RECONFIGURE=1 可强制重新配置）"
fi

echo "[build-compiler] build targets: ${TARGETS[*]} (-j ${JOBS})"
cmake --build "${BUILD_DIR}" --target "${TARGETS[@]}" -j "${JOBS}"

echo "[build-compiler] done"
echo "[build-compiler] binaries: ${BUILD_DIR}/bin"
echo "[build-compiler] compile_commands: ${BUILD_DIR}/compile_commands.json"
