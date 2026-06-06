# ============================================================================
#  MiniUObject — CMake 构建脚本
# ----------------------------------------------------------------------------
#  设计目标：
#    1) 加新 .cpp 不用改 CMake —— file(GLOB) 自动发现
#    2) 一条命令在 Windows/Linux/macOS 都能编译
#    3) 默认开 Debug + 严格警告，方便学习时尽早发现问题
#    4) 让生成的 main.exe 在源码目录，方便 .\main.exe 运行
# ============================================================================

cmake_minimum_required(VERSION 3.20)

project(MiniUObject
    VERSION     0.1.0
    LANGUAGES   CXX
    DESCRIPTION "Build UE's UObject system from scratch, step by step"
)

# ----------------------------------------------------------------------------
# C++ 标准 —— 我们用了 std::make_unique（C++14） / 函数内 static 局部变量线程安全（C++11+）
# 直接钉到 C++17，跟当前手写编译命令保持一致
# ----------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD          17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS        OFF)   # 关掉编译器私有扩展，写更可移植的代码

# ----------------------------------------------------------------------------
# 默认 Debug 构建（学习项目，要的是看清现象，不是性能）
# ----------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# ----------------------------------------------------------------------------
# 自动收集源码 —— 加新 .cpp/.h 不用改这个文件
#
# 注意：CONFIGURE_DEPENDS 让 CMake 在你新增/删除文件时自动重新 glob，
#       不用每次都重跑 cmake configure（CMake 3.12+）。
# ----------------------------------------------------------------------------
file(GLOB MINIUOBJECT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/*.cpp"
    "${CMAKE_SOURCE_DIR}/*.h"
)

# 调试用：configure 时打印当前收集到的源文件，让你看到哪些文件被纳入
message(STATUS "MiniUObject sources:")
foreach(src ${MINIUOBJECT_SOURCES})
    message(STATUS "  - ${src}")
endforeach()

# ----------------------------------------------------------------------------
# 目标：可执行文件 main(.exe)
# ----------------------------------------------------------------------------
add_executable(main ${MINIUOBJECT_SOURCES})

# 让头文件能被同目录其它文件 #include "..."
target_include_directories(main PRIVATE "${CMAKE_SOURCE_DIR}")

# ----------------------------------------------------------------------------
# 严格警告 —— 学习项目尽早暴露隐式 bug
# ----------------------------------------------------------------------------
if(MSVC)
    target_compile_options(main PRIVATE /W4 /utf-8)
else()
    target_compile_options(main PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ----------------------------------------------------------------------------
# 让 main.exe 直接生成在源码目录里 —— 这样 PowerShell 还能 .\main.exe
# （否则默认生成在 build/ 目录，路径会变）
# ----------------------------------------------------------------------------
set_target_properties(main PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY                "${CMAKE_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG          "${CMAKE_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE        "${CMAKE_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL     "${CMAKE_SOURCE_DIR}"
)

# ----------------------------------------------------------------------------
# 友好提示
# ----------------------------------------------------------------------------
message(STATUS "")
message(STATUS "=== MiniUObject configured ===")
message(STATUS "  Build type : ${CMAKE_BUILD_TYPE}")
message(STATUS "  Compiler   : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Generator  : ${CMAKE_GENERATOR}")
message(STATUS "  Build with : cmake --build build")
message(STATUS "  Run with   : .\\main.exe")
message(STATUS "")
