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
#include "FProperty.h"

#include <iostream>

// ----------------------------------------------------------------------------
// UObject::StaticClass()
//   函数内 static —— 反射系统的"奇点"
// ----------------------------------------------------------------------------
//
//  ★ 这一行 `static UClass Instance("Object", nullptr);` 是整个反射系统能跑起来
//    的根。它用 C++ 一个看似不起眼的语法（函数内 static 局部变量，俗称 "magic
//    static"）一举解决了 3 个棘手问题：
//
//    [1] Lazy 创建 —— 第一次调用 StaticClass() 才构造 UClass，没用过的类零开销。
//    [2] 全程序唯一 —— 编译器在 .data 段为这一行分配【一块固定地址的 UClass 内存】
//                     （我们叫它 "slot"），这块内存的地址在编译期就钉死了。
//    [3] 线程安全 + 终生只构造一次 —— C++11 标准 [stmt.dcl]/4 明确规定：
//                     函数内 static 变量的初始化由编译器插入"初始化保护代码"，
//                     第一个执行到这一行的线程负责构造，其余线程阻塞等待。
//
//  ★ 反直觉重点："多次调用 StaticClass()" 不会"多次构造 UClass"！
//
//      第 1 次调 UObject::StaticClass():
//          if (!already_inited) {
//              在 slot_O 这个固定地址上构造 UClass("Object", nullptr);  // ← 唯一一次
//              already_inited = true;
//          }
//          return &slot_O;
//
//      第 2、3、N 次调 UObject::StaticClass():
//          if (false) { ... }                 // ← 整段被跳过
//          return &slot_O;                    // ← 永远是同一个地址
//
//      用 out.txt 验证：整个程序 `[UClass] +Register Class=Object` 这一行
//      只出现 1 次，但实际上 UObject::StaticClass() 被构造函数多次调用过。
//
//  ★ 各派生类的 StaticClass 函数为什么互不冲突？
//
//      AActor::StaticClass / APawn::StaticClass / UObject::StaticClass
//      是【三个不同的函数】，编译器为它们各自生成独立的代码、各自的 static
//      变量在 .data 段拥有【各自独立的内存槽】（slot_O / slot_A / slot_P），
//      地址在编译期就互不相同。所以哪怕函数体写得一模一样，也指向不同 UClass。
//      这就是"靠地址区分类身份"的真正机制。详见 main.cpp 中的 ASCII 内存图。
//
//  ★ 递归触发链 —— 反射系统启动期是这样"自展开"的：
//
//      调 AActor::StaticClass()
//          → 进入 AActor 的 static UClass Instance("Actor", UObject::StaticClass())
//          → 求 UObject::StaticClass() 的值
//              → 触发 UObject 的 magic static 第一次执行
//              → slot_O 上构造 UClass("Object", nullptr)  ← 打印 +Register Object
//              → 返回 &slot_O
//          → 用 &slot_O 作为 SuperClass 参数
//          → slot_A 上构造 UClass("Actor", &slot_O)       ← 打印 +Register Actor
//          → 返回 &slot_A
//
//      整套链条不需要任何"启动器函数"或"全局注册表"——magic static 自己就是。
//
//  ★ 为什么不直接 `new UClass("Object", nullptr)`？
//
//      因为 new 出来的指针：
//        - 每次 new 地址都不同 → 不满足"全程序唯一"
//        - 必须找时机 delete    → 引出生命周期问题
//        - 谁来调 new、何时调   → 引出启动顺序问题
//      magic static 一行把这三件事全规避了。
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
// DumpObject —— Step 4 起改为【反射驱动】
//
//   对比 Step 1–3 的版本：
//
//       // 老版本 —— 一段代码只能打印 UObject 自己定义的字段
//       std::cout << "[#" << InternalIndex << "] "
//                 << "Class=" << ClassPrivate->GetClassName()
//                 << "  Name=" << NamePrivate << std::endl;
//
//   新版本除了头部那行身份信息，会沿 UClass 继承链把每一层声明的 FProperty
//   都打印出来 —— 这段代码不知道 AMyCharacter / APawn / 任何具体派生类，
//   但它能把它们的所有字段值都打出来。这就是反射"驱动行为"的最简形态：
//
//       同一段代码（DumpObject）→ 处理任意 UObject 派生类的任意字段
//
//   后续 Step 用同样的模式：
//       Step 5 CDO    : 遍历 FProperty 把字段拷成默认值
//       Step 6 GC     : 遍历 FObjectProperty 找出引用，标记可达
//       Step 7 序列化 : 遍历 FProperty 把每个字段的字节写到 FArchive
// ----------------------------------------------------------------------------
void UObject::DumpObject() const
{
    std::cout << "[#" << InternalIndex << "] "
              << (ClassPrivate ? ClassPrivate->GetClassName() : std::string("<null>"))
              << " '" << NamePrivate << "'"
              << std::endl;

    DumpPropertiesRecursive(ClassPrivate);
}

// ----------------------------------------------------------------------------
// DumpPropertiesRecursive —— 从根类往下打印 FProperty
//
//   策略：先递归到祖先（UObject），再打印当前层的字段。这样输出顺序是
//          UObject 的字段（如果有）
//          ↳ AActor 的字段（如果有）
//          ↳ AMyCharacter 的字段
//        符合人类"先看到继承下来的，再看到子类追加的"阅读直觉。
//
//   注意：这一层没有缩进区分继承层级。原因是 UObject 反射主要给程序看，
//        显示层级反而干扰。如果想看属于哪一层，可以用 GetClass()->GetProperties()
//        各自调用。
// ----------------------------------------------------------------------------
void UObject::DumpPropertiesRecursive(const UClass* Cls) const
{
    if (!Cls)
    {
        return;
    }

    // 先打父类的字段
    DumpPropertiesRecursive(Cls->GetSuperClass());

    // 再打自己声明的
    for (FProperty* P : Cls->GetProperties())
    {
        if (!P) continue;
        std::cout << "    " << P->GetName()
                  << " : " << P->GetPropertyTypeName()
                  << " = " << P->GetValueAsString(this)
                  << std::endl;
    }
}
