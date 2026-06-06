// ============================================================================
//  MiniUObject - Step 2: UClass 实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Private/UObject/Class.cpp
// ============================================================================

#include "UClass.h"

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
