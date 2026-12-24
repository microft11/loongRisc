# Minimal set of LLVM tools kept for LoongRisc compiler development.
create_llvm_tool_options()

add_llvm_tool_subdirectory(llvm-config)
add_llvm_tool_subdirectory(llvm-as)
add_llvm_tool_subdirectory(llvm-dis)
add_llvm_tool_subdirectory(opt)
add_llvm_tool_subdirectory(llc)
add_llvm_tool_subdirectory(llvm-mc)
add_llvm_tool_subdirectory(llvm-objdump)

# Clang frontend
add_llvm_external_project(clang)

set(LLVM_COMMON_DEPENDS ${LLVM_COMMON_DEPENDS} PARENT_SCOPE)
