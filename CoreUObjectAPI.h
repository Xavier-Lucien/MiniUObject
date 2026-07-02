#pragma once

// ============================================================================
//  MiniUObject - Step 10: 模块化 —— COREUOBJECT_API（跨 DLL 导入/导出宏）
// ----------------------------------------------------------------------------
//  这一步把项目拆成【两个模块】，正好对应 UE 的模块划分：
//
//      CoreUObject 模块（本文件所在的一堆核心文件）→ 编成动态库 CoreUObject.dll
//          UObject / UClass / FProperty / UFunction / GC / 序列化 / GUObjectArray
//
//      Game 模块（main.cpp 里的 AActor / AMyCharacter / main）→ 编成 main.exe
//          它 #include CoreUObject 的头、链接 CoreUObject.dll
//
//  ✦ 为什么要 XXX_API 宏？——一个头文件，两种身份
//
//    同一个 UObject.h，会被两拨人 #include：
//      (1) 编译 CoreUObject.dll 自己时  —— 类的符号要【导出 export】给别人用
//      (2) 编译 main.exe（用 dll）时     —— 类的符号要从 dll【导入 import】进来
//
//    Windows 的 DLL 模型要求每个跨边界的符号在这两种场景下分别标注
//    __declspec(dllexport) / __declspec(dllimport)。手写两份头文件是噩梦，
//    所以用一个宏 COREUOBJECT_API + 一个开关 COREUOBJECT_EXPORTS 统一切换：
//
//        编译 dll 时：CMake 给 CoreUObject 目标定义 COREUOBJECT_EXPORTS
//                     → COREUOBJECT_API 展开成 dllexport（"我在造这个 dll"）
//        编译 exe 时：不定义该宏
//                     → COREUOBJECT_API 展开成 dllimport（"我在用这个 dll"）
//
//    这就是 UE 里 COREUOBJECT_API / ENGINE_API / <YourModule>_API 的全部秘密。
//    每个 UE 模块都有一个自己的 XXX_API 宏，定义在该模块生成的
//    XXX.generated / <Module>Module.h 附近，逻辑和本文件一模一样。
//
//  对应 UE 源码：
//      Engine/Source/Runtime/Core/Public/Windows/WindowsPlatform.h
//          #define DLLEXPORT __declspec(dllexport)
//          #define DLLIMPORT __declspec(dllimport)
//      各模块 API 宏由 UnrealBuildTool 依据"当前正在编译哪个模块"自动定义
//      （编译某模块时给它 <MODULE>_API=DLLEXPORT，其它模块拿到 =DLLIMPORT）。
// ============================================================================

// ----------------------------------------------------------------------------
//  平台分支
//    - Windows（MSVC / MinGW 都支持 __declspec）：用 dllexport / dllimport
//    - 其它平台（Linux/macOS 的 GCC/Clang）：用 visibility("default")
//      —— .so/.dylib 默认导出所有符号，标注 default 可见性即可（配合
//         -fvisibility=hidden 时尤其需要）。import 侧无需特殊标注，留空。
//
//  ★ 三态（Step 11 起）——这是支持"单体(monolithic)构建"的关键：
//      COREUOBJECT_EXPORTS 定义 -> 导出（正在编译 CoreUObject 动态库自身）
//      COREUOBJECT_IMPORTS 定义 -> 导入（正在用这个动态库，如 CMake 双 target 的 main）
//      两者都没定义        -> 【留空】（单体构建：所有符号在同一个 exe 镜像里，
//                                       既不导入也不导出）。
//    MiniUBT 把整个工程编成单个 HelloUObject.exe（monolithic），两个宏都不定义，
//    于是 COREUOBJECT_API 展开为空 —— 符号直接解析，不会出现"找 dll 里的 __imp_
//    符号却没有 dll"的链接错误。真 UE 的 monolithic 构建同样把 <MODULE>_API 置空。
// ----------------------------------------------------------------------------
#if defined(COREUOBJECT_EXPORTS)
#  if defined(_WIN32)
#    define COREUOBJECT_API __declspec(dllexport)
#  else
#    define COREUOBJECT_API __attribute__((visibility("default")))
#  endif
#elif defined(COREUOBJECT_IMPORTS)
#  if defined(_WIN32)
#    define COREUOBJECT_API __declspec(dllimport)
#  else
#    define COREUOBJECT_API
#  endif
#else
#  define COREUOBJECT_API   // 单体构建：既不导出也不导入
#endif

// ============================================================================
//  ⚠️ 用这个宏时的三条铁律（都是跨 DLL 最容易翻车的地方，务必看懂）
// ----------------------------------------------------------------------------
//  [1] 全局变量必须导出：extern COREUOBJECT_API FUObjectArray GUObjectArray;
//      GUObjectArray 是【全进程唯一】的对象总表。如果不导出，exe 侧会拿到
//      一份自己的空表 —— dll 里造的对象和 exe 里造的对象进两张不同的表，
//      GC / 序列化 / DumpAllObjects 全部错乱。这是"为什么全局单例必须导出"
//      最直观的活教材。
//
//  [2] magic static 跨 DLL 仍是单例，但"住在哪个模块"取决于函数定义在哪：
//      UObject::StaticClass()（定义在 dll）→ 它的 UClass 活在 dll，只有一份；
//      AMyCharacter::StaticClass()（定义在 exe）→ 它的 UClass 活在 exe，只有
//      一份。两者都往【同一个】GUObjectArray 登记 —— 这正是模块化的精髓：
//      各模块的类各自持有自己的反射元数据，却共享同一张全局对象表。
//      正因如此，模板 / inline 函数（NewObject<T> / TObjectPtr<T> /
//      MakeDefaultClassConstructor<T>）【不】加此宏：它们要在使用方就地实例化，
//      导出反而会制造"两个模块各一份"的麻烦。
//
//  [3] ABI 必须一致：dll 与 exe 必须同一套编译器 / C++ 运行时 / 编译选项。
//      UObject 有虚函数，vtable 跨模块共享要求 ABI 完全一致；类里还有
//      std::string / std::vector / std::function 等 STL 成员，跨边界传递也
//      依赖同一份 STL 实现。这就是 UE 为什么强制"整个项目一个工具链"。
//      （MSVC 下导出含 STL 成员的类会报 C4251 警告，属预期；MinGW/GCC 不报。）
// ============================================================================
