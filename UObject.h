#pragma once

// ============================================================================
//  MiniUObject - Step 1: 最小 UObject 基类
// ----------------------------------------------------------------------------
//  目标：搞清楚 "一个 UObject 至少需要存什么"
//
//  在真实 UE 里，UObject 在 UObjectBaseUtility.h / UObjectBase.h 里声明。
//  它的核心成员只有 4 个：
//      EObjectFlags        ObjectFlags;     // 对象标记位（GC、CDO、Native...）
//      int32               InternalIndex;   // 在 GUObjectArray 里的下标
//      class UClass*       ClassPrivate;    // 指向自己的类型元数据
//      FName               NamePrivate;     // 对象名字（FName 是字符串池索引）
//
//  Step 1 我们简化三点：
//      1) ObjectFlags 暂时不要（GC 阶段再加）
//      2) UClass* 先用前置声明占位，Step 2 再真正实现它
//      3) NamePrivate 用 std::string 顶替 FName（FName 本质是字符串池里的 ID）
// ============================================================================

#include <string>
#include <cstdint>

// 前置声明 —— Step 2 我们会实现 UClass
class UClass;

class UObject
{
public:
    // ------------------------------------------------------------------
    // 构造 / 析构
    // ------------------------------------------------------------------
    // 注意：真实 UE 里 UObject 的构造是由 NewObject<T>() 控制的，
    //      用户基本不会自己 new。Step 1 我们先允许直接构造，
    //      Step 4 再把构造路径收紧到 NewObject。
    UObject(const std::string& InName = "None", UClass* InClass = nullptr);

    virtual ~UObject();

    // 禁止拷贝 —— UObject 在 UE 里是"身份对象"，不应该被复制。
    UObject(const UObject&) = delete;
    UObject& operator=(const UObject&) = delete;

    // ------------------------------------------------------------------
    // 公开访问器（对应 UE 里的 GetName / GetClass / GetUniqueID）
    // ------------------------------------------------------------------
    const std::string& GetName()     const { return NamePrivate; }
    UClass*            GetClass()    const { return ClassPrivate; }
    int32_t            GetUniqueID() const { return InternalIndex; }

    // 调试用：打印一行 "[#Index] ClassName ObjectName"
    virtual void DumpObject() const;

protected:
    // ------------------------------------------------------------------
    // 核心成员 —— 命名风格故意贴近 UE 源码（XxxPrivate 表示外部不可直接访问）
    // ------------------------------------------------------------------
    int32_t      InternalIndex;   // 在全局对象表里的下标（Step 4 才真正用到）
    UClass*      ClassPrivate;    // 自己的类型元数据（Step 2 实装）
    std::string  NamePrivate;     // 对象名字

private:
    // ------------------------------------------------------------------
    // Step 1 临时使用的"全局自增 ID 分配器"
    //   - UE 里这个工作由 GUObjectArray 完成（Step 4 替换）
    //   - 现在先用一个静态计数器顶一下，让我们能看到每个对象有唯一编号
    // ------------------------------------------------------------------
    static int32_t AllocateInternalIndex();
};
