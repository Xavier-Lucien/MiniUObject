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

#include <iostream>

// ----------------------------------------------------------------------------
// UObject::StaticClass()
//   函数内 static —— 反射系统的"奇点"，不变
// ----------------------------------------------------------------------------
UClass* UObject::StaticClass()
{
    static UClass Instance("Object", /*SuperClass=*/nullptr);
    return &Instance;
}

// ----------------------------------------------------------------------------
// 构造
//   InternalIndex 现在来自 GUObjectArray，不再是简单计数器
// ----------------------------------------------------------------------------
UObject::UObject(const std::string& InName, UClass* InClass)
    : InternalIndex(-1)   // 先占位，下面登记后写入
    , ClassPrivate(InClass ? InClass : StaticClass())
    , NamePrivate(InName)
{
    // 把自己登记到全局对象表
    InternalIndex = GUObjectArray.AllocateUObjectIndex(this);

    std::cout << "[UObject] +Construct  #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class=" << ClassPrivate->GetClassName()
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构
//   自动从全局对象表注销
// ----------------------------------------------------------------------------
UObject::~UObject()
{
    std::cout << "[UObject] -Destruct   #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class=" << (ClassPrivate ? ClassPrivate->GetClassName() : "<null>")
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
// DumpObject
// ----------------------------------------------------------------------------
void UObject::DumpObject() const
{
    std::cout << "[#" << InternalIndex << "] "
              << "Class=" << (ClassPrivate ? ClassPrivate->GetClassName() : "<null>")
              << "  Name=" << NamePrivate
              << std::endl;
}
