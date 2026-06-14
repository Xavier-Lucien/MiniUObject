// ============================================================================
//  MiniUObject - Step 6 进阶: UClass : UObject 的实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Private/UObject/Class.cpp
//
//  本文件最大变化是【FReflectionBootstrap】+【PendingClassFixups】两件事，
//  它们解决"UClass 继承 UObject 引出的鸡生蛋"。详细推演见 UClass.h 注释。
// ============================================================================

#include "UClass.h"
#include "UObject.h"
#include "UObjectArray.h"
#include "FProperty.h"
#include "UFunction.h"    // Step 8
#include "GarbageCollection.h"

#include <iostream>
#include <vector>

// ============================================================================
//  Bootstrap 内部状态 —— 仅本翻译单元可见
// ----------------------------------------------------------------------------
//  GClassOfClasses
//      bootstrap 完成后指向 UClass 自己的 UClass（class-of-classes）。
//      构造任意 UClass 时，如果它已就位，新 UClass 的 ClassPrivate 立刻指它；
//      如果还没就位（说明我们正处在 bootstrap 中段），暂存进 PendingClassFixups
//      等会回填。
//
//  PendingClassFixups
//      bootstrap 完成前已被构造的所有 UClass 实例的列表。FReflectionBootstrap
//      的构造函数体末尾一次性扫这张表把每个 ClassPrivate 写好。
// ============================================================================
namespace {

UClass* GClassOfClasses = nullptr;

std::vector<UClass*>& PendingClassFixups()
{
    static std::vector<UClass*> v;
    return v;
}

// ----------------------------------------------------------------------------
// FReflectionBootstrap —— 共享原子构造结构
//
//   一个 magic-static FReflectionBootstrap 实例同时持有：
//       ObjectClass     —— 对应 UObject 类型
//       ClassOfClasses  —— 对应 UClass 类型本身
//
//   两个 UClass 都【在该结构构造】期间被构造（成员初始化列表里），
//   构造函数体在它俩都 alive 之后才运行，那时再做四件事：
//     (a) 设 GClassOfClasses = &ClassOfClasses
//     (b) 设 ClassOfClasses.SuperClass = &ObjectClass   ← UClass : UObject 的继承关系
//     (c) 扫描 PendingClassFixups，把每个 UClass 的 ClassPrivate 设为
//         &ClassOfClasses（含 ObjectClass 和 ClassOfClasses 自己；ClassOfClasses
//         自指 = 自己的"类型"是自己）
//     (d) 清空 pending
//
//   注意：这两个成员构造时 UObject 基类 ctor 收到 InClass=nullptr，所以它们的
//         ClassPrivate 暂时为 nullptr —— 全靠 (c) 的回填。
// ----------------------------------------------------------------------------
struct FReflectionBootstrap
{
    UClass ObjectClass;
    UClass ClassOfClasses;

    FReflectionBootstrap()
        : ObjectClass("Object",
                      /*Super=*/nullptr,
                      &MakeDefaultClassConstructor<UObject>)
        , ClassOfClasses("Class",
                         /*Super=*/nullptr,   // (b) 中回填
                         /*Ctor=*/nullptr)    // UClass 暂不参与 CDO 路径
    {
        // 调 UClass 的内部接线函数完成 (a)~(d)
        UClass::BootstrapWire(&ObjectClass, &ClassOfClasses);
    }
};

FReflectionBootstrap& GetBootstrap()
{
    // C++ magic static：第一次访问时构造，线程安全，全程序仅 1 份
    static FReflectionBootstrap Inst;
    return Inst;
}

} // anonymous namespace

// ============================================================================
//  UClass::StaticClass / UClass::GetBootstrapObjectClass
// ----------------------------------------------------------------------------
//  两个入口都路由到同一个 FReflectionBootstrap —— 谁先被调用谁就触发整个
//  bootstrap，另一个之后直接拿到结果。
// ============================================================================
UClass* UClass::StaticClass()
{
    return &GetBootstrap().ClassOfClasses;
}

UClass* UClass::GetBootstrapObjectClass()
{
    return &GetBootstrap().ObjectClass;
}

// ============================================================================
//  UClass::BootstrapWire —— 接线
// ----------------------------------------------------------------------------
//  设为 UClass 的 private static 函数，让它能直接访问 SuperClass / ClassPrivate
//  等 protected 成员（ClassPrivate 是 UObject 的 protected，被 UClass 继承）。
// ============================================================================
void UClass::BootstrapWire(UClass* ObjClass, UClass* ClassOfClassesPtr)
{
    GClassOfClasses = ClassOfClassesPtr;

    // (b) UClass : UObject 的继承关系
    ClassOfClassesPtr->SuperClass = ObjClass;

    // (c) 回填所有"在 bootstrap 中段被构造"的 UClass 的 ClassPrivate
    //     —— 至少包含 ObjClass 和 ClassOfClassesPtr 自己；
    //        如果用户先调过 AMyCharacter::StaticClass() 触发了一连串
    //        StaticClass()，这些更早期的 UClass 也都在 pending 里。
    for (UClass* C : PendingClassFixups())
    {
        C->ClassPrivate = ClassOfClassesPtr;
        std::cout << "[UClass]   bootstrap-fixup  '" << C->GetName()
                  << "'.ClassPrivate = '" << ClassOfClassesPtr->GetName() << "'"
                  << (C == ClassOfClassesPtr ? "  (self-reference)" : "")
                  << std::endl;
    }
    PendingClassFixups().clear();

    std::cout << "[UClass]   bootstrap ready: ObjectClass=#"
              << ObjClass->GetUniqueID()
              << "  ClassOfClasses=#" << ClassOfClassesPtr->GetUniqueID()
              << std::endl;
}

// ============================================================================
//  UClass 构造
// ----------------------------------------------------------------------------
//  关键流程：
//    1) 调 UObject 基类 ctor，传 InClass=nullptr —— 这避免了 UObject ctor
//       回去找 StaticClass()（那会触发递归）。
//    2) 设 UClass 自己的成员（ClassName / SuperClass / ClassConstructor）。
//    3) 如果 GClassOfClasses 已经就位，立刻设 ClassPrivate；否则进 pending。
//    4) SetFlags(RF_RootSet)：UClass 实例活在 .data 段，GC 不准 delete。
// ============================================================================
UClass::UClass(const std::string& InClassName,
               UClass*            InSuperClass,
               ClassConstructorType InClassConstructor)
    : UObject(InClassName, /*InClass=*/nullptr)   // bootstrap-style：稍后回填 ClassPrivate
    , ClassName(InClassName)
    , SuperClass(InSuperClass)
    , ClassConstructor(InClassConstructor)
{
    if (GClassOfClasses)
    {
        // Bootstrap 已就绪：直接绑定
        ClassPrivate = GClassOfClasses;
    }
    else
    {
        // 还在 bootstrap 中段：登记到 pending，等会统一回填
        PendingClassFixups().push_back(this);
    }

    // UClass 实例是 GC 根（避免 GC 试图 delete 一个 .data 段的对象）
    SetFlags(RF_RootSet);

    std::cout << "[UClass]  +Register  Class=" << ClassName
              << "  Super=" << (SuperClass ? SuperClass->GetClassName() : "<none>")
              << (ClassConstructor ? "  [has ctor]" : "  [no ctor]")
              << "  [RootSet]"
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构
//
//   注意 ~UClass 的执行顺序（C++ 标准 destruct order）：
//     1) UClass::~UClass 函数体 ↓（这里）
//     2) UClass 成员反序析构（ClassConstructor / ClassDefaultObject / Properties /
//                              SuperClass / ClassName）
//     3) UObject::~UObject 函数体（打印日志 + GUObjectArray.FreeUObjectIndex）
//     4) UObject 成员反序析构
//
//   ⚠️ 第 3 步的日志若要打印 ClassPrivate->GetClassName()，而 ClassPrivate 指
//      自己（class-of-classes 自引用）的情况下，ClassName 已在第 2 步析构！
//      所以 UObject::~UObject 里特判 `ClassPrivate == this -> "<self>"`。
// ----------------------------------------------------------------------------
UClass::~UClass()
{
    if (ClassDefaultObject)
    {
        delete ClassDefaultObject;
        ClassDefaultObject = nullptr;
    }
    for (FProperty* P : Properties)
        delete P;
    Properties.clear();

    for (UFunction* F : Functions)   // Step 8
        delete F;
    Functions.clear();
}

// ----------------------------------------------------------------------------
// IsChildOf —— 沿父链向上找
// ----------------------------------------------------------------------------
bool UClass::IsChildOf(const UClass* Other) const
{
    if (!Other) return false;
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        if (Cur == Other) return true;
    }
    return false;
}

// ----------------------------------------------------------------------------
// DumpInheritance
// ----------------------------------------------------------------------------
void UClass::DumpInheritance() const
{
    std::cout << "Inheritance: ";
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        std::cout << Cur->ClassName;
        if (Cur->SuperClass) std::cout << " <- ";
    }
    std::cout << std::endl;
}

// ============================================================================
//  Step 4: 属性元数据
// ============================================================================
void UClass::AddProperty(FProperty* Prop)
{
    if (!Prop) return;

    Properties.push_back(Prop);

    std::cout << "[UClass]  +Prop      "
              << ClassName << "::" << Prop->GetName()
              << " : " << Prop->GetPropertyTypeName()
              << "  @offset=" << Prop->GetOffset()
              << std::endl;
}

FProperty* UClass::FindProperty(const std::string& InName) const
{
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        for (FProperty* P : Cur->Properties)
        {
            if (P && P->GetName() == InName) return P;
        }
    }
    return nullptr;
}

// ============================================================================
//  Step 8: 函数元数据
// ============================================================================
void UClass::AddFunction(UFunction* Func)
{
    if (!Func) return;
    Functions.push_back(Func);
    std::cout << "[UClass]  +Func      "
              << ClassName << "::" << Func->GetName()
              << "\n";
}

UFunction* UClass::FindFunction(const std::string& InName) const
{
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        for (UFunction* F : Cur->Functions)
            if (F && F->GetName() == InName) return F;
    }
    return nullptr;
}

// ============================================================================
//  Step 5: CDO 实现
// ============================================================================
UObject* UClass::GetDefaultObject(bool bCreateIfNeeded)
{
    if (ClassDefaultObject == nullptr && bCreateIfNeeded)
    {
        CreateDefaultObject();
    }
    return ClassDefaultObject;
}

UObject* UClass::CreateDefaultObject()
{
    if (ClassDefaultObject != nullptr) return ClassDefaultObject;

    if (!ClassConstructor)
    {
        std::cerr << "[UClass]  CreateCDO  Class=" << ClassName
                  << "  no ClassConstructor registered, abort\n";
        return nullptr;
    }

    // 父类 CDO 先递归就位（只取副作用；父类字段默认值靠下面的 C++ ctor 链传播，不手动拷）
    if (SuperClass)
    {
        SuperClass->GetDefaultObject(/*bCreateIfNeeded=*/true);
    }

    const std::string CDOName = "Default__" + ClassName;
    std::cout << "[UClass]   CreateCDO  Class=" << ClassName
              << "  -> '" << CDOName << "'"
              << std::endl;

    ClassDefaultObject = ClassConstructor(this, CDOName, RF_ClassDefaultObject);

    // 不从父 CDO 拷字段：默认值来源只有 C++ 构造函数（父 ctor 先跑铺底、子 ctor 可覆盖），
    // 子 CDO 构造完即正确。原先此处从父 CDO 拷父字段，会冲掉子类覆盖且属多余，已删除。
    // （UE 对原生类同理：InitProperties 见到 DefaultData==本类 CDO 时什么都不拷。）

    ClassDefaultObject->PostInitProperties();

    return ClassDefaultObject;
}

// ============================================================================
//  Step 6 进阶: AddReferencedObjects（GC 引用追踪）
// ----------------------------------------------------------------------------
//   UClass 自身没有用 AddProperty 注册过反射字段，所以基类的反射驱动版
//   AddReferencedObjects 什么也找不到。这里手写一份显式列举：
//     - SuperClass     —— UClass 实例
//     - ClassDefaultObject —— CDO
//   这是 UE 真版 UClass::AddReferencedObjects 的等价物（剥掉 Interfaces /
//   ClassConfigName / FuncMap 等高级特性）。
// ============================================================================
void UClass::AddReferencedObjects(FReferenceCollector& Collector)
{
    UObject::AddReferencedObjects(Collector);
    if (SuperClass)         Collector.AddReference(SuperClass);
    if (ClassDefaultObject) Collector.AddReference(ClassDefaultObject);
    for (UFunction* F : Functions)             // Step 8：UFunction 也是 UObject
        if (F) Collector.AddReference(F);
}
