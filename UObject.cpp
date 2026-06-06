// ============================================================================
//  MiniUObject - Step 1: UObject 实现
// ----------------------------------------------------------------------------
//  这一步刻意保持极简：
//      - 构造时分配一个全局唯一的 InternalIndex
//      - 析构时打印一条日志，让我们能直观看到对象生命周期
//      - DumpObject 打印对象身份信息
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Private/UObject/UObjectBase.cpp
// ============================================================================

#include "UObject.h"
// 注意：这里我们故意不 include "UClass.h"
//   因为 Step 1 只用到 UClass*（指针），前置声明就够了。
//   Step 2 真正用到 UClass 的成员（比如 GetClassName()）时再 include。

#include <iostream>

// ----------------------------------------------------------------------------
// 全局自增 ID
//   UE 里这个事由 GUObjectArray 做，Step 4 我们会替换成真正的对象表
// ----------------------------------------------------------------------------
int32_t UObject::AllocateInternalIndex()
{
    // 函数内静态变量 —— 线程不安全，但 Step 1 单线程足够
    static int32_t GNextIndex = 0;
    return GNextIndex++;
}

// ----------------------------------------------------------------------------
// 构造函数
// ----------------------------------------------------------------------------
UObject::UObject(const std::string& InName, UClass* InClass)
    : InternalIndex(AllocateInternalIndex())
    , ClassPrivate(InClass)
    , NamePrivate(InName)
{
    std::cout << "[UObject] +Construct  #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class=" << (ClassPrivate ? "<set>" : "<null>")
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构函数
// ----------------------------------------------------------------------------
UObject::~UObject()
{
    std::cout << "[UObject] -Destruct   #" << InternalIndex
              << "  Name=" << NamePrivate
              << std::endl;
}

// ----------------------------------------------------------------------------
// DumpObject —— 打印对象身份
//   Step 2 之后 ClassPrivate 才真正能拿到类名，这里先做兼容处理
// ----------------------------------------------------------------------------
void UObject::DumpObject() const
{
    std::cout << "[#" << InternalIndex << "] "
              << "Class=" << (ClassPrivate ? "<UClass>" : "<null>")
              << "  Name=" << NamePrivate
              << std::endl;
}
