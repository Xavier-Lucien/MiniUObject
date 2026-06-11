// ============================================================================
//  MiniUObject - Step 5: UClass 实现（加 CDO + ClassConstructor）
// ----------------------------------------------------------------------------
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Private/UObject/Class.cpp
// ============================================================================

#include "UClass.h"
#include "UObject.h"
#include "FProperty.h"

#include <iostream>

// ----------------------------------------------------------------------------
// 构造
// ----------------------------------------------------------------------------
UClass::UClass(const std::string& InClassName,
               UClass*            InSuperClass,
               ClassConstructorType InClassConstructor)
    : ClassName(InClassName)
    , SuperClass(InSuperClass)
    , ClassConstructor(InClassConstructor)
{
    std::cout << "[UClass]  +Register  Class=" << ClassName
              << "  Super=" << (SuperClass ? SuperClass->GetClassName() : "<none>")
              << (ClassConstructor ? "  [has ctor]" : "  [no ctor]")
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构 —— 把这个 UClass 拥有的 FProperty* 和 CDO 全部 delete
//
//   UClass 实例几乎都活在 magic static 里（StaticClass()），析构会发生在
//   程序退出阶段。这里不做日志（避免在静态析构期访问可能已死的 std::cout），
//   只是负责把 new 出来的资源还回去。
//
//   Step 5 新增：delete CDO。CDO 是 new 出来的 UObject 实例；UE 真版交给 GC，
//   我们手动 delete 即可，行为等价。
// ----------------------------------------------------------------------------
UClass::~UClass()
{
    if (ClassDefaultObject)
    {
        delete ClassDefaultObject;
        ClassDefaultObject = nullptr;
    }
    for (FProperty* P : Properties)
    {
        delete P;
    }
    Properties.clear();
}

// ----------------------------------------------------------------------------
// IsChildOf —— 沿父链向上找
//
//   语义：this 是不是 Other 的（直接或间接）派生类？
//
//   A->IsChildOf(A) == true   （UE 里规定"自己也是自己的子类"）
//   A->IsChildOf(B) == true   当 A 的某个祖先就是 B
//
//   例： APawn(SuperClass=AActor) -> AActor(SuperClass=UObject) -> UObject(nullptr)
//        APawn::StaticClass()->IsChildOf(UObject::StaticClass())
//        = walks: APawn -> AActor -> UObject == Other ✓
// ----------------------------------------------------------------------------
bool UClass::IsChildOf(const UClass* Other) const
{
    if (!Other)
    {
        return false;
    }

    // 从 this 开始，一路向上找，看能不能撞到 Other
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        if (Cur == Other)
        {
            return true;
        }
    }
    return false;
}

// ----------------------------------------------------------------------------
// DumpInheritance —— 打印继承链
//   "Pawn <- Actor <- Object"
// ----------------------------------------------------------------------------
void UClass::DumpInheritance() const
{
    std::cout << "Inheritance: ";
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        std::cout << Cur->ClassName;
        if (Cur->SuperClass)
        {
            std::cout << " <- ";
        }
    }
    std::cout << std::endl;
}

// ============================================================================
//  Step 4: 属性元数据
// ============================================================================

// ----------------------------------------------------------------------------
// AddProperty —— 注册一个字段到这个 UClass
//   - 取得 Prop 的所有权（UClass 析构时统一 delete）
//   - 只追加；UE 真实版没有"按 offset 排序"的保证，我们也按注册顺序排
// ----------------------------------------------------------------------------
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

// ----------------------------------------------------------------------------
// FindProperty —— 按名字找字段，沿 SuperClass 链向上递归
//
//   语义：和 UE 的 UStruct::FindPropertyByName 一致 —— "按名字找字段"
//        应该看到完整继承（子类没声明就到父类找）。
//
//   ⚠️ 与 GetProperties() 的差别：
//        GetProperties()    → 只返回这个类自己声明的字段（不含父类）
//        FindProperty(name) → 沿继承链找（含父类）
//        这两个语义在 UE 里也是分开的，因为有些场景需要"只看本类新增字段"
//        （比如打印差异），有些场景需要"按名字找到任意祖先字段"（比如序列化）。
// ----------------------------------------------------------------------------
FProperty* UClass::FindProperty(const std::string& InName) const
{
    for (const UClass* Cur = this; Cur != nullptr; Cur = Cur->SuperClass)
    {
        for (FProperty* P : Cur->Properties)
        {
            if (P && P->GetName() == InName)
            {
                return P;
            }
        }
    }
    return nullptr;
}

// ============================================================================
//  Step 5: CDO 实现
// ============================================================================

// ----------------------------------------------------------------------------
// GetDefaultObject —— 懒构造入口
//
//   对应 UE：Class.h:3509
//       if (ClassDefaultObject == nullptr && bCreateIfNeeded)
//           InternalCreateDefaultObjectWrapper();
//       return ClassDefaultObject;
//
//   bCreateIfNeeded=false 用在"想看 CDO 是不是已经构造好了，没好就别触发"的
//   场景（UE 真版 GC 标记阶段会用）。我们这里实现成同样语义。
// ----------------------------------------------------------------------------
UObject* UClass::GetDefaultObject(bool bCreateIfNeeded)
{
    if (ClassDefaultObject == nullptr && bCreateIfNeeded)
    {
        CreateDefaultObject();
    }
    return ClassDefaultObject;
}

// ----------------------------------------------------------------------------
// CreateDefaultObject —— 真正干活的人
//
//   对应 UE：Class.cpp:4951 UObject* UClass::CreateDefaultObject()
//
//   极简版的 5 步流程（和 UE 真版一一对应）：
//
//     1) 如果 CDO 已存在，直接返回。                    （UE: Class.cpp:4954）
//     2) 父类的 CDO 先递归造好。                          （UE: Class.cpp:4960~4969）
//        —— 这是关键：父 CDO 的字段值要被复制到子 CDO，所以父 CDO 必须先存在。
//     3) 调 ClassConstructor("Default__ClassName", this, RF_ClassDefaultObject)
//        造一个新的 UObject 实例，C++ 默认 ctor 给字段填硬编码初始值。
//                                                       （UE: Class.cpp:5005~5020）
//     4) 把"父 CDO 的字段值"沿继承链拷到刚造好的子 CDO 上。
//        —— 父类如果在 CDO 上调过 SetSomeField(value)，子类自动继承。
//                                                       （UE: 由 FObjectInitializer
//                                                              内部 InitProperties 完成）
//     5) 调 CDO->PostInitProperties()。                  （UE: UObjectGlobals.cpp:4378）
//
//   注意 UE 真版还有一堆 EDL（Event Driven Loader）/ Blueprint 重生 / Sparse
//   Delegate 注册等分支，我们只保留主干。
// ----------------------------------------------------------------------------
UObject* UClass::CreateDefaultObject()
{
    // 1) 已经存在？直接返回，符合"幂等"语义
    if (ClassDefaultObject != nullptr)
    {
        return ClassDefaultObject;
    }

    if (!ClassConstructor)
    {
        std::cerr << "[UClass]  CreateCDO  Class=" << ClassName
                  << "  ✗ no ClassConstructor registered, abort\n";
        return nullptr;
    }

    // 2) 父类 CDO 先就位（递归终止条件：UObject::StaticClass() 的 SuperClass==nullptr）
    //    这里只取"副作用"——把父类 CDO 递归创建出来，从而在 GUObjectArray 里能看到
    //    "父 CDO 先于子 CDO 构造"的顺序。父类字段的默认值不靠这里手动拷，而是靠下面
    //    第 3 步的 C++ 构造函数链自然传播（原因详见第 4 步注释）。
    if (SuperClass)
    {
        SuperClass->GetDefaultObject(/*bCreateIfNeeded=*/true);
    }

    // 3) 用 ClassConstructor 造 CDO 实例
    //    名字格式 "Default__ClassName" —— 对应 UE 真版 DEFAULT_OBJECT_PREFIX
    //    （ObjectMacros.h:715  #define DEFAULT_OBJECT_PREFIX TEXT("Default__")）
    const std::string CDOName = "Default__" + ClassName;
    std::cout << "[UClass]   CreateCDO  Class=" << ClassName
              << "  -> '" << CDOName << "'"
              << std::endl;

    ClassDefaultObject = ClassConstructor(this, CDOName, RF_ClassDefaultObject);

    // 4) 为什么这里【不】从父类 CDO 拷字段值？
    //    -----------------------------------------------------------------
    //    本实现的默认值来源【只有一个】：C++ 构造函数（成员初值 / ctor body）。
    //    造子类 CDO 走的是 ClassConstructor = `new AMyCharacter(...)`，C++ 会：
    //        先跑父类 ctor（把继承来的字段设成父类默认值）
    //        再跑子类 ctor（子类可以在这里覆盖继承字段）
    //    所以子类 CDO 一构造完，字段值就【已经正确】——父类默认值 + 子类覆盖
    //    都已就位，无需再手动从父 CDO 拷。
    //
    //    ⚠️ 历史 bug（已移除）：这里曾有一段"沿继承链从父 CDO 拷父字段"的循环。
    //       它在子 ctor 跑完【之后】才拷，会用父 CDO 的旧值把子类 ctor 对继承
    //       字段的覆盖【冲掉】；而且该 CDO 随后被 NewObject 整体拷给每个实例，
    //       导致所有实例都继承到错误的值。在纯 C++ ctor 模型下，这一步既多余
    //       （父默认值 ctor 链已传播）又有害（冲掉子类覆盖），故删除。
    //
    //    备注（与 UE 源码对照，已核实）：
    //      · Class.cpp `UClass::CreateDefaultObject()`：也是先
    //        `ParentClass->GetDefaultObject()` 递归造父 CDO，然后
    //        `(*ClassConstructor)(FObjectInitializer(CDO, ParentDefaultObject, InitOptions))`。
    //        但 `InitOptions |= InitializeProperties` 只在【非原生类】
    //        `!HasAnyClassFlags(CLASS_Native | CLASS_Intrinsic)`（即蓝图类）时才加。
    //      · UObjectGlobals.cpp `FObjectInitializer::InitProperties()`：
    //        `bNeedInitialize = !Class->HasAnyClassFlags(CLASS_Native | CLASS_Intrinsic)`，
    //        且当 DefaultData 就是本类 CDO 时【什么都不拷】，原话注释：
    //        "CDO data is already initialized in the object's constructor."
    //    即：对【原生 C++ 类】，UE 同样以 C++ 构造函数为唯一默认值来源，不用父 CDO
    //    覆盖字段；"子 CDO 继承父 CDO 运行期改过的默认值 + reinstancing"是蓝图类专属
    //    路径。我们这个极简版只建模原生类，故删除那段拷贝、与 UE 行为对齐。

    // 5) 让 CDO 自己跑一次 PostInitProperties（运行期补初始化口子）
    ClassDefaultObject->PostInitProperties();

    return ClassDefaultObject;
}
