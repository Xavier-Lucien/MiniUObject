#pragma once

// ============================================================================
//  MiniUObject - Step 5: UObject（接入 ObjectFlags + PostInitProperties + CDO）
// ----------------------------------------------------------------------------
//  Step 3 把 InternalIndex 接入 GUObjectArray；Step 4 让 FProperty 能驱动 Dump；
//  Step 5 加上 UObject 自己关于 CDO 的两块基础设施：
//
//    + ObjectFlags    —— 给每个 UObject 一组 bitset 标签。Step 5 只用一个：
//                        RF_ClassDefaultObject（标识"我是某个类的 CDO"）。
//                        Step 6 GC 还会再加 RF_RootSet / RF_PendingKill 等。
//    + PostInitProperties() —— 虚函数钩子。当 NewObject 把 CDO 默认值拷完，
//                              在交给调用方前调一次，给"运行期补初始化"留口子
//                              （比如 RNG、当前时间、句柄打开等不该写在 CDO 上的东西）。
//    + HasAnyFlags / SetFlags / ClearFlags  —— 标志位操作小三件，UE 完全同名。
//    + 受保护的 ctor 重载（FObjectInitializer 的极简等价）—— 留给 UClass 用，
//      让"创建 CDO"路径能直接传 RF_ClassDefaultObject 进来，普通 NewObject 路径
//      仍走老 ctor（Flags 默认 RF_NoFlags）。
//
//  对应 UE 源码：
//    Public/UObject/Object.h      —— PostInitProperties / PostReinitProperties 声明
//    Public/UObject/ObjectMacros.h:552  —— RF_ClassDefaultObject = 0x10
//    Private/UObject/UObjectGlobals.cpp:4378  —— FObjectInitializer 末尾调 PostInitProperties()
// ============================================================================

#include <string>
#include <cstdint>

#include "CoreUObjectAPI.h"   // Step 10：COREUOBJECT_API 导入/导出宏

class UClass;
class FArchive;    // Step 7：序列化通道
class UFunction;   // Step 8：函数反射

// ============================================================================
//  EObjectFlags —— UObject 实例上的位标记
// ----------------------------------------------------------------------------
//  对应 UE：Public/UObject/ObjectMacros.h（enum EObjectFlags）。
//
//  UE 真版有 30+ 个 flag（RF_Public / RF_Standalone / RF_Transient /
//  RF_ArchetypeObject / RF_RootSet / RF_NeedLoad / ...），每一位对应一个语义。
//  Step 5 只引入【1 个】flag —— RF_ClassDefaultObject —— 因为：
//      ① 这是 CDO 与普通对象在运行期【唯一】的身份差异
//      ② 引入位运算工具一次到位，后续 Step 6/7 直接复用
//
//  位号选 0x10 跟 UE 真版一致（虽然我们暂时只有这一个，后续按 UE 顺序排）。
// ============================================================================
enum EObjectFlags : uint32_t
{
    RF_NoFlags             = 0x00000000,
    RF_ClassDefaultObject  = 0x00000010,   // Step 5：标识 CDO
    RF_RootSet             = 0x00000100,   // Step 6：GC 不回收带此标志的对象（手动根）
};

// ============================================================================
//  反射四件套全景图 —— 看代码前先把这四个名字的边界画清楚
// ----------------------------------------------------------------------------
//  名字              层次              是什么                                   一类有几个
//  ---------------   ---------------   ---------------------------------------  -------
//  C++ 关键字 class  语言层            声明一个 C++ 类型本身（编译期概念）        N/A
//  UClass（类型）    反射元数据类型层  我们自己写的一个 C++ 类，用来"描述别的类"  整个程序里只有 1 个 UClass 类型
//  UClass 实例      反射元数据实例层  每个用户类对应【一个】UClass 对象（slot）  每个用户类各有 1 个，全程序唯一
//  StaticClass()    反射入口函数层    每个用户类提供的"取我自己的 UClass"接口    每个用户类各有 1 个函数
//  ClassPrivate     运行期实例字段    UObject 的成员，存"我属于哪个 UClass 实例" 每个 UObject 实例各有 1 个
//
//  一句话锁死：
//      "C++ class AActor" 是【类型】；
//      "AActor::StaticClass()" 返回的 UClass* 是【那个类型对应的元数据实例】；
//      "obj->ClassPrivate" 是【某个具体对象指向那个元数据实例的指针】。
//
//  常见混淆点（也是初学最容易绕进去的地方）：
//    ✗ "为什么每个类都能更新 UClass？"   —— 没有"更新"，每个类只构造 1 次（magic static）。
//    ✗ "靠 ClassName 字符串区分类？"     —— 不靠。靠的是【UClass slot 的指针地址】。
//    ✗ "AActor::StaticClass / APawn::StaticClass 长得一样为啥返回不同？"
//                                        —— 因为是【两个不同函数】，各自的 static 槽位地址天然不同。
//
//  详细机制见 UObject.cpp::StaticClass() 和 main.cpp 中的 ASCII 内存图。
// ============================================================================

class COREUOBJECT_API UObject
{
public:
    // ------------------------------------------------------------------
    // StaticClass —— 反射入口（详见 UObject.cpp 同名函数的实现注释）
    //   返回值是【全程序唯一】的 UClass 实例指针。
    //   每个 UObject 派生类都要写一个自己的 StaticClass()，
    //   它们各自的函数体里都有一个 `static UClass Instance(...)` —— 那一行
    //   是反射系统的"奇点"：靠 C++ 的 magic static 一行同时满足
    //     【lazy 创建】+【全程序唯一】+【线程安全】 三件事。
    // ------------------------------------------------------------------
    static UClass* StaticClass();

    // 默认构造路径：普通对象创建时走这条
    UObject(const std::string& InName = "None", UClass* InClass = nullptr);

    // ------------------------------------------------------------------
    // CDO 构造路径（Step 5 新增）
    //   语义：UClass::CreateDefaultObject 调用时使用，把 RF_ClassDefaultObject
    //         直接写进 ObjectFlags，名字写成 "Default__ClassName"。
    //   为什么不让默认构造接受 Flags？—— UE 真版用 FObjectInitializer 走这件事，
    //   我们极简版只用一个独立 ctor 重载就够了，避免污染普通 NewObject 路径。
    // ------------------------------------------------------------------
    UObject(const std::string& InName, UClass* InClass, EObjectFlags InFlags);

    virtual ~UObject();

    UObject(const UObject&) = delete;
    UObject& operator=(const UObject&) = delete;

    const std::string& GetName()     const { return NamePrivate; }
    UClass*            GetClass()    const { return ClassPrivate; }
    int32_t            GetUniqueID() const { return InternalIndex; }

    bool IsA(const UClass* SomeClass) const;

    // ------------------------------------------------------------------
    // ObjectFlags 操作（Step 5 新增）
    //   全套语义和 UE 真版一致：
    //     - HasAnyFlags(F)  ：(ObjectFlags & F) != 0  —— 任一位命中即真
    //     - HasAllFlags(F)  ：(ObjectFlags & F) == F  —— 全部位命中才真
    //     - SetFlags / ClearFlags ：按位置 1 / 清 0
    //   Step 5 主要消费者：
    //     UClass::CreateDefaultObject  → 创建后立刻 SetFlags(RF_ClassDefaultObject)
    //     NewObject                    → if (!CDO->HasAnyFlags(RF_ClassDefaultObject)) ...
    //     DumpObject                   → 输出时打 [CDO] 前缀
    // ------------------------------------------------------------------
    EObjectFlags GetFlags()              const { return ObjectFlags; }
    bool HasAnyFlags(EObjectFlags F)     const { return (ObjectFlags & F) != 0; }
    bool HasAllFlags(EObjectFlags F)     const { return (ObjectFlags & F) == F; }
    void SetFlags  (EObjectFlags F)
    {
        ObjectFlags = (EObjectFlags)((uint32_t)ObjectFlags | (uint32_t)F);
    }
    void ClearFlags(EObjectFlags F)
    {
        ObjectFlags = (EObjectFlags)((uint32_t)ObjectFlags & ~(uint32_t)F);
    }

    // ------------------------------------------------------------------
    // PostInitProperties —— 默认值拷贝完成之后的运行期初始化钩子（Step 5 新增）
    //
    //   时序（NewObject 视角）：
    //     1) new T(name)                        ← C++ 构造函数：字段拿到【硬编码初始值】
    //     2) [Step 5 新增] 沿 UClass 链遍历 FProperty:
    //        FProperty::CopyCompleteValue(this, CDO)   ← 把 CDO 的当前值覆盖到 this
    //     3) [Step 5 新增] this->PostInitProperties()  ← 给"不该写在 CDO 上的东西"留口子
    //          典型用例：随机数种子、当前时间戳、动态资源句柄
    //     4) NewObject 把指针返还给调用方
    //
    //   CDO 自己也会走一次 PostInitProperties（在 CreateDefaultObject 末尾），
    //   所以基类实现里【不要】依赖"this 是不是 CDO"——要按情况分支就用
    //   HasAnyFlags(RF_ClassDefaultObject) 判一下。
    //
    //   对应 UE 源码：
    //     Object.h:225          virtual void PostInitProperties();
    //     UObjectGlobals.cpp:4378  Obj->PostInitProperties();   ← FObjectInitializer 末尾调
    // ------------------------------------------------------------------
    virtual void PostInitProperties();

    // ------------------------------------------------------------------
    // AddReferencedObjects（Step 6 新增）—— GC 引用追踪的核心钩子
    //
    //   GC Mark 阶段对每个"已标记可达"的对象调一次这个虚函数。
    //   实现者把自己持有的 UObject* 引用传给 Collector，GC 会继续递归
    //   标记它们为可达。
    //
    //   默认实现：利用反射自动追踪——遍历 UClass 继承链上所有 FObjectProperty，
    //   读出 UObject* 字段值，交给 Collector。所以只要字段已注册反射，
    //   派生类通常不需要 override。
    //
    //   对应 UE：UObject::AddReferencedObjects（由代码生成自动填充）
    //           FGCObject::AddReferencedObjects（非 UObject 的 GC 根）
    // ------------------------------------------------------------------
    virtual void AddReferencedObjects(class FReferenceCollector& Collector);

    // ------------------------------------------------------------------
    // Serialize（Step 7 新增）—— 反射驱动的存档 / 读档入口
    //
    //   默认实现：沿 UClass 继承链（super-first 顺序）遍历所有 FProperty，
    //   对每个调 P->SerializeItem(Ar, this)。因为 FArchive 的 << 是方向对称的，
    //   这一个函数同时是"存"和"读"——Ar 是 Writer 就写出，是 Reader 就读入。
    //
    //   派生类一般不用 override：只要字段已注册反射，存读就自动覆盖。
    //   需要额外存"非 UPROPERTY 状态"时才 override，并在末尾调
    //   Super::Serialize(Ar)（和 UE 真版约定一致）。
    //
    //   对应 UE：Object.h  virtual void Serialize(FArchive& Ar);
    //          Obj.cpp   UObject::Serialize → SerializeScriptProperties
    //                    （遍历 PropertyLink 调 SerializeBin / SerializeItem）
    // ------------------------------------------------------------------
    virtual void Serialize(FArchive& Ar);

    // ------------------------------------------------------------------
    // ProcessEvent（Step 8 新增）—— C++/蓝图交互的统一调用入口
    //
    //   使用方式：
    //     struct FMyParms { int32_t Damage = 0; };
    //     FMyParms P{ 30 };
    //     Obj->ProcessEvent(Obj->FindFunction("TakeDamage"), &P);
    //
    //   内部直接委托给 Function->Invoke(this, Parms)，让 UFunction 自己
    //   决定走 ScriptImpl 还是 NativeImpl。
    //   对应 UE：ScriptCore.cpp  UObject::ProcessEvent(UFunction*, void*)
    // ------------------------------------------------------------------
    void ProcessEvent(UFunction* Function, void* Parms);

    // ------------------------------------------------------------------
    // FindFunction（Step 8 新增）—— 按名字在继承链上查找 UFunction
    //
    //   委托给 ClassPrivate->FindFunction(name)，后者沿 SuperClass 链向上找。
    //   对应 UE：UObject::FindFunction / FindFunctionChecked
    // ------------------------------------------------------------------
    UFunction* FindFunction(const std::string& FuncName) const;

    virtual void DumpObject() const;

private:
    // ------------------------------------------------------------------
    // DumpPropertiesRecursive —— 递归打印继承链上每一层声明的字段
    //   实现细节见 UObject.cpp。这里只是个内部 helper，不公开。
    //   设计上从根类（UObject）向下打印，让"祖先字段在前 / 子类追加字段在后"
    //   的人类阅读顺序成立。
    // ------------------------------------------------------------------
    void DumpPropertiesRecursive(const UClass* Cls) const;

protected:
    int32_t      InternalIndex;
    EObjectFlags ObjectFlags;   // Step 5：默认 RF_NoFlags；CDO 那条 ctor 会塞 RF_ClassDefaultObject
    // ★ ClassPrivate：指向 T::StaticClass() 返回的那块全程序唯一的 UClass slot。
    //   关键性质：【指针相等 == 是同一个类】。所以 IsA / IsChildOf 全都是指针比较，
    //   不需要比较 ClassName 字符串。
    //   ⚠️ Step 3 的已知坑：基类构造函数里写 ClassPrivate 时，"this 当前的动态类型"
    //      还停留在基类那一层，所以派生类对象的 ClassPrivate 会被钉死成基类的 UClass。
    //      详见 README "已知差异" 第 2 行（计划在 Step 3 末尾或 NewObject 实装时修复）。
    UClass*      ClassPrivate;
    std::string  NamePrivate;
};
