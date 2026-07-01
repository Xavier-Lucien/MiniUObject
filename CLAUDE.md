# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## 项目性质

这是一个**教学项目**：从零、一步一步、**不引入任何宏**地复刻 UE 的 UObject 系统。
代码本身就是学习材料 —— 头文件里有大量讲解性注释，这是刻意为之，不是冗余，**修改时要保持这种"边写边讲"的注释密度和风格**。

每个 git commit 对应学习路线上的一个 Step（见 README 表格）。改动应当贴合"当前 Step 想演示的机制"，不要提前引入后续 Step 的复杂度（比如 FName 字符串池、FObjectInitializer、宏包装等都是**故意没做**的，README "已知差异"表里列明了哪些是简化、哪些计划后续修、哪些不打算修）。

## 构建与运行

CMake 自动发现源文件（`file(GLOB ... CONFIGURE_DEPENDS)`），**新增/删除 `.cpp`/`.h` 不用改任何脚本**。

Step 10 起分成**两个 target**（对应 UE 模块）：`CoreUObject`（SHARED → `libCoreUObject.dll`，收集除 `main.cpp` 外的所有源文件）+ `main`（EXE，只有 `main.cpp`，链接 dll）。dll 和 exe 都输出到源码根目录（exe 运行时在同目录找到 dll）。跨 dll 导出靠 `CoreUObjectAPI.h` 的 `COREUOBJECT_API` 宏 + 只给 `CoreUObject` 目标定义的 `COREUOBJECT_EXPORTS`。

```powershell
# 第一次：生成构建脚本（仅首次或换生成器时需要）
cmake -S . -B build -G "MinGW Makefiles"   # 本仓库默认 MinGW；也可用 "Visual Studio 17 2022" 或 Ninja

# 之后每次：增量编译 + 运行
cmake --build build
.\main.exe
```

`main.exe` 被配置为生成在**源码根目录**（不是 build/），所以能直接 `.\main.exe`。

PowerShell 偶尔会截断长输出，看完整输出用：
```powershell
.\main.exe > out.txt 2>&1 ; type out.txt
```

没有测试框架。**验证方式是运行 `main.exe`，肉眼比对各 Phase 的输出**（`main.cpp` 的每个 Phase 顶部注释写明了"预期现象"，例如某次 GC 应回收几个对象）。编译用 `-Wall -Wextra -Wpedantic`（MSVC 用 `/W4`），警告应清零。

## 核心架构（读懂这 5 个机制就读懂了整个项目）

整个系统围绕 5 个相互咬合的机制，彼此都靠 `FProperty` 反射串起来：

1. **UClass = "类型即数据"**（`UClass.h/.cpp`）
   每个用户类有一个全程序唯一的 `UClass` 实例，由该类的 `StaticClass()` 用 magic static（函数内 `static UClass Instance(...)`）懒构造。
   **身份判断（IsA / IsChildOf / Cast）全靠 UClass 实例的指针地址相等，不比较类名字符串**。`UObject::ClassPrivate` 存"我属于哪个 UClass 实例"。
   进阶：`UClass : UObject`（简化掉了真版的 UStruct/UField 两层），由此产生"类的类是谁"的鸡生蛋问题，用 `FReflectionBootstrap` 一次性原子构造 UObject 和 UClass 两个 UClass 并回填 ClassPrivate（自引用）解决；晚到的 UClass 进 `PendingClassFixups`。所有 UClass 实例自动 `RF_RootSet`，因为它们活在静态存储区，GC `delete` 会 UB。

2. **GUObjectArray = 全局对象表**（`UObjectArray.h/.cpp`）
   每个 UObject 构造时自动登记、析构时注销，拿到 `InternalIndex`。GC 遍历"所有活对象"、序列化按名字解析对象引用，都查这张表。

3. **FProperty = 字段反射**（`FProperty.h/.cpp`）
   字段值仍是 C++ 派生类里的普通成员；FProperty 只是 `{Name, Offset, 类型}` 的描述器 + 取值器。核心通道是 `ContainerPtrToValuePtr<T>`（`(uint8_t*)obj + Offset` 再 reinterpret_cast）。
   只实现 4 种类型：`FIntProperty / FFloatProperty / FStrProperty / FObjectProperty`，每种用虚函数（不是 enum+switch）实现 4 件事：`GetValueAsString`（Dump）、`CopyCompleteValue`（CDO 传播）、`SerializeItem`（存读）、类型名。**后续这 4 个机制全是"沿 UClass 继承链遍历 FProperty"驱动的**。

4. **CDO（ClassDefaultObject）= 默认值容器**（`UClass.h/.cpp` + `UObjectGlobals.h`）
   每个 UClass 懒构造一个带 `RF_ClassDefaultObject` 的单例对象作为"字段默认值载体"。`NewObject<T>` 流程：`new T(name)` → 取 CDO（`GetDefaultObject`，首次触发 `CreateDefaultObject`）→ `CopyDefaultsFromCDO`（沿继承链从祖先到叶子拷字段）→ `PostInitProperties()` 钩子。CDO 自己由 `ClassConstructor` 函数指针（用 `MakeDefaultClassConstructor<T>` 注入）构造，不走 NewObject 路径。

5. **GC（Mark & Sweep）**（`GarbageCollection.h/.cpp`）
   `CollectGarbage()` 从根集（`RF_ClassDefaultObject` + `RF_RootSet` 对象）出发，对每个可达对象调 `AddReferencedObjects(FReferenceCollector&)` 递归标记，再清扫不可达对象。`UObject::AddReferencedObjects` 默认实现用反射自动追踪所有 `FObjectProperty` 字段，所以派生类一般不用 override。`AddToRoot/RemoveFromRoot` 操作 `RF_RootSet`。

6. **序列化（FArchive）**（`Serialization.h/.cpp`）
   关键设计：**一套方向对称的 `operator<<` 同时干"存"和"读"**，方向由 `FMemoryWriter`(IsSaving) / `FMemoryReader`(IsLoading) 决定。唯一纯虚原语是 `Serialize(void*, int64)`。`UObject::Serialize` 只写一遍遍历逻辑。**对象引用不存裸指针**（地址进程间无意义），存对象名字，读时用 `GUObjectArray::FindObjectByName` 解析回当前进程指针（对应真版的 import/export 表）。

`TObjectPtr<T>`（`TObjectPtr.h`）是类型安全的指针包装（sizeof 等于裸指针、零运行期开销、SFINAE 控制派生→基类转换），有完整模板教学注释。

## 写新类的套路（Step 9 起：用宏）

Step 9 引入 `ObjectMacros.h`（UCLASS / GENERATED_BODY 宏包装）后，`main.cpp` 里的 `AActor` / `AMyCharacter` 是范本：

- 类体内：`UCLASS()` 空标记宏 + `GENERATED_BODY(本类, 父类)`（消除 `typedef Super` / `StaticClass()` 声明 / 两条构造函数样板），字段用 `UPROPERTY()` 空标记宏修饰。
- 文件作用域（类定义之后，相当于 UHT 生成的 `.generated.cpp`）：`BEGIN_CLASS(本类, 父类)` … `END_CLASS()` 展开 `StaticClass()` 定义，中间用 `ADD_PROPERTY(FXxxProperty, 字段名)` 注册字段；函数注册（`UFunction` + `BindNative` 等）**保持手写**，因为实现体是业务逻辑不是样板。
- **不再需要**手写 `ClassPrivate = StaticClass()` 纠正 —— `GENERATED_BODY` 的普通构造路径把本类 `StaticClass()` 沿三参链传到底，`ClassPrivate` 从一开始就正确（Step 9 根治了这个历史坑）。
- **关键边界**：宏只消除声明/定义样板；「枚举字段」预处理器办不到，真 UE 靠 UnrealHeaderTool 生成注册代码，我们没有 UHT 所以 `BEGIN_CLASS` 块是半自动手写。修改宏时务必保持 `ObjectMacros.h` 里讲清这条边界的注释密度。

> 注：UClass / UObject 自身**不用宏**（它们要手写 `FReflectionBootstrap` 解决鸡生蛋），宏只用于普通用户派生类。

> Step 10 模块化后：给 CoreUObject 模块**新增**跨 dll 使用的类/全局变量/自由函数时，记得加 `COREUOBJECT_API`（类写 `class COREUOBJECT_API X`，全局变量 `extern COREUOBJECT_API`，自由函数在返回类型后加）。模板 / inline（`NewObject<T>` / `TObjectPtr<T>` / `MakeDefaultClassConstructor<T>`）**不要**加——它们在使用方就地实例化。游戏模块（`main.cpp`）的类是最上层，无需导出。

## 对照真实引擎源码

每一步都对照 UE 5.6 源码学习，本机引擎根目录 `D:\Program Files\Epic Games\UE_5.6\Engine`。头文件注释里大量标注了对应的 UE 文件与行号（如 `Class.h:3103`、`UObjectGlobals.cpp:4378`）。改动涉及机制本身时，README "参考的真实 UE 源码" 表给出了每个 Step 对应的 CoreUObject 文件清单。
