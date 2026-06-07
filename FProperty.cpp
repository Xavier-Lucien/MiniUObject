// ============================================================================
//  MiniUObject - Step 4: FProperty 实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Private/UObject/UnrealType.cpp
//      Engine/Source/Runtime/CoreUObject/Private/UObject/PropertyXxx.cpp
//
//  这一份只关心一件事：给定 (UObject* container, size_t offset)，把字段值
//  读成字符串。实现极朴素 —— Step 4 的目标就是把"反射读字段"这条管线接通，
//  后续 Step 会沿着同样的多态结构加 Serialize / 比较 / 拷贝 / 引用枚举。
// ============================================================================

#include "FProperty.h"

#include "UObject.h"
#include "UClass.h"

#include <sstream>

// ----------------------------------------------------------------------------
// FIntProperty
//   字段就是个 int32_t —— ContainerPtrToValuePtr<int32_t> 直接读。
// ----------------------------------------------------------------------------
std::string FIntProperty::GetValueAsString(const UObject* Container) const
{
    const int32_t* Value = ContainerPtrToValuePtr<int32_t>(Container);
    return std::to_string(*Value);
}

// ----------------------------------------------------------------------------
// FFloatProperty
//   用 ostringstream 走默认浮点格式（避免 std::to_string 的 6 位定长尾零）。
// ----------------------------------------------------------------------------
std::string FFloatProperty::GetValueAsString(const UObject* Container) const
{
    const float* Value = ContainerPtrToValuePtr<float>(Container);
    std::ostringstream oss;
    oss << *Value;
    return oss.str();
}

// ----------------------------------------------------------------------------
// FStrProperty
//   字段是 std::string，加一对引号让结果一眼能区分 "字符串" 和 "数字"。
//   ⚠️ offsetof 用在 std::string 这种非平凡类型上，标准里是 conditionally-
//      supported，但 GCC/Clang/MSVC 都正常工作（UE 也是）。详见 FProperty.h
//      头注释。
// ----------------------------------------------------------------------------
std::string FStrProperty::GetValueAsString(const UObject* Container) const
{
    const std::string* Value = ContainerPtrToValuePtr<std::string>(Container);
    return "\"" + *Value + "\"";
}

// ----------------------------------------------------------------------------
// FObjectProperty
//   字段是 UObject*（裸指针）。打印时给出"类'名字'(#index)"格式，
//   方便和 GUObjectArray Dump 出来的内容对照。
//
//   nullptr 单独标识 —— 在 Step 6 GC 阶段，nullptr 表示"空引用，不追踪"。
// ----------------------------------------------------------------------------
std::string FObjectProperty::GetValueAsString(const UObject* Container) const
{
    // 字段类型是 UObject*，所以 ContainerPtrToValuePtr 拿到的是 UObject* const*
    UObject* const* PPtr = ContainerPtrToValuePtr<UObject*>(Container);
    UObject*        P    = *PPtr;

    if (!P)
    {
        return "nullptr";
    }

    std::ostringstream oss;
    const UClass* Cls = P->GetClass();
    oss << (Cls ? Cls->GetClassName() : std::string("<no-class>"))
        << "'" << P->GetName() << "'(#" << P->GetUniqueID() << ")";
    return oss.str();
}
