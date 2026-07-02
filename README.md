# MiniUObject

一个**一步一步从零实现 UE UObject 系统**的学习项目。
每个 commit 对应学习路线上的一个 Step，可以按 commit 顺序读，也可以 checkout 到任意一步。

## 学习路线

| Step | 主题 | 核心问题 |
|------|------|---------|
| 1 ✓ | 最小 UObject 基类 | 一个对象的"身份"由什么定义？ |
| 2 ✓ | UClass 类型元数据 | 怎么用对象描述"类"？ |
| 3 ✓ | GUObjectArray + NewObject | 怎么把所有对象集中管理？ |
| 4 ✓ | FProperty 属性反射 | 类怎么知道"我有哪些字段"？ |
| 5 ✓ | ClassDefaultObject (CDO) | 字段默认值从哪里来？ |
| 6 ✓ | 简易 GC（Mark & Sweep）+ TObjectPtr | 怎么不用手写 delete？ |
| 7 ✓ | 反射驱动序列化（FArchive）| 怎么把对象存到磁盘 / 网络？ |
| 8 ✓ | UFunction + ProcessEvent | C++ 和蓝图怎么互相调用？ |
| 9 ✓ | UCLASS / GENERATED_BODY 宏包装 | 样板能不能用宏消掉？宏做不到的那一半靠谁？ |
| 10 ✓ | 模块化 + XXX_API 跨 DLL 导出 | 引擎和游戏怎么拆成两个模块？符号怎么跨 DLL？ |
| 11 ✓ | 接入 UHT（无参 GENERATED_BODY + 自动属性注册）| 样板里"枚举字段"那半，交给代码生成器 |

**核心原则**：先把 UObject 的 5 个核心机制（UClass、GUObjectArray、FProperty、GC、序列化）用最朴素的方式做出来 —— 不引入任何宏。所有派生类都手写 `StaticClass()`、手写属性注册。**看清裸机制之后（Step 1–8），Step 9 才回头加宏 —— 这样才真正理解"宏在帮我做什么、又有哪一半它做不到"。**

> ⚠️ **Step 11 起本工程依赖 UHT**：`GameClasses.h` 用【无参】`GENERATED_BODY()`，需要 UHT 生成的 `GameClasses.generated.h`/`GameClasses.gen.cpp` 才能编译。UHT 由姊妹项目 **MiniUBT** 提供，构建请走 `MiniUBT`（`dotnet run --project src/MiniUBT`），**裸 CMake 不再自足**（缺生成物会编译失败）。这正是真 UE 的现实：项目离不开 UBT/UHT。若想 checkout 到"纯 CMake 自足"的版本，回到 Step 10 的 commit。

### Step 6：简易 GC（Mark & Sweep）

`GarbageCollection.h/.cpp` 实现了最朴素的"标记—清扫"：从根集合（CDO + `RF_RootSet` 对象）出发，
通过每个对象的 `AddReferencedObjects` 递归标记可达对象，然后清扫所有不可达对象。配套进阶：
`UClass : UObject`（用 `FReflectionBootstrap` 解决"类的类是谁"的鸡生蛋）、`TObjectPtr<T>`
（类型安全的指针包装，`TObjectPtr.h` 里有完整的模板教学注释）。

### Step 7：反射驱动序列化（FArchive）

`Serialization.h/.cpp` 实现了 UE `FArchive` 最精妙的设计 —— **一套 `operator<<` 同时干"存"和"读"**，
方向由 `IsSaving()/IsLoading()` 决定，上层 `UObject::Serialize` 只写一遍：

```
FMemoryWriter Writer;  Obj->Serialize(Writer);   // 存：字段字节 → buffer
FMemoryReader Reader(Blob);  NewObj->Serialize(Reader);  // 读：buffer → 字段
```

- **值字段**（int/float/string）：`FProperty::SerializeItem` 把字节直接读写，完整往返。
- **对象引用**（`FObjectProperty`）：**不存裸指针**（地址进程间无意义），存对象的"稳定身份"
  （我们用名字），读回时按名字到 `GUObjectArray` 解析成当前进程的指针。对应 UE 真版的
  `FPackageIndex` + import/export 表（`FLinkerLoad`）。

`main.cpp` 的 Phase 0.7 演示完整存档→读档往返，含字节级 hex dump。

### Step 9：UCLASS / GENERATED_BODY 宏包装

`ObjectMacros.h` 用宏把过去逐类重复的样板包起来 —— 这正是 UE 的 `UCLASS` / `GENERATED_BODY` 在做的事：

```cpp
UCLASS()
class AMyCharacter : public AActor
{
    GENERATED_BODY(AMyCharacter, AActor)     // 吃掉 typedef Super + StaticClass 声明 + 两条构造函数
public:
    UPROPERTY() int32_t Health = 100;        // UPROPERTY() 是空标记宏（真 UE 里给 UHT 扫描）
    // ...
};

// ── 相当于 UHT 生成的 XXX.generated.cpp ──
BEGIN_CLASS(AMyCharacter, AActor)
    ADD_PROPERTY(FIntProperty, Health)       // = new FIntProperty("Health", offsetof(ThisClass, Health))
    // ...
END_CLASS()
```

- **`GENERATED_BODY(TClass, TSuperClass)`**：一行消除 `typedef Super/ThisClass` + `StaticClass()` 声明 + 两条构造函数。顺带**根治了 `ClassPrivate` 被基类 ctor 钉死的坑**（普通构造路径把本类 `StaticClass()` 沿三参链一路传到 `UObject`，从一开始就写对）。
- **`BEGIN_CLASS/ADD_PROPERTY/END_CLASS`**：展开 `StaticClass()` 定义 + 属性注册，对应 UE 的 UHT 生成物 `Z_Construct_UClass_XXX`。
- **`UCLASS()/UPROPERTY()/UFUNCTION()`**：真·空标记宏，仅为观感，讲清"它们在真 UE 里只是给 UHT 扫描的锚点"。

**这一步最重要的认知**：宏只能消除**声明/定义样板**；「枚举一个类有哪些字段」预处理器办不到 —— 真 UE 靠 **UnrealHeaderTool（UHT）** 这个独立代码生成器扫描 `UPROPERTY` 标记生成注册代码。我们没有 UHT，所以把「UHT 本该生成的注册代码」半自动地手写在 `BEGIN_CLASS` 块里。看清这条边界，才算真正读懂了「UCLASS 宏 + UHT」这套组合各自负责哪一半。函数注册（`UFunction` + 实现体 lambda）故意保持手写，因为那是业务逻辑而非样板 —— 宏不该也无法代劳。

**为什么不一开始就上宏？** 宏只是"使用便利性"的糖衣，不是 UObject 系统的本质。先看清裸机制，再回头加宏，才会真的理解"宏在帮我做什么"。

### Step 10：模块化 + `XXX_API` 跨 DLL 导出

把项目拆成【两个模块】，正好对应 UE 的模块结构：

| 模块 | 内容 | 编译产物 |
|------|------|---------|
| **CoreUObject**（引擎基础模块） | `UObject`/`UClass`/`FProperty`/`UFunction`/GC/序列化/`GUObjectArray` … | `libCoreUObject.dll` |
| **Game**（用户模块） | `main.cpp`：`AActor` / `AMyCharacter` / `main` | `main.exe`（链接 dll） |

核心是 `CoreUObjectAPI.h` 里的 `COREUOBJECT_API` 宏（= UE 的 `COREUOBJECT_API` / `<Module>_API`）：

```cpp
#if defined(_WIN32)
#  ifdef COREUOBJECT_EXPORTS
#    define COREUOBJECT_API __declspec(dllexport)   // 编译 dll 自身：导出
#  else
#    define COREUOBJECT_API __declspec(dllimport)   // 使用 dll：导入
#  endif
#endif
```

CMake 只给 `CoreUObject` 目标定义 `COREUOBJECT_EXPORTS`，于是同一个头文件在 dll 侧展开成 `dllexport`、在 exe 侧展开成 `dllimport` —— **一个头、一个开关、两种身份**，这就是 `XXX_API` 宏的全部。

**三个必须讲清的跨 DLL 铁律**（详见 `CoreUObjectAPI.h` 注释）：

1. **全局变量 `GUObjectArray` 必须导出**。它是全进程唯一的对象总表；不导出的话 exe 会拿到自己的一份空表，dll 造的对象和 exe 造的对象进两张不同的表，GC/序列化全乱。运行时 exe 侧 `DumpAllObjects()` 能打印出 dll 内部创建的 UClass/CDO + exe 侧创建的实例，全在同一张表里 —— 这就是导出成功的铁证。
2. **magic static 跨 DLL 仍是单例，但"住在哪个模块"看函数定义在哪**。`UObject::StaticClass()`（定义在 dll）的 UClass 活在 dll；`AMyCharacter::StaticClass()`（定义在 exe）的 UClass 活在 exe；两者都往同一个 `GUObjectArray` 登记。正因如此，模板/inline（`NewObject<T>`/`TObjectPtr<T>`）**不导出**——它们要在使用方就地实例化。
3. **ABI 必须一致**：dll 与 exe 必须同一套编译器/运行时/编译选项（`UObject` 有虚函数、类里有 STL 成员，跨边界都依赖统一 ABI）。这正是 UE 强制"整个项目一个工具链"的原因。

> 注：游戏模块的 `AActor`/`AMyCharacter` 是最上层，无需导出，所以 `GENERATED_BODY` 不带 API 宏；真 UE 里 `GENERATED_BODY` 会带 `<Module>_API`，因为引擎其它模块可能引用这些类。

## 编译运行

本项目用 CMake 构建，加新 `.cpp` 不用改任何脚本（CMake 自动发现源文件）。

### 第一次：configure（生成构建脚本）

```powershell
cmake -S . -B build -G "MinGW Makefiles"
```

`-G` 选生成器：
- Windows + MinGW（本仓库默认）：`"MinGW Makefiles"`
- Windows + Visual Studio：`"Visual Studio 17 2022"`
- 跨平台 Ninja：`Ninja`（更快，需先装 ninja）

### 之后每次：增量编译 + 运行

```powershell
cmake --build build
.\main.exe
```

新增 / 修改 `.cpp` 后**只跑 `cmake --build build`** 就够了，不用重新 configure（CMakeLists.txt 里启用了 `CONFIGURE_DEPENDS`，新文件会被自动收集）。

### 在终端看完整输出（PowerShell 偶尔会截显）

```powershell
.\main.exe > out.txt 2>&1 ; type out.txt   # 重定向到文件，绝不丢内容
.\main.exe | more                          # 分页显示
cmd /c "main.exe & pause"                  # 用 cmd 跑，渲染最稳
```

(后续 Step 加入新的 .cpp 后，CMake 会自动收集，不用改任何东西。)

## 设计原则

- **每一步都能编译运行**，不会出现"中间状态"。
- **命名风格故意贴近 UE 源码**（`ClassPrivate` / `NamePrivate` / `InternalIndex` 等），方便对照阅读 `Engine/Source/Runtime/CoreUObject/`。
- **简化但不歪曲**：用 `std::string` 替代 `FName`、用裸指针替代 `TObjectPtr`，但核心机制（反射、CDO、GC、序列化）和 UE 原版保持同构。

## 参考的真实 UE 源码（UE 5.6）

本仓库每一步都对照真实引擎源码学习。本机引擎根目录：
`D:\Program Files\Epic Games\UE_5.6\Engine`

关键文件按学习路线排列：

| 我们的 Step | UE 真实源码（CoreUObject 模块）|
|------------|------|
| Step 1 / 2 | `Public/UObject/UObjectBase.h` `Public/UObject/Object.h` `Public/UObject/Class.h` |
| Step 3 | `Public/UObject/UObjectArray.h` `Public/UObject/UObjectGlobals.h` |
| Step 4 | `Public/UObject/UnrealType.h` `Public/UObject/PropertyTag.h` |
| Step 5 | `Public/UObject/Class.h:2992` (`ClassConstructorType`) `Public/UObject/Class.h:3103` (`ClassDefaultObject`) `Public/UObject/Class.h:3509` (`GetDefaultObject`) `Private/UObject/Class.cpp:4951` (`UClass::CreateDefaultObject`) `Public/UObject/Object.h:225` (`PostInitProperties`) `Private/UObject/UObjectGlobals.cpp:4378` (FObjectInitializer 末尾调 `PostInitProperties`) `Private/UObject/UObjectGlobals.cpp:4508` (`InitProperties`，遍历 `PropertyLink` 调 `CopyCompleteValue_InContainer`) `Public/UObject/ObjectMacros.h:552` (`RF_ClassDefaultObject = 0x10`) `Public/UObject/ObjectMacros.h:715` (`#define DEFAULT_OBJECT_PREFIX TEXT("Default__")`) |
| Step 6 | `Private/UObject/GarbageCollection.cpp` `Public/UObject/ReferenceToken.h` |
| Step 7 | `Public/Serialization/Archive.h`（`FArchive` / `ArIsLoading` / `ArIsSaving` / `operator<<`）`Public/Serialization/MemoryWriter.h` `Public/Serialization/MemoryReader.h` `Private/UObject/Obj.cpp::Serialize`（`UObject::Serialize` → `SerializeScriptProperties`）`Private/UObject/UnrealType.cpp`（`FProperty::SerializeItem`）|
| Step 8 | `Public/UObject/Class.h`（`UFunction`）`Private/UObject/ScriptCore.cpp`（`UObject::ProcessEvent` / `UFunction::Invoke`）|
| Step 9 | `Public/UObject/ObjectMacros.h`（`UCLASS` `UPROPERTY` `UFUNCTION` `GENERATED_BODY` `DECLARE_CLASS` `IMPLEMENT_CLASS`）UnrealHeaderTool 生成的 `XXX.generated.cpp`（`Z_Construct_UClass_XXX`）|
| Step 10 | `Runtime/Core/Public/Windows/WindowsPlatform.h`（`DLLEXPORT`/`DLLIMPORT`）各模块的 `<Module>_API` 宏（由 UnrealBuildTool 依据"正在编译哪个模块"自动定义）`*.Build.cs`（模块依赖声明）|

## ⚠️ 与真实 UE 的已知差异（会在后续 Step 修复）

| 差异 | 原因 | 修复时机 |
|------|------|---------|
| ~~`UClass` 暂时不继承 `UObject`~~ ✅ Step 6 进阶已修复 | UE 真实结构是 `UClass : UStruct : UField : UObject`。我们的极简版直接 `UClass : UObject`（跳过 UStruct / UField 两层）。通过 `FReflectionBootstrap`（一次性原子构造 UObject 的 UClass + UClass 的 UClass）+ `PendingClassFixups` 回填解决了鸡生蛋问题，并把 UClass 实例自动标记为 `RF_RootSet` 防止 GC 误删。详见 `UClass.h` 的 bootstrap 注释。 | ✅ Step 6 进阶 |
| ~~派生类的 `ClassPrivate` 在基类构造时被钉死~~ ✅ Step 9 已修复 | 过去要在每个派生类构造函数尾部手动 `ClassPrivate = StaticClass()` 纠正。Step 9 的 `GENERATED_BODY` 生成的普通构造路径直接把【本类 `StaticClass()`】沿三参构造链一路传到 `UObject`，`ClassPrivate` 从一开始就是正确的最派生类型 —— 系统性根治，想漏都漏不掉。 | ✅ Step 9 |
| 没有 `FName` 字符串池 | 用 `std::string` 顶替，原理一致（字符串池里的索引），不影响理解反射 | 后续可选 |
| ~~没有 `TObjectPtr`~~ ✅ Step 6 进阶已加入 | `TObjectPtr.h` 实现了类型安全的指针包装（`sizeof` 等于裸指针、零运行期开销、SFINAE 控制派生→基类转换）。演示用例的 `AMyCharacter::Target` 已从裸 `UObject*` 升级为 `TObjectPtr<AMyCharacter>`。注意这是同步包装版，UE 真版还多了延迟解析 / 访问追踪 / 远程句柄（见 `UObjectBase::ClassPrivate` 用的 `TNonAccessTrackedObjectPtr`）。 | ✅ Step 6 进阶 |
| `FProperty` 没有 `FField` 中间层、不挂在 `UStruct` 上 | UE 真实结构是 `FField -> FProperty`，属性挂在 `UStruct` 上（UClass 继承 UStruct）。简化掉中间层不影响理解反射的核心机制（按 offset 解读字节）。 | 不打算修复——这是为学习而做的合理简化 |
| 没有 `FObjectInitializer` | UE 真版用 `FObjectInitializer` 把 (Class, Outer, Name, Flags, Template) 包成对象传进 ClassConstructor，析构时还会触发 `PostConstructInit`（含 `InitProperties` + `PostInitProperties`）。我们 Step 5 把它简化成"普通函数指针 + NewObject 显式调用 CopyDefaultsFromCDO + PostInitProperties"，行为同构，省掉一个中间对象。 | 不打算修复——核心机制（CDO 拷贝 + PostInit）原理一致 |
| 没有 `RF_ArchetypeObject` / `Archetype` / `SubobjectOverrides` | UE 真版除了 CDO 还有 Archetype（更通用的"模板对象"，蓝图实例化用）和 SubobjectOverrides（蓝图改子组件默认值）。这些都建立在 CDO 基础设施上。 | 超出 MiniUObject 范围 |
| CDO 不参与"实例化子对象"（CPF_InstancedReference）| UE 真版 CDO 上的 UObject* 字段如果带 `CPF_InstancedReference` 标记，CopyCompleteValue 会自动深拷一份子对象（每个 Actor 都有自己的 Component）。我们 Step 5 只做指针浅拷贝（CDO 引用谁，新实例就引用谁）。 | 超出 MiniUObject 范围 |
| 没有 `UCLASS / GENERATED_BODY` 宏 | ~~故意不引入~~ ✅ Step 9 加入（带参）→ ✅ Step 11 变【无参】 | Step 9 用带参 `GENERATED_BODY(本类,父类)` + 手写 `BEGIN_CLASS/ADD_PROPERTY/END_CLASS`；Step 11 接入 UHT 后 `GENERATED_BODY()` 变回无参、属性注册由 UHT 生成，手写注册块退役。 | ✅ Step 11 |
| ~~没有 UnrealHeaderTool（UHT）代码生成器~~ ✅ Step 11 由 MiniUBT 提供 | Step 11 起姊妹项目 **MiniUBT** 里的 mini-UHT 在编译前扫描 `UCLASS/UPROPERTY`，生成 `<H>.generated.h`（无参 `GENERATED_BODY()` 真身）+ `<H>.gen.cpp`（属性注册）。代价：本工程从此**离不开 UHT**，须由 MiniUBT 构建。 | ✅ Step 11（MiniUBT）|
