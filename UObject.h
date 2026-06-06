#pragma once

// ============================================================================
//  MiniUObject - Step 2: UObject 升级
// ----------------------------------------------------------------------------
//  Step 2 的改动：
//    + 每个 UObject 派生类都提供 static UClass* StaticClass()
//    + UObject 自己也有一个 StaticClass()，作为继承链顶端
//    + 新增 IsA(UClass*) 用于运行期类型判断
//    + 默认构造时 ClassPrivate 自动指向自己的 StaticClass()
//
//  注意：StaticClass() 的实现采用 "函数内局部静态" 模式
//        —— 这是 C++ 标准保证的"线程安全 + 首次调用时初始化"，
//           能彻底躲开静态变量初始化顺序灾难。
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Object.h
// ============================================================================

#include <string>
#include <cstdint>

// 前置声明
class UClass;

class UObject
{
public:
    // ------------------------------------------------------------------
    // 静态类型元数据 —— UObject 自己的 UClass
    //   语义：返回一个全局唯一的、描述 UObject 这个类型本身的 UClass*
    //   实现：函数内 static —— 首次调用时构造，之后每次返回同一个指针
    // ------------------------------------------------------------------
    static UClass* StaticClass();

    // ------------------------------------------------------------------
    // 构造 / 析构
    //   InClass 默认 nullptr，构造体内部会用 StaticClass() 兜底
    //   —— 这样直接 new UObject("Foo") 也能正常拿到自己的类型
    // ------------------------------------------------------------------
    UObject(const std::string& InName = "None", UClass* InClass = nullptr);

    virtual ~UObject();

    UObject(const UObject&) = delete;
    UObject& operator=(const UObject&) = delete;

    // ------------------------------------------------------------------
    // 访问器
    // ------------------------------------------------------------------
    const std::string& GetName()     const { return NamePrivate; }
    UClass*            GetClass()    const { return ClassPrivate; }
    int32_t            GetUniqueID() const { return InternalIndex; }

    // ------------------------------------------------------------------
    // IsA —— 运行期类型判断
    //   等价于 GetClass()->IsChildOf(SomeClass)
    //   蓝图里的 "Cast To" 节点，本质就是这个调用。
    // ------------------------------------------------------------------
    bool IsA(const UClass* SomeClass) const;

    virtual void DumpObject() const;

protected:
    int32_t      InternalIndex;
    UClass*      ClassPrivate;
    std::string  NamePrivate;

private:
    static int32_t AllocateInternalIndex();
};
