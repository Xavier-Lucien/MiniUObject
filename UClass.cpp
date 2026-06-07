// ============================================================================
//  MiniUObject - Step 4: UClass 实现（加属性表）
// ----------------------------------------------------------------------------
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Private/UObject/Class.cpp
// ============================================================================

#include "UClass.h"
#include "FProperty.h"

#include <iostream>

// ----------------------------------------------------------------------------
// 构造
// ----------------------------------------------------------------------------
UClass::UClass(const std::string& InClassName, UClass* InSuperClass)
    : ClassName(InClassName)
    , SuperClass(InSuperClass)
{
    std::cout << "[UClass]  +Register  Class=" << ClassName
              << "  Super=" << (SuperClass ? SuperClass->GetClassName() : "<none>")
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构 —— 把这个 UClass 拥有的 FProperty* 全部 delete
//
//   UClass 实例几乎都活在 magic static 里（StaticClass()），析构会发生在
//   程序退出阶段。这里不做日志（避免在静态析构期访问可能已死的 std::cout），
//   只是负责把 new 出来的 FProperty 还回去，保持 valgrind 干净。
// ----------------------------------------------------------------------------
UClass::~UClass()
{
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
