// ============================================================================
//  MiniUObject - Step 3: UObject 实现（GUObjectArray 接入版）
// ----------------------------------------------------------------------------
//  Step 3 的改动：
//    + 构造函数：InternalIndex 改为从 GUObjectArray.AllocateUObjectIndex 获取
//                —— 不再用 Step 1/2 那个简单的全局自增计数器
//    + 析构函数：自动调 GUObjectArray.FreeUObjectIndex 注销
//    + 删除 AllocateInternalIndex（废弃）
//
//  这意味着从此刻起，**所有 UObject 实例都集中受管**：
//      - GUObjectArray.GetNumLiveObjects() 知道一共活着几个
//      - 通过 IndexToObject(N) 能反查到对象
//      - GC 能遍历所有对象（Step 6 用）
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"
#include "FProperty.h"
#include "Serialization.h"   // Step 7：FArchive
#include "UFunction.h"        // Step 8：ProcessEvent

#include <iostream>
#include <vector>

// ----------------------------------------------------------------------------
// UObject::StaticClass()
// ----------------------------------------------------------------------------
//  Step 6 进阶（UClass : UObject 之后）：
//      UObject::StaticClass 不再用本地 `static UClass Instance(...)` —— 改为
//      委托给 UClass.cpp 里的【共享 Bootstrap 结构】。
//
//      原因：UClass 现在继承自 UObject。这意味着每个 UClass 实例本身也是一个
//            UObject —— 它也需要"自己的类"（ClassPrivate）。而 UClass 的类
//            就是 UClass::StaticClass()。形成经典先有鸡还是先有蛋：
//
//                想构造 UObject's UClass  → 需要 UClass::StaticClass() 已经存在
//                想构造 UClass's UClass   → 需要 UObject::StaticClass() 已经存在
//
//      解法：把"UObject 的 UClass"和"UClass 的 UClass"一起在一个 Bootstrap 结构
//            里【同时构造】，构造完成后再统一回填 ClassPrivate / SuperClass。
//            实际细节在 UClass.cpp 的 FReflectionBootstrap 里实现。
//
//  对应 UE 真版：Z_Construct_UClass_UObject_Statics::ConstructUClass 和
//                Z_Construct_UClass_UClass_Statics::ConstructUClass 互相配合，
//                配合 GetPrivateStaticClassBody 的"启动期 ClassPrivate 回填"。
// ----------------------------------------------------------------------------
//
//  ★ 这一行 `static UClass Instance("Object", nullptr);` 是整个反射系统能跑起来
//    的根。它用 C++ 一个看似不起眼的语法（函数内 static 局部变量，俗称 "magic
//    static"）一举解决了 3 个棘手问题：
//
//    [1] Lazy 创建 —— 第一次调用 StaticClass() 才构造 UClass，没用过的类零开销。
//    [2] 全程序唯一 —— 编译器在 .data 段为这一行分配【一块固定地址的 UClass 内存】
//                     （我们叫它 "slot"），这块内存的地址在编译期就钉死了。
//    [3] 线程安全 + 终生只构造一次 —— C++11 标准 [stmt.dcl]/4 明确规定：
//                     函数内 static 变量的初始化由编译器插入"初始化保护代码"，
//                     第一个执行到这一行的线程负责构造，其余线程阻塞等待。
//
//  ★ 反直觉重点："多次调用 StaticClass()" 不会"多次构造 UClass"！
//
//      第 1 次调 UObject::StaticClass():
//          if (!already_inited) {
//              在 slot_O 这个固定地址上构造 UClass("Object", nullptr);  // ← 唯一一次
//              already_inited = true;
//          }
//          return &slot_O;
//
//      第 2、3、N 次调 UObject::StaticClass():
//          if (false) { ... }                 // ← 整段被跳过
//          return &slot_O;                    // ← 永远是同一个地址
//
//      用 out.txt 验证：整个程序 `[UClass] +Register Class=Object` 这一行
//      只出现 1 次，但实际上 UObject::StaticClass() 被构造函数多次调用过。
//
//  ★ 各派生类的 StaticClass 函数为什么互不冲突？
//
//      AActor::StaticClass / APawn::StaticClass / UObject::StaticClass
//      是【三个不同的函数】，编译器为它们各自生成独立的代码、各自的 static
//      变量在 .data 段拥有【各自独立的内存槽】（slot_O / slot_A / slot_P），
//      地址在编译期就互不相同。所以哪怕函数体写得一模一样，也指向不同 UClass。
//      这就是"靠地址区分类身份"的真正机制。详见 main.cpp 中的 ASCII 内存图。
//
//  ★ 递归触发链 —— 反射系统启动期是这样"自展开"的：
//
//      调 AActor::StaticClass()
//          → 进入 AActor 的 static UClass Instance("Actor", UObject::StaticClass())
//          → 求 UObject::StaticClass() 的值
//              → 触发 UObject 的 magic static 第一次执行
//              → slot_O 上构造 UClass("Object", nullptr)  ← 打印 +Register Object
//              → 返回 &slot_O
//          → 用 &slot_O 作为 SuperClass 参数
//          → slot_A 上构造 UClass("Actor", &slot_O)       ← 打印 +Register Actor
//          → 返回 &slot_A
//
//      整套链条不需要任何"启动器函数"或"全局注册表"——magic static 自己就是。
//
//  ★ 为什么不直接 `new UClass("Object", nullptr)`？
//
//      因为 new 出来的指针：
//        - 每次 new 地址都不同 → 不满足"全程序唯一"
//        - 必须找时机 delete    → 引出生命周期问题
//        - 谁来调 new、何时调   → 引出启动顺序问题
//      magic static 一行把这三件事全规避了。
// ----------------------------------------------------------------------------
UClass* UObject::StaticClass()
{
    // Step 6 进阶：委托给 UClass 的共享 Bootstrap，让 UObject's UClass 和
    // UClass's UClass 在同一个静态结构里被原子构造（避免单独 magic static
    // 的相互递归再入问题）。
    return UClass::GetBootstrapObjectClass();
}

// ----------------------------------------------------------------------------
// 构造（普通对象路径）
//   InternalIndex 现在来自 GUObjectArray
//   ObjectFlags 默认 RF_NoFlags
//
//  Step 6 进阶：ClassPrivate 不再回退到 StaticClass() —— 调用方必须显式传入
//                有效的 UClass*。【唯一例外】是 UClass 自己的 bootstrap 路径：
//                UClass 构造时调 UObject(name, nullptr)，把 ClassPrivate 留作
//                nullptr，由 UClass 构造函数体后续从 GClassOfClasses 回填。
//                （UE 真版 GetPrivateStaticClassBody 同样要求外部传入 ClassPrivate
//                  或后期回填。）
// ----------------------------------------------------------------------------
UObject::UObject(const std::string& InName, UClass* InClass)
    : InternalIndex(-1)
    , ObjectFlags(RF_NoFlags)
    , ClassPrivate(InClass)   // 直接存；bootstrap 时是 nullptr，由 UClass 回填
    , NamePrivate(InName)
{
    InternalIndex = GUObjectArray.AllocateUObjectIndex(this);

    std::cout << "[UObject] +Construct  #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class="
              << (ClassPrivate ? ClassPrivate->GetClassName()
                               : std::string("<bootstrap>"))
              << std::endl;
}

// ----------------------------------------------------------------------------
// 构造（CDO 路径，Step 5 新增）
//   - 由 UClass::CreateDefaultObject 调用，传入 RF_ClassDefaultObject
//   - 名字约定 "Default__ClassName"（UE 真版用 DEFAULT_OBJECT_PREFIX
//     宏拼接：ObjectMacros.h:715 #define DEFAULT_OBJECT_PREFIX TEXT("Default__")）
//   - 行为和默认 ctor 几乎一样，只是日志多了 [CDO] 标记，让创建顺序在 out.txt 里
//     一眼可见
// ----------------------------------------------------------------------------
UObject::UObject(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
    : InternalIndex(-1)
    , ObjectFlags(InFlags)
    , ClassPrivate(InClass)   // Step 6 进阶：与上面一致，不再回退到 StaticClass()
    , NamePrivate(InName)
{
    InternalIndex = GUObjectArray.AllocateUObjectIndex(this);

    const bool bIsCDO = HasAnyFlags(RF_ClassDefaultObject);
    std::cout << "[UObject] +Construct  #" << InternalIndex
              << (bIsCDO ? "  [CDO]" : "")
              << "  Name=" << NamePrivate
              << "  Class="
              << (ClassPrivate ? ClassPrivate->GetClassName()
                               : std::string("<bootstrap>"))
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构
//   自动从全局对象表注销
// ----------------------------------------------------------------------------
UObject::~UObject()
{
    // Step 6 进阶：UClass::StaticClass() 这一类"class-of-classes"对象的
    // ClassPrivate 指向自己（自引用）。在进程退出阶段它先析构 UClass 派生
    // 成员（包括 ClassName）—— 此刻读 ClassPrivate->GetClassName() 是读已析构
    // 的字符串，UB。所以这里特判 ClassPrivate == this，只标记 <self>。
    std::cout << "[UObject] -Destruct   #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class="
              << (ClassPrivate == this ? std::string("<self>")
                 : ClassPrivate        ? ClassPrivate->GetClassName()
                                       : std::string("<null>"))
              << std::endl;

    GUObjectArray.FreeUObjectIndex(this);
}

// ----------------------------------------------------------------------------
// IsA —— 委托给 UClass::IsChildOf
// ----------------------------------------------------------------------------
bool UObject::IsA(const UClass* SomeClass) const
{
    if (!ClassPrivate || !SomeClass) return false;
    return ClassPrivate->IsChildOf(SomeClass);
}

// ----------------------------------------------------------------------------
// PostInitProperties —— Step 5 新增
//
//   基类版只打日志，让"它在何时被调用"在 out.txt 里看得清清楚楚。
//   真实工程里这里通常是空（派生类按需 override）。
//
//   时序提醒（再贴一次，防止读到这看忘）：
//     NewObject:   构造 → 拷 CDO 默认值 → PostInitProperties → 返还指针
//     CreateCDO :  构造 → （CDO 自己没有"上一层 CDO 模板"可拷，跳过）→ PostInitProperties
//
//   对应 UE：Object.h:225 声明；Obj.cpp 中 UObject::PostInitProperties() 实现做
//          一些 CheckDefaultSubobjects 之类的 Editor-only 检查。
// ----------------------------------------------------------------------------
void UObject::PostInitProperties()
{
    std::cout << "[UObject]  PostInit    #" << InternalIndex
              << (HasAnyFlags(RF_ClassDefaultObject) ? "  [CDO]" : "")
              << "  Name=" << NamePrivate
              << std::endl;
}

// ----------------------------------------------------------------------------
// AddReferencedObjects —— Step 6 新增
//
//   默认实现：利用反射自动追踪。沿 UClass 继承链遍历所有 FObjectProperty，
//   读出 UObject* 字段值，交给 Collector。
//   对应 UE 真版：代码生成往 AddReferencedObjects 里插入每个 UPROPERTY(UObject*)
//   的 ARO_ADD 调用，效果一致。
// ----------------------------------------------------------------------------
#include "GarbageCollection.h"

void UObject::AddReferencedObjects(FReferenceCollector& Collector)
{
    for (const UClass* Cls = ClassPrivate; Cls != nullptr; Cls = Cls->GetSuperClass())
    {
        for (FProperty* P : Cls->GetProperties())
        {
            if (!P) continue;
            if (auto* ObjProp = dynamic_cast<FObjectProperty*>(P))
            {
                UObject** Ptr = ObjProp->ContainerPtrToValuePtr<UObject*>(this);
                if (*Ptr)
                {
                    Collector.AddReference(*Ptr);
                }
            }
        }
    }
}

// ----------------------------------------------------------------------------
// Serialize —— Step 7 新增：反射驱动的存档 / 读档
//
//   遍历顺序和 CDO 默认值传播（CopyDefaultsFromCDO）、GC 引用追踪一脉相承：
//   沿 ClassPrivate 继承链 super-first 遍历每层 FProperty，逐个 SerializeItem。
//
//   ★ 关键：存和读复用这一段【完全相同】的代码。顺序由这里的遍历固定下来，
//     Writer 按这个顺序写字节，Reader 按同一顺序读字节，天然对齐。
// ----------------------------------------------------------------------------
void UObject::Serialize(FArchive& Ar)
{
    std::vector<const UClass*> Chain;
    for (const UClass* C = ClassPrivate; C != nullptr; C = C->GetSuperClass())
    {
        Chain.push_back(C);
    }
    for (auto It = Chain.rbegin(); It != Chain.rend(); ++It)
    {
        for (FProperty* P : (*It)->GetProperties())
        {
            if (!P) continue;
            P->SerializeItem(Ar, this);
        }
    }
}

// ----------------------------------------------------------------------------
// ProcessEvent —— Step 8 新增：统一函数调用入口
//
//   找到 Function 后直接委托 Invoke，让 UFunction 自己决定
//   走 ScriptImpl（蓝图覆盖）还是 NativeImpl（C++ 实现）。
//   调用方只需要准备 Parms 块，不需要关心实现在哪里。
//
//   对应 UE：ScriptCore.cpp  UObject::ProcessEvent(UFunction*, void*)
//   真版还要处理：RF_ClassDefaultObject 上的调用保护、递归深度检测、
//   EditorOnly 日志、蓝图 VM 调度（ByteCode 执行）等；这里只保留分派核心。
// ----------------------------------------------------------------------------
void UObject::ProcessEvent(UFunction* Function, void* Parms)
{
    if (!Function)
    {
        std::cout << "[ProcessEvent] WARNING: null UFunction on "
                  << NamePrivate << "\n";
        return;
    }
    const char* ImplLabel =
        Function->HasScriptImpl() ? "[Script]" :
        Function->HasNativeImpl() ? "[Native]" :
        "[No Impl]";
    std::cout << "[ProcessEvent] " << NamePrivate
              << " -> " << Function->GetName()
              << "  " << ImplLabel << "\n";
    Function->Invoke(this, Parms);
}

// ----------------------------------------------------------------------------
// FindFunction —— Step 8 新增：按名字在继承链上查找 UFunction
// ----------------------------------------------------------------------------
UFunction* UObject::FindFunction(const std::string& FuncName) const
{
    if (!ClassPrivate) return nullptr;
    return ClassPrivate->FindFunction(FuncName);
}

// ----------------------------------------------------------------------------
// DumpObject —— Step 4 起改为【反射驱动】
//
//   对比 Step 1–3 的版本：
//
//       // 老版本 —— 一段代码只能打印 UObject 自己定义的字段
//       std::cout << "[#" << InternalIndex << "] "
//                 << "Class=" << ClassPrivate->GetClassName()
//                 << "  Name=" << NamePrivate << std::endl;
//
//   新版本除了头部那行身份信息，会沿 UClass 继承链把每一层声明的 FProperty
//   都打印出来 —— 这段代码不知道 AMyCharacter / APawn / 任何具体派生类，
//   但它能把它们的所有字段值都打出来。这就是反射"驱动行为"的最简形态：
//
//       同一段代码（DumpObject）→ 处理任意 UObject 派生类的任意字段
//
//   后续 Step 用同样的模式：
//       Step 5 CDO    : 遍历 FProperty 把字段拷成默认值
//       Step 6 GC     : 遍历 FObjectProperty 找出引用，标记可达
//       Step 7 序列化 : 遍历 FProperty 把每个字段的字节写到 FArchive
// ----------------------------------------------------------------------------
void UObject::DumpObject() const
{
    std::cout << "[#" << InternalIndex << "] "
              << (HasAnyFlags(RF_ClassDefaultObject) ? "[CDO] " : "")
              << (ClassPrivate ? ClassPrivate->GetClassName() : std::string("<null>"))
              << " '" << NamePrivate << "'"
              << std::endl;

    DumpPropertiesRecursive(ClassPrivate);
}

// ----------------------------------------------------------------------------
// DumpPropertiesRecursive —— 从根类往下打印 FProperty
//
//   策略：先递归到祖先（UObject），再打印当前层的字段。这样输出顺序是
//          UObject 的字段（如果有）
//          ↳ AActor 的字段（如果有）
//          ↳ AMyCharacter 的字段
//        符合人类"先看到继承下来的，再看到子类追加的"阅读直觉。
//
//   注意：这一层没有缩进区分继承层级。原因是 UObject 反射主要给程序看，
//        显示层级反而干扰。如果想看属于哪一层，可以用 GetClass()->GetProperties()
//        各自调用。
// ----------------------------------------------------------------------------
void UObject::DumpPropertiesRecursive(const UClass* Cls) const
{
    if (!Cls)
    {
        return;
    }

    // 先打父类的字段
    DumpPropertiesRecursive(Cls->GetSuperClass());

    // 再打自己声明的
    for (FProperty* P : Cls->GetProperties())
    {
        if (!P) continue;
        std::cout << "    " << P->GetName()
                  << " : " << P->GetPropertyTypeName()
                  << " = " << P->GetValueAsString(this)
                  << std::endl;
    }
}
