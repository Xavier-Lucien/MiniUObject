#pragma once

// ============================================================================
//  MiniUObject - 进阶: TObjectPtr<T> 模板类
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Public/UObject/ObjectPtr.h
//      template <typename T> struct TObjectPtr { ... }
//
//  ✦ TObjectPtr<T> 是什么 / 为什么要它？
//
//      UE 5 起把 UPROPERTY 上的裸 UObject 指针逐步替换为 TObjectPtr<T>。
//      它对外【看起来像一个 T*】，但是：
//
//        1) 类型安全：TObjectPtr<AMyCharacter> 不接受 AActor* 这种父类指针，
//                     编译期就拒绝错位赋值。
//
//        2) 反射 / GC 友好：未来若要做"延迟加载（Lazy Load）"、Editor 调试
//                          追踪、引用统计 —— 在 TObjectPtr 上加钩子就够了，
//                          不用动业务代码。UE 真版用这个支持 Cooked Editor。
//
//        3) 零运行期开销：sizeof(TObjectPtr<T>) == sizeof(T*)，
//                       Release 编译完和裸指针一模一样。
//
//        4) 反射兼容：因为唯一成员就是 T*，反射系统 reinterpret_cast<UObject**>
//                    在偏移上取值仍然成立 —— 我们的 FObjectProperty 不用改。
//
//  ============================================================================
//  ✦ 模板类速成（针对没接触过 templates 的读者，把核心概念全讲清楚）
//
//  ────────────────────────────────────────────────────────────────
//   概念 1： 模板 ≠ 类，它是"代码生成器"
//  ────────────────────────────────────────────────────────────────
//
//      template <typename T> class TObjectPtr { T* Ptr; };
//
//      ↑ 这一段代码本身【不会生成任何机器码】。它是一个"图纸"。
//      只有当你写 `TObjectPtr<AActor>` 的时候，编译器才会用 AActor 替换 T，
//      "复印"出一份具体的类：
//
//          编译器内部等价于看到：
//              class TObjectPtr_AActor   { AActor*   Ptr; ... };
//
//      你写 `TObjectPtr<UObject>`，又会再复印一份：
//              class TObjectPtr_UObject  { UObject*  Ptr; ... };
//
//      这两个类是【完全独立】的类型。它们的成员函数也是各自独立编译出来的。
//      这个过程叫【模板实例化 (instantiation)】。
//
//  ────────────────────────────────────────────────────────────────
//   概念 2： typename T 是什么？
//  ────────────────────────────────────────────────────────────────
//
//      template <typename T>            ← 声明一个类型参数 T
//      template <class    T>            ← 完全等价的另一种写法（历史遗留）
//      template <typename T, int N>     ← 也可以是非类型参数（值）
//
//      T 是【占位符】，调用方填什么类型进来，编译器就把所有 T 替换成那个类型。
//
//  ────────────────────────────────────────────────────────────────
//   概念 3： TObjectPtr<A> 和 TObjectPtr<B> 是【两个完全不同的类型】
//  ────────────────────────────────────────────────────────────────
//
//      TObjectPtr<AActor>       ≠   TObjectPtr<AMyCharacter>
//      // 即使 AMyCharacter : AActor，这两个 TObjectPtr 实例化也不会自动转换
//
//      ↑ 这是模板【看起来反直觉但极其重要】的性质。
//      为了让"派生类指针能装进父类的 TObjectPtr"，我们要【显式写】一个
//      "模板转换构造函数"（见下面的 template <typename U> TObjectPtr 那条）。
//
//  ────────────────────────────────────────────────────────────────
//   概念 4： static_assert 编译期检查
//  ────────────────────────────────────────────────────────────────
//
//      static_assert(std::is_base_of<UObject, T>::value, "msg");
//
//      ↑ 这一行在【模板被实例化时】检查 T 是否继承自 UObject。
//      如果有人写 TObjectPtr<int>，编译器立刻报错（带 "msg"）。
//      这就是"在编译期防御错误用法"的标准手法。
//
//  ────────────────────────────────────────────────────────────────
//   概念 5： SFINAE / std::enable_if（"条件性启用"模板）
//  ────────────────────────────────────────────────────────────────
//
//      SFINAE = "Substitution Failure Is Not An Error"
//
//      简单说：当编译器尝试用 U 替换模板里的占位符，如果替换出来的代码
//      "不合法"（比如 std::is_convertible<U*, T*>::value == false），
//      编译器不会立刻报错，而是【安静地把这个模板候选项剔除】。
//
//      下面我们用它实现"只允许派生类→基类的转换"：
//          - TObjectPtr<UObject>(TObjectPtr<AMyCharacter>{...})  ✓ 合法
//          - TObjectPtr<AMyCharacter>(TObjectPtr<UObject>{...})  ✗ 编译期被剔除
//
//  ────────────────────────────────────────────────────────────────
//   概念 6： 友元模板 friend
//  ────────────────────────────────────────────────────────────────
//
//      因为 TObjectPtr<U> 和 TObjectPtr<T> 是【两个独立的类】，
//      默认情况下它们之间不能访问对方的私有成员。
//      "模板转换构造函数"要读 Other.Ptr，所以要写：
//          template <typename U> friend class TObjectPtr;
//      意思："TObjectPtr<任意 U> 都是我的友元"。
//
//  ============================================================================
//  ✦ 内存布局保证
//
//      class TObjectPtr<T> 里只有【一个】成员变量 T* Ptr，没有虚函数、没有
//      其它 padding 源。所以：
//
//          sizeof(TObjectPtr<T>) == sizeof(T*)         （指针大小）
//          alignof(TObjectPtr<T>) == alignof(T*)        （指针对齐）
//
//      这意味着 offsetof(MyClass, MyPtrField) 拿到的字节地址上，
//      正好就是一个 T* —— 反射系统 reinterpret_cast<UObject**> 取值仍然成立。
//      （UE 真版同样依赖这个不变量。）
// ============================================================================

#include "UObject.h"

#include <type_traits>
#include <cstddef>

// ----------------------------------------------------------------------------
// TObjectPtr<T>
// ----------------------------------------------------------------------------
template <typename T>
class TObjectPtr
{
    // ------------------------------------------------------------------
    // ★ 模板核心 [概念 4]: 编译期类型约束（"延迟实例化"陷阱）
    //
    //   想象的简单写法（错误！）：
    //       static_assert(std::is_base_of<UObject, T>::value, "...");
    //   ↑ 写在类作用域里：类模板被实例化的同时这一行就被求值。
    //
    //   ✗ 致命问题：当我们在 AMyCharacter 类【定义内部】写
    //         TObjectPtr<AMyCharacter> Target = nullptr;
    //     这一刻 AMyCharacter 还是【未完成 (incomplete) 类型】——
    //     我们正处在它自己的 `{ ... }` 里！
    //     而 std::is_base_of<Base, Derived> 标准要求 Derived 是完整类型。
    //     → 编译器拒绝："invalid use of incomplete type 'AMyCharacter'"
    //
    //   ✓ 正确做法：把 static_assert 搬到【成员函数体内】。
    //     C++ 规则：类模板被实例化时，只会展开成员的【声明】+ 类作用域语句；
    //               成员函数的【函数体】要等到那个函数被【调用】时才展开。
    //
    //     时序对照：
    //       1. AMyCharacter 类定义里出现 TObjectPtr<AMyCharacter> Target;
    //            → 编译器实例化 TObjectPtr<AMyCharacter> 的类布局
    //            → CheckType 的函数体此刻【尚未】展开 ✓
    //       2. main() 里 NewObject<AMyCharacter> 触发 AMyCharacter 构造函数
    //            → Target 的默认初始化器 `= nullptr` 调用 TObjectPtr(nullptr_t)
    //            → ctor 的函数体此刻才展开 → CheckType() 被调用 → 函数体展开
    //            → static_assert 在此时求值
    //            → 此时 AMyCharacter 已完整，is_base_of 工作正常 ✓
    //
    //   这是模板里【非常常见的"延迟实例化"模式 (deferred instantiation)】。
    //   工业级模板库（UE 自己、Boost、STL）随处可见类似的"把检查放进函数体"。
    // ------------------------------------------------------------------
    static void CheckType()
    {
        static_assert(std::is_base_of<UObject, T>::value,
                      "TObjectPtr<T>: T must derive from UObject");
    }

public:
    // ==================================================================
    // 构造函数族 —— 每个 ctor 都调一次 CheckType()，把检查"激活"
    // ==================================================================

    // 默认 = nullptr
    TObjectPtr() : Ptr(nullptr) { CheckType(); }

    // 用 nullptr 显式构造 / 赋值
    TObjectPtr(std::nullptr_t) : Ptr(nullptr) { CheckType(); }

    // 从裸指针构造（最常用）
    TObjectPtr(T* InPtr) : Ptr(InPtr) { CheckType(); }

    // ------------------------------------------------------------------
    // ★ 模板核心 [概念 3 + 5]: "派生类指针装进父类 TObjectPtr"
    //
    //   这是一个【模板成员函数】—— 类本身已经被参数化为 T，这里又引入
    //   第二个类型参数 U（嵌套模板）。
    //
    //   行为示例：
    //       AMyCharacter*           hero = NewObject<AMyCharacter>("Hero");
    //       TObjectPtr<AMyCharacter> p1 = hero;     // OK，普通构造
    //       TObjectPtr<UObject>      p2 = p1;       // OK，走这个模板转换 ctor
    //       TObjectPtr<AMyCharacter> p3 = p2;       // ✗ 编译期被剔除
    //                                               //   （UObject* 不能隐式转 AMyCharacter*）
    //
    //   实现要点：
    //     std::enable_if<cond>::type
    //       - cond=true  → ::type == void，整个 ctor 签名合法，参与重载决议
    //       - cond=false → ::type 不存在，编译器"找不到"::type，SFINAE 剔除这个 ctor
    //                      （而不是报错）
    //
    //     这就是 SFINAE：用"替换失败"作为"剔除候选"的开关。
    // ------------------------------------------------------------------
    template <typename U,
              typename = typename std::enable_if<
                  std::is_convertible<U*, T*>::value>::type>
    TObjectPtr(const TObjectPtr<U>& Other) : Ptr(Other.Get()) { CheckType(); }

    // ==================================================================
    // 赋值
    // ==================================================================
    TObjectPtr& operator=(T* InPtr)        { Ptr = InPtr;   return *this; }
    TObjectPtr& operator=(std::nullptr_t)  { Ptr = nullptr; return *this; }

    // ==================================================================
    // 像指针一样用（运算符重载）
    // ==================================================================
    T*  Get()        const { return Ptr; }
    T*  operator->() const { return Ptr; }      // hero->Health
    T&  operator*()  const { return *Ptr; }     // (*hero).Health

    // 隐式转 T* —— 让 if (target) / 把 TObjectPtr 当 T* 传函数 都自然
    operator T*() const { return Ptr; }

    // ==================================================================
    // 比较
    // ==================================================================
    bool operator==(const TObjectPtr& Other) const { return Ptr == Other.Ptr; }
    bool operator!=(const TObjectPtr& Other) const { return Ptr != Other.Ptr; }
    bool operator==(T* Raw) const { return Ptr == Raw; }
    bool operator!=(T* Raw) const { return Ptr != Raw; }

private:
    // ★ 唯一的数据成员。布局保证 sizeof(TObjectPtr<T>) == sizeof(T*)。
    T* Ptr;

    // ★ 模板核心 [概念 6]: 友元模板
    //   让"另一个实例化" TObjectPtr<U> 能访问 TObjectPtr<T>::Ptr。
    //   上面的模板转换 ctor 里 `Other.Get()` 走 public 接口已经够了，
    //   这里保留 friend 声明是为了后续可能加私有"指针写入"路径时用得到。
    template <typename U> friend class TObjectPtr;
};
