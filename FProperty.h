#pragma once

// ============================================================================
//  MiniUObject - Step 4: FProperty 属性反射
// ----------------------------------------------------------------------------
//  目标：让 UClass 知道"我有哪些字段" —— 把 C++ 编译期的字段布局
//        转成运行期可枚举的元数据，反射系统从此能"驱动行为"。
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/UnrealType.h
//      class FProperty            : public FField
//      class FNumericProperty     : public FProperty
//      class FIntProperty         : public FNumericProperty
//      class FFloatProperty       : public FNumericProperty
//      class FStrProperty         : public FProperty
//      class FObjectPropertyBase  : public FProperty
//
//  ============================================================================
//  ✦ 反射核心思路（一句话讲清楚 FProperty 是干嘛的）：
//
//      字段值仍然存在 C++ 派生类里 —— AMyCharacter::Health 还是个普通 int 成员，
//      内存布局和不写反射时一模一样。FProperty 只是【描述器 + 取值器】，给反射
//      系统提供"按名字 / 按枚举找到字段、读出/写入值"的能力。
//
//      取一个对象的字段值：
//          (uint8_t*) obj + Offset         ← 字段在对象里的字节起点
//          reinterpret_cast<int32_t*>(...) ← 按字段类型解读字节
//
//      "是哪种类型" 用 C++ 多态（虚函数）表达，不用 enum + switch ——
//      这样后续加新类型（FBoolProperty / FArrayProperty / FStructProperty）
//      只是新增一个派生类，不必改"中央 switch"。
//
//  ✦ 三个角色的边界（容易混的）：
//
//      C++ 字段（int Health;）        ← 真正存值的地方，编译期由编译器生成
//      offsetof(AMyCharacter, Health) ← 编译期常量，告诉我们 Health 在对象里
//                                       第几字节（从对象首地址算起）
//      FProperty                     ← 运行期对象，把 "Name + Offset + 类型"
//                                       打包，使得我们能在运行期用一段
//                                       不知道具体派生类的代码处理任意字段
//
//  ✦ 这就是 UObject 反射"驱动行为"的根：
//      - Step 4 (这里):  DumpObject 不知道 AMyCharacter 是什么，但能逐字段打印
//      - Step 5 CDO   :  根据 FProperty 列表把字段拷成默认值
//      - Step 6 GC    :  扫 FObjectProperty 找出对象引用，标记可达
//      - Step 7 序列化:  把每个 FProperty 的值写到 FArchive
//
//  ============================================================================
//  ✦ 我们对 UE 真实结构的简化：
//      ✗ UE 真实版有 FField 中间层（容纳 Owner / Outer / MetaData / Flags）
//      ✗ UE 真实版属性挂在 UStruct 上（UClass 继承 UStruct 继承 UField）
//      ✗ UE 真实版有 ArrayDim / ElementSize（C 风格定长数组）
//      ✗ UE 真实版区分 "Container" 和 "Element" 两层 Offset（TArray 内部用）
//      ✗ UE 真实版有数十种属性子类（Bool / Int8 / Int16 / Enum / Struct / Map ...）
//      ✓ 我们只保留 "Name + Offset + 取值" 三件事
//      ✓ 只支持 4 种类型：Int / Float / Str / Object*  —— 够铺开 GC + 序列化
//
//  ============================================================================
//  ✦ 关于 offsetof 的小坑（学习时容易踩的）：
//
//      offsetof(AMyCharacter, Health) 在 C++ 标准里，对【非 standard-layout】
//      类是 conditionally-supported（编译器实现可以选择支持）。我们的
//      AMyCharacter 继承自 AActor 继承自 UObject，已经不是 standard-layout，
//      但所有主流编译器（GCC / Clang / MSVC）都正常工作 —— UE 自己的反射
//      也是这么用的。如果开了 -Wpedantic 可能会有警告，必要时局部 #pragma
//      关掉，不影响行为正确性。
// ============================================================================

#include <string>
#include <cstdint>

#include "CoreUObjectAPI.h"   // Step 10：COREUOBJECT_API

class UObject;
class FArchive;   // Step 7：前置声明，序列化通道用

// ----------------------------------------------------------------------------
// FProperty —— 字段描述器基类
// ----------------------------------------------------------------------------
class COREUOBJECT_API FProperty
{
public:
    FProperty(const std::string& InName, size_t InOffset)
        : Name(InName)
        , Offset(InOffset)
    {}

    virtual ~FProperty() = default;

    const std::string& GetName()   const { return Name; }
    size_t             GetOffset() const { return Offset; }

    // ------------------------------------------------------------------
    // ContainerPtrToValuePtr<T>
    //   语义："拿到字段 T 在 Container 这个对象内存里的指针"
    //   实现：(uint8_t*) Container + Offset, 然后 reinterpret_cast<T*>
    //
    //   这是反射读写字段的【唯一通道】。所有派生类的 GetValueAsString /
    //   未来的 SetValueFromString / Serialize 都通过这个工具拿原始字段指针。
    // ------------------------------------------------------------------
    template <typename T>
    T* ContainerPtrToValuePtr(UObject* Container) const
    {
        return reinterpret_cast<T*>(
            reinterpret_cast<uint8_t*>(Container) + Offset);
    }
    template <typename T>
    const T* ContainerPtrToValuePtr(const UObject* Container) const
    {
        return reinterpret_cast<const T*>(
            reinterpret_cast<const uint8_t*>(Container) + Offset);
    }

    // 类型标签 —— 给人看的（"int" / "float" / "string" / "Object*"）
    virtual const char* GetPropertyTypeName() const = 0;

    // ------------------------------------------------------------------
    // 反射核心能力 #1：把字段值读成字符串
    //   Step 4 用来在 DumpObject 里展示字段值。
    //   Step 7 序列化会再加一个 SerializeItem(FArchive&, UObject*) 虚函数
    //   —— 那时这里也就成了"统一接口"的最初样板。
    // ------------------------------------------------------------------
    virtual std::string GetValueAsString(const UObject* Container) const = 0;

    // ------------------------------------------------------------------
    // 反射核心能力 #2（Step 5 新增）：把字段值【按字段类型】从一个 container 拷到另一个
    //
    //   Step 5 NewObject 用它把 CDO 的字段值拷到新实例（"默认值传播"）。
    //   实现策略：每个派生 FProperty 子类自己最懂"我这种类型怎么拷"——
    //     - 简单类型（int / float）：直接赋值
    //     - 字符串：std::string operator= 自动深拷
    //     - 对象指针：浅拷贝指针（CDO 引用谁，新实例就引用谁；和 UE 默认行为一致）
    //
    //   对应 UE 源码：
    //     UnrealType.h: FProperty::CopyCompleteValue / CopyCompleteValue_InContainer
    //     UnrealType.h: 真版区分 CopySingleValue / CopyCompleteValue（处理定长数组），
    //                   POD 走 FMemory::Memcpy；非 POD 走 CopyValuesInternal 虚函数
    //   我们不区分 Single / Complete（没有 ArrayDim），也不走"按 flag 选 memcpy"
    //   的快路径——直接每子类一个虚函数实现就够干净。
    // ------------------------------------------------------------------
    virtual void CopyCompleteValue(UObject* Dest, const UObject* Src) const = 0;

    // ------------------------------------------------------------------
    // 反射核心能力 #3（Step 7 新增）：把字段值序列化进 / 反序列化出 FArchive
    //
    //   和 GetValueAsString / CopyCompleteValue 一样，每个子类最懂"我这种
    //   类型怎么读写字节"。但因为 FArchive 的 operator<< 是【方向对称】的，
    //   这一个函数同时承担了"存"和"读"两件事 —— 调用方（UObject::Serialize）
    //   完全不关心当前是存还是读。
    //
    //   各类型策略：
    //     int / float : Ar << 字段引用（定长字节）
    //     string      : Ar << 字段引用（长度前缀 + 字符）
    //     Object*     : 不能直接存指针（进程重启后地址失效）！存对象的
    //                   "稳定身份"（我们用名字），读时按名字回 GUObjectArray
    //                   解析。对应 UE 真版的 FPackageIndex + import/export 表。
    //
    //   对应 UE 源码：UnrealType.h  FProperty::SerializeItem(FStructuredArchive...)
    //              各子类 override（FIntProperty::SerializeItem 等）
    // ------------------------------------------------------------------
    virtual void SerializeItem(FArchive& Ar, UObject* Container) const = 0;

protected:
    std::string Name;
    size_t      Offset;
};

// ----------------------------------------------------------------------------
// 派生：四种基础类型
//
//   每个派生类的实现只关心两件事：
//     - 我的类型字符串叫什么（"int" 等）
//     - 怎么把这种类型的字节解读成字符串
//
//   注意 using FProperty::FProperty 把基类构造函数继承下来，省去重复样板。
// ----------------------------------------------------------------------------
class COREUOBJECT_API FIntProperty : public FProperty
{
public:
    using FProperty::FProperty;
    const char* GetPropertyTypeName() const override { return "int"; }
    std::string GetValueAsString(const UObject* Container) const override;
    void        CopyCompleteValue (UObject* Dest, const UObject* Src) const override;
    void        SerializeItem     (FArchive& Ar, UObject* Container) const override;
};

class COREUOBJECT_API FFloatProperty : public FProperty
{
public:
    using FProperty::FProperty;
    const char* GetPropertyTypeName() const override { return "float"; }
    std::string GetValueAsString(const UObject* Container) const override;
    void        CopyCompleteValue (UObject* Dest, const UObject* Src) const override;
    void        SerializeItem     (FArchive& Ar, UObject* Container) const override;
};

class COREUOBJECT_API FStrProperty : public FProperty
{
public:
    using FProperty::FProperty;
    const char* GetPropertyTypeName() const override { return "string"; }
    std::string GetValueAsString(const UObject* Container) const override;
    void        CopyCompleteValue (UObject* Dest, const UObject* Src) const override;
    void        SerializeItem     (FArchive& Ar, UObject* Container) const override;
};

class COREUOBJECT_API FObjectProperty : public FProperty
{
public:
    using FProperty::FProperty;
    const char* GetPropertyTypeName() const override { return "Object*"; }
    std::string GetValueAsString(const UObject* Container) const override;
    void        CopyCompleteValue (UObject* Dest, const UObject* Src) const override;
    void        SerializeItem     (FArchive& Ar, UObject* Container) const override;
};
