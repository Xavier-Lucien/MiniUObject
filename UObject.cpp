// ============================================================================
//  MiniUObject - Step 2: UObject 实现（升级版）
// ----------------------------------------------------------------------------
//  关键改动：
//    + StaticClass() 用"函数内局部静态" 实现 UObject 类型元数据
//    + 构造时若未传 ClassPrivate，自动用 StaticClass() 兜底
//    + IsA() 委托给 UClass::IsChildOf()
//    + DumpObject 现在能打印真正的类名了
// ============================================================================

#include "UObject.h"
#include "UClass.h"   // 这一步真正用到 UClass 了，必须 include

#include <iostream>

// ----------------------------------------------------------------------------
// UObject::StaticClass()
//   这是整套反射系统的"奇点"：
//   - 首次调用时构造一个 UClass，描述 "UObject 类型本身"
//   - 由于是函数内 static，C++11 起线程安全
//   - SuperClass 传 nullptr，因为 UObject 是继承链顶
// ----------------------------------------------------------------------------
UClass* UObject::StaticClass()
{
    static UClass Instance("Object", /*SuperClass=*/nullptr);
    return &Instance;
}

// ----------------------------------------------------------------------------
// 全局自增 ID（同 Step 1）
// ----------------------------------------------------------------------------
int32_t UObject::AllocateInternalIndex()
{
    static int32_t GNextIndex = 0;
    return GNextIndex++;
}

// ----------------------------------------------------------------------------
// 构造
//   细节：InClass 没传时用 StaticClass() 兜底
//   —— 这意味着 "UObject Foo" 创建出来的对象 GetClass() 一定不是 nullptr
// ----------------------------------------------------------------------------
UObject::UObject(const std::string& InName, UClass* InClass)
    : InternalIndex(AllocateInternalIndex())
    , ClassPrivate(InClass ? InClass : StaticClass())
    , NamePrivate(InName)
{
    std::cout << "[UObject] +Construct  #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class=" << ClassPrivate->GetClassName()
              << std::endl;
}

// ----------------------------------------------------------------------------
// 析构
// ----------------------------------------------------------------------------
UObject::~UObject()
{
    std::cout << "[UObject] -Destruct   #" << InternalIndex
              << "  Name=" << NamePrivate
              << "  Class=" << (ClassPrivate ? ClassPrivate->GetClassName() : "<null>")
              << std::endl;
}

// ----------------------------------------------------------------------------
// IsA —— 运行期类型判断
//   语义：本对象是 SomeClass 或其派生吗？
// ----------------------------------------------------------------------------
bool UObject::IsA(const UClass* SomeClass) const
{
    if (!ClassPrivate || !SomeClass)
    {
        return false;
    }
    return ClassPrivate->IsChildOf(SomeClass);
}

// ----------------------------------------------------------------------------
// DumpObject —— 终于能打印真实类名了
// ----------------------------------------------------------------------------
void UObject::DumpObject() const
{
    std::cout << "[#" << InternalIndex << "] "
              << "Class=" << (ClassPrivate ? ClassPrivate->GetClassName() : "<null>")
              << "  Name=" << NamePrivate
              << std::endl;
}
