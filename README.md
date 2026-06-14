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
| 8（可选） | UCLASS / GENERATED_BODY 宏包装 | 把样板代码用宏包起来 |

**核心原则**：先把 UObject 的 5 个核心机制（UClass、GUObjectArray、FProperty、GC、序列化）用最朴素的方式做出来 —— 不引入任何宏。所有派生类都手写 `StaticClass()`、手写属性注册。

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

**为什么不一开始就上宏？** 宏只是"使用便利性"的糖衣，不是 UObject 系统的本质。先看清裸机制，再回头加宏，才会真的理解"宏在帮我做什么"。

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
| Step 8 | `Public/UObject/ObjectMacros.h`（`UCLASS` `GENERATED_BODY` 宏）|

## ⚠️ 与真实 UE 的已知差异（会在后续 Step 修复）

| 差异 | 原因 | 修复时机 |
|------|------|---------|
| ~~`UClass` 暂时不继承 `UObject`~~ ✅ Step 6 进阶已修复 | UE 真实结构是 `UClass : UStruct : UField : UObject`。我们的极简版直接 `UClass : UObject`（跳过 UStruct / UField 两层）。通过 `FReflectionBootstrap`（一次性原子构造 UObject 的 UClass + UClass 的 UClass）+ `PendingClassFixups` 回填解决了鸡生蛋问题，并把 UClass 实例自动标记为 `RF_RootSet` 防止 GC 误删。详见 `UClass.h` 的 bootstrap 注释。 | ✅ Step 6 进阶 |
| 派生类的 `ClassPrivate` 在基类构造时被钉死 | 需要在派生类构造函数尾部手动纠正 / 或交给 NewObject 在分配阶段写对 | Step 4 演示用例已经手动纠正（在派生类构造函数尾部 `ClassPrivate = StaticClass()`），完整修复（让 NewObject 统一处理）留到后续 Step |
| 没有 `FName` 字符串池 | 用 `std::string` 顶替，原理一致（字符串池里的索引），不影响理解反射 | 后续可选 |
| ~~没有 `TObjectPtr`~~ ✅ Step 6 进阶已加入 | `TObjectPtr.h` 实现了类型安全的指针包装（`sizeof` 等于裸指针、零运行期开销、SFINAE 控制派生→基类转换）。演示用例的 `AMyCharacter::Target` 已从裸 `UObject*` 升级为 `TObjectPtr<AMyCharacter>`。注意这是同步包装版，UE 真版还多了延迟解析 / 访问追踪 / 远程句柄（见 `UObjectBase::ClassPrivate` 用的 `TNonAccessTrackedObjectPtr`）。 | ✅ Step 6 进阶 |
| `FProperty` 没有 `FField` 中间层、不挂在 `UStruct` 上 | UE 真实结构是 `FField -> FProperty`，属性挂在 `UStruct` 上（UClass 继承 UStruct）。简化掉中间层不影响理解反射的核心机制（按 offset 解读字节）。 | 不打算修复——这是为学习而做的合理简化 |
| 没有 `FObjectInitializer` | UE 真版用 `FObjectInitializer` 把 (Class, Outer, Name, Flags, Template) 包成对象传进 ClassConstructor，析构时还会触发 `PostConstructInit`（含 `InitProperties` + `PostInitProperties`）。我们 Step 5 把它简化成"普通函数指针 + NewObject 显式调用 CopyDefaultsFromCDO + PostInitProperties"，行为同构，省掉一个中间对象。 | 不打算修复——核心机制（CDO 拷贝 + PostInit）原理一致 |
| 没有 `RF_ArchetypeObject` / `Archetype` / `SubobjectOverrides` | UE 真版除了 CDO 还有 Archetype（更通用的"模板对象"，蓝图实例化用）和 SubobjectOverrides（蓝图改子组件默认值）。这些都建立在 CDO 基础设施上。 | 超出 MiniUObject 范围 |
| CDO 不参与"实例化子对象"（CPF_InstancedReference）| UE 真版 CDO 上的 UObject* 字段如果带 `CPF_InstancedReference` 标记，CopyCompleteValue 会自动深拷一份子对象（每个 Actor 都有自己的 Component）。我们 Step 5 只做指针浅拷贝（CDO 引用谁，新实例就引用谁）。 | 超出 MiniUObject 范围 |
| 没有 `UCLASS / GENERATED_BODY` 宏 | 故意不引入，先看清裸机制 | Step 8（可选）|
