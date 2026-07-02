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
file(GLOB ALL_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/*.cpp"
    "${CMAKE_SOURCE_DIR}/*.h"
)

# ----------------------------------------------------------------------------
# Step 10：分模块 —— CoreUObject（引擎，DLL） + Game（main.exe）
#
#   CoreUObject 模块  = 除 main.cpp 外的所有源文件（UObject/UClass/FProperty/
#                       UFunction/GC/序列化/GUObjectArray ...），编成动态库。
#   Game 模块         = main.cpp（AActor / AMyCharacter / main），编成可执行文件，
#                       链接 CoreUObject.dll。
#
#   这正是 UE 的模块结构：CoreUObject 是引擎基础模块，用户的 Game 模块依赖它。
# ----------------------------------------------------------------------------
set(CORE_SOURCES ${ALL_SOURCES})
list(REMOVE_ITEM CORE_SOURCES "${CMAKE_SOURCE_DIR}/main.cpp")

message(STATUS "CoreUObject module sources:")
foreach(src ${CORE_SOURCES})
    message(STATUS "  - ${src}")
endforeach()

# ----------------------------------------------------------------------------
# 目标 1：CoreUObject 动态库（.dll / .so）
#
#   ★ COREUOBJECT_EXPORTS：只给这个目标定义 —— 让 CoreUObjectAPI.h 里的
#     COREUOBJECT_API 展开成 dllexport（"我在造这个 dll，导出符号"）。
#     main 目标不定义它，于是同一个头里 COREUOBJECT_API 变 dllimport。
#     一个头、一个开关、两种身份 —— 这就是 XXX_API 宏的运作方式。
#
#   WINDOWS_EXPORT_ALL_SYMBOLS 我们【不开】：因为已经用 COREUOBJECT_API 精确
#   标注了要导出的符号（这才是 UE 的做法：显式导出，而非一股脑全导）。
# ----------------------------------------------------------------------------
add_library(CoreUObject SHARED ${CORE_SOURCES})
target_include_directories(CoreUObject PUBLIC "${CMAKE_SOURCE_DIR}")
target_compile_definitions(CoreUObject PRIVATE COREUOBJECT_EXPORTS)

# ----------------------------------------------------------------------------
# 目标 2：Game 可执行文件 main(.exe) —— 只有 main.cpp，链接 CoreUObject
# ----------------------------------------------------------------------------
add_executable(main "${CMAKE_SOURCE_DIR}/main.cpp")
target_link_libraries(main PRIVATE CoreUObject)
# Step 11：CoreUObjectAPI.h 默认态改为"空"（支持单体构建），所以 CMake 这条
# 双 dll 路径下，消费方 main 必须显式声明"我在导入 dll"，否则跨 dll 访问全局
# 变量 GUObjectArray 会失效。
target_compile_definitions(main PRIVATE COREUOBJECT_IMPORTS)

# ----------------------------------------------------------------------------
# 严格警告 —— 学习项目尽早暴露隐式 bug（两个目标都要）
# ----------------------------------------------------------------------------
if(MSVC)
    target_compile_options(CoreUObject PRIVATE /W4 /utf-8)
    target_compile_options(main        PRIVATE /W4 /utf-8)
else()
    target_compile_options(CoreUObject PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(main        PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ----------------------------------------------------------------------------
# 让 main.exe 和 CoreUObject.dll 都生成在源码目录里
#   —— 这样 PowerShell 还能 .\main.exe，且 exe 运行时能在【同目录】找到 dll
#      （Windows 的 dll 搜索路径首先看 exe 所在目录）。
# ----------------------------------------------------------------------------
foreach(tgt CoreUObject main)
    set_target_properties(${tgt} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY                "${CMAKE_SOURCE_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG          "${CMAKE_SOURCE_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE        "${CMAKE_SOURCE_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_SOURCE_DIR}"
        RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL     "${CMAKE_SOURCE_DIR}"
    )
endforeach()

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
