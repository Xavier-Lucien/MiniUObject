#pragma once

// ============================================================================
//  MiniUObject - Step 3: UObject（接入 GUObjectArray）
// ----------------------------------------------------------------------------
//  Step 3 的改动：
//    + InternalIndex 改由 GUObjectArray 分配（构造时登记，析构时注销）
//    - 删除手写的 AllocateInternalIndex（被 GUObjectArray 取代）
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Object.h
// ============================================================================

#include <string>
#include <cstdint>

class UClass;

// ============================================================================
//  反射四件套全景图 —— 看代码前先把这四个名字的边界画清楚
// ----------------------------------------------------------------------------
//  名字              层次              是什么                                   一类有几个
//  ---------------   ---------------   ---------------------------------------  -------
//  C++ 关键字 class  语言层            声明一个 C++ 类型本身（编译期概念）        N/A
//  UClass（类型）    反射元数据类型层  我们自己写的一个 C++ 类，用来"描述别的类"  整个程序里只有 1 个 UClass 类型
//  UClass 实例      反射元数据实例层  每个用户类对应【一个】UClass 对象（slot）  每个用户类各有 1 个，全程序唯一
//  StaticClass()    反射入口函数层    每个用户类提供的"取我自己的 UClass"接口    每个用户类各有 1 个函数
//  ClassPrivate     运行期实例字段    UObject 的成员，存"我属于哪个 UClass 实例" 每个 UObject 实例各有 1 个
//
//  一句话锁死：
//      "C++ class AActor" 是【类型】；
//      "AActor::StaticClass()" 返回的 UClass* 是【那个类型对应的元数据实例】；
//      "obj->ClassPrivate" 是【某个具体对象指向那个元数据实例的指针】。
//
//  常见混淆点（也是初学最容易绕进去的地方）：
//    ✗ "为什么每个类都能更新 UClass？"   —— 没有"更新"，每个类只构造 1 次（magic static）。
//    ✗ "靠 ClassName 字符串区分类？"     —— 不靠。靠的是【UClass slot 的指针地址】。
//    ✗ "AActor::StaticClass / APawn::StaticClass 长得一样为啥返回不同？"
//                                        —— 因为是【两个不同函数】，各自的 static 槽位地址天然不同。
//
//  详细机制见 UObject.cpp::StaticClass() 和 main.cpp 中的 ASCII 内存图。
// ============================================================================
//
//  MiniUObject - Step 3: UObject（接入 GUObjectArray）
// ----------------------------------------------------------------------------
//  Step 3 的改动：
//    + InternalIndex 改由 GUObjectArray 分配（构造时登记，析构时注销）
//    - 删除手写的 AllocateInternalIndex（被 GUObjectArray 取代）
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Object.h
// ============================================================================

class UObject
{
public:
    // ------------------------------------------------------------------
    // StaticClass —— 反射入口（详见 UObject.cpp 同名函数的实现注释）
    //   返回值是【全程序唯一】的 UClass 实例指针。
    //   每个 UObject 派生类都要写一个自己的 StaticClass()，
    //   它们各自的函数体里都有一个 `static UClass Instance(...)` —— 那一行
    //   是反射系统的"奇点"：靠 C++ 的 magic static 一行同时满足
    //     【lazy 创建】+【全程序唯一】+【线程安全】 三件事。
    // ------------------------------------------------------------------
    static UClass* StaticClass();

    UObject(const std::string& InName = "None", UClass* InClass = nullptr);

    virtual ~UObject();

    UObject(const UObject&) = delete;
    UObject& operator=(const UObject&) = delete;

    const std::string& GetName()     const { return NamePrivate; }
    UClass*            GetClass()    const { return ClassPrivate; }
    int32_t            GetUniqueID() const { return InternalIndex; }

    bool IsA(const UClass* SomeClass) const;

    virtual void DumpObject() const;

private:
    // ------------------------------------------------------------------
    // DumpPropertiesRecursive —— 递归打印继承链上每一层声明的字段
    //   实现细节见 UObject.cpp。这里只是个内部 helper，不公开。
    //   设计上从根类（UObject）向下打印，让"祖先字段在前 / 子类追加字段在后"
    //   的人类阅读顺序成立。
    // ------------------------------------------------------------------
    void DumpPropertiesRecursive(const UClass* Cls) const;

protected:
    int32_t      InternalIndex;
    // ★ ClassPrivate：指向 T::StaticClass() 返回的那块全程序唯一的 UClass slot。
    //   关键性质：【指针相等 == 是同一个类】。所以 IsA / IsChildOf 全都是指针比较，
    //   不需要比较 ClassName 字符串。
    //   ⚠️ Step 3 的已知坑：基类构造函数里写 ClassPrivate 时，"this 当前的动态类型"
    //      还停留在基类那一层，所以派生类对象的 ClassPrivate 会被钉死成基类的 UClass。
    //      详见 README "已知差异" 第 2 行（计划在 Step 3 末尾或 NewObject 实装时修复）。
    UClass*      ClassPrivate;
    std::string  NamePrivate;
};
