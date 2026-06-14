// ============================================================================
//  MiniUObject - Step 4 / Step 5: FProperty 实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Private/UObject/UnrealType.cpp
//      Engine/Source/Runtime/CoreUObject/Private/UObject/PropertyXxx.cpp
//
//  Step 4 这一份只关心一件事：给定 (UObject* container, size_t offset)，把字段值
//  读成字符串。实现极朴素 —— Step 4 的目标就是把"反射读字段"这条管线接通，
//  后续 Step 会沿着同样的多态结构加 Serialize / 比较 / 拷贝 / 引用枚举。
//
//  Step 5 加了 CopyCompleteValue：把字段值【按字段类型】从一个 container 拷到
//  另一个 container，是 NewObject 把 CDO 默认值传播到新实例的反射通道。
//  对应 UE：FProperty::CopyCompleteValue / CopyValuesInternal（UnrealType.h:856）
// ============================================================================

#include "FProperty.h"

#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"     // Step 7：FObjectProperty 按名字解析引用
#include "Serialization.h"    // Step 7：FArchive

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

// ============================================================================
//  Step 5: CopyCompleteValue —— "默认值传播"的反射通道
// ----------------------------------------------------------------------------
//  统一模板：每个子类都用 ContainerPtrToValuePtr<具体类型> 拿到字段地址，
//  然后做"按 C++ 类型本身的拷贝语义"赋值。这就是 UE 真版 CopyValuesInternal
//  的极简等价物——区别只在于 UE 还要处理 ArrayDim（C 风格定长数组的 N 个元素）
//  和 POD 快路径（直接 memcpy），我们都没有，所以直接 *Dst = *Src 就够了。
//
//  注意：每种类型的"拷贝"语义自然不同——
//      int / float : 值拷贝，把 4 个字节直接覆盖（C++ 默认行为）
//      string      : std::string 自带深拷贝（new 一块字符 buffer）
//      UObject*    : 浅拷贝指针——CDO 引用谁，新实例就引用谁。这是 UE
//                    默认行为；UE 真版要"实例化（深拷一份子对象）"必须显式
//                    打 Instanced 标志（CPF_InstancedReference），不在我们 Step 5
//                    的范围。
// ============================================================================
void FIntProperty::CopyCompleteValue(UObject* Dest, const UObject* Src) const
{
    *ContainerPtrToValuePtr<int32_t>(Dest)
        = *ContainerPtrToValuePtr<int32_t>(Src);
}

void FFloatProperty::CopyCompleteValue(UObject* Dest, const UObject* Src) const
{
    *ContainerPtrToValuePtr<float>(Dest)
        = *ContainerPtrToValuePtr<float>(Src);
}

void FStrProperty::CopyCompleteValue(UObject* Dest, const UObject* Src) const
{
    *ContainerPtrToValuePtr<std::string>(Dest)
        = *ContainerPtrToValuePtr<std::string>(Src);
}

void FObjectProperty::CopyCompleteValue(UObject* Dest, const UObject* Src) const
{
    // 字段类型是 UObject*，所以拿到的是 UObject** —— 直接覆盖指针。
    *ContainerPtrToValuePtr<UObject*>(Dest)
        = *ContainerPtrToValuePtr<UObject*>(Src);
}

// ============================================================================
//  Step 7: SerializeItem —— 反射驱动序列化
// ----------------------------------------------------------------------------
//  定长 / 变长值类型直接 Ar << 字段引用，方向（存/读）由 Archive 自己决定。
// ============================================================================
void FIntProperty::SerializeItem(FArchive& Ar, UObject* Container) const
{
    Ar << *ContainerPtrToValuePtr<int32_t>(Container);
}

void FFloatProperty::SerializeItem(FArchive& Ar, UObject* Container) const
{
    Ar << *ContainerPtrToValuePtr<float>(Container);
}

void FStrProperty::SerializeItem(FArchive& Ar, UObject* Container) const
{
    Ar << *ContainerPtrToValuePtr<std::string>(Container);
}

// ----------------------------------------------------------------------------
// FObjectProperty —— 对象引用的序列化是【整个序列化系统里最难的一块】
//
//   为什么不能直接存指针？
//     UObject* 是内存地址。存盘后进程退出，下次启动这块地址早被别的东西占了。
//     所以序列化【绝不能存裸地址】，必须存一个【跨进程稳定的身份】，读回来时
//     再用这个身份去【解析（resolve）】成当前进程里的真实指针。
//
//   UE 真版怎么做？
//     用 FPackageIndex —— 一个指向当前包 import/export 表的索引。export 表记录
//     "本包内定义的对象"，import 表记录"引用的外部对象的路径名"。序列化对象引用
//     时存这个索引；加载时 LinkerLoad 按索引查表，必要时连带加载被引用的包。
//
//   我们的极简版：
//     存 → 被引用对象的【名字字符串】（nullptr 存空串）
//     读 → 按名字回 GUObjectArray 查找，解析成当前进程的指针
//     这抓住了"引用按稳定身份存、按表解析读"的核心，省掉了包 / Linker 机制。
//     ⚠️ 简化代价：名字不保证唯一（同名取第一个）；真版用全路径名 + 包隔离。
// ----------------------------------------------------------------------------
void FObjectProperty::SerializeItem(FArchive& Ar, UObject* Container) const
{
    UObject** PPtr = ContainerPtrToValuePtr<UObject*>(Container);

    if (Ar.IsSaving())
    {
        std::string RefName = (*PPtr) ? (*PPtr)->GetName() : std::string();
        Ar << RefName;
    }
    else
    {
        std::string RefName;
        Ar << RefName;
        *PPtr = RefName.empty()
                    ? nullptr
                    : GUObjectArray.FindObjectByName(RefName);
    }
}
