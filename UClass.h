#pragma once

// ============================================================================
//  MiniUObject - Step 5: UClass 类型元数据（加 CDO + ClassConstructor）
// ----------------------------------------------------------------------------
//  Step 2 引入：让"类"成为运行期可访问的对象 —— "类型即数据 (Type-as-Data)"
//  Step 4 加上：UClass 能保存自己有哪些字段（FProperty 列表）
//  Step 5 加上：每个 UClass 拥有【一个 CDO】(ClassDefaultObject) —— 这是
//               反射系统给"字段默认值"找到的统一存放处。
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Class.h
//      typedef void (*ClassConstructorType)(const FObjectInitializer&);  (Class.h:2992)
//      ClassConstructorType ClassConstructor;                             (Class.h:2996)
//      TObjectPtr<UObject>  ClassDefaultObject;                           (Class.h:3103)
//      UObject* GetDefaultObject(bool bCreateIfNeeded = true) const;      (Class.h:3509)
//      virtual UObject* CreateDefaultObject();                            (Class.h:3881)
//
//  当前 UClass 关心 6 件事（Step 5 新增第 5、6 项）：
//      1) 类名             —— ClassName
//      2) 父类指针         —— SuperClass
//      3) 类型判断 IsChildOf
//      4) 属性列表         —— Properties（Step 4）
//      5) ClassConstructor —— 函数指针，调它能"为这个 C++ 类造一个实例" (Step 5)
//      6) ClassDefaultObject —— 类的"模板对象"，懒构造、全程序唯一 (Step 5)
//
//  ============================================================================
//  ✦ 什么是 CDO？为什么要这玩意？
//
//  CDO = Class Default Object：每个 UClass 在第一次被使用时构造一个【单例对象】，
//        作为该类所有未来实例的【字段默认值的载体】。
//
//        AMyCharacter::StaticClass()->GetDefaultObject()  ← 返回的就是 CDO
//        类型：AMyCharacter*    名字："Default__MyCharacter"    Flags: RF_ClassDefaultObject
//
//  现象：
//        CDO 上的字段默认值 (Health=100, Speed=5.5f, ...) 来自 C++ ctor 写的 init list；
//        每次 NewObject<AMyCharacter> 都会走"拿到 CDO → 沿 FProperty 链拷一份"。
//        所以："改 CDO 上的某个字段 → 之后 NewObject 出来的实例自带新默认值"。
//
//  为什么不直接让"每次 NewObject 时再跑一遍 C++ 默认 ctor"？
//        因为 UE 还要支持：
//          - 蓝图改默认值（Blueprint Class）—— 蓝图编辑器修改的就是 CDO 的字段
//          - 数据资产 (DataAsset) —— 在 Editor 里改字段，本质就是 CDO 状态
//          - Delta Serialization —— 序列化时只存"和 CDO 不一样的字段"
//          - PIE 还原默认值 —— 把对象重置回"和 CDO 一致"
//        这些都需要一个【运行期可读可写的"默认值容器"】，C++ 的硬编码 ctor
//        不够用。所以 UE 把"默认值"从 C++ 构造函数搬到了 CDO 这个对象上。
//
//  CDO 与 GUObjectArray：
//        CDO 也是一个普通 UObject 实例，也走 GUObjectArray 登记，也能被 IsA / Cast
//        识别。但带 RF_ClassDefaultObject 标志，让 GC / Serialize 等子系统能特殊
//        对待（GC 把它当根，Delta Serialize 拿它做对比基准）。
//
//  CDO 与继承：
//        每个具体类各有自己的 CDO（AActor 的 CDO ≠ AMyCharacter 的 CDO）。
//        子 CDO 的字段默认值靠【C++ 构造函数链】自然继承 —— 在 CreateDefaultObject 里：
//          ① 先递归确保父类 CDO 已构造（目的是让构造顺序可见：父 CDO 先于子 CDO）；
//          ② 子 CDO 用 ClassConstructor（= new 子类）构造，C++ 先跑父 ctor 再跑子 ctor，
//             继承字段自动拿到父类默认值，子类还能在自己 ctor 里覆盖它们。
//        注意：我们【不】在子 CDO 构造完后再从父 CDO 拷字段——那样会把子类 ctor 的
//        覆盖冲掉，且在纯 C++ ctor 模型下纯属多余（详见 UClass.cpp 第 4 步注释）。
// ============================================================================

#include "UObject.h"   // Step 6 进阶：UClass 现在继承自 UObject，必须看到完整定义

#include <string>
#include <vector>
#include <cstdint>

class FProperty;   // Step 4：前置声明，避免循环 include
class UFunction;   // Step 8：前置声明

// ============================================================================
//  UClass —— "类的描述对象"（类型即数据）
// ----------------------------------------------------------------------------
//  ⚠️ 把两件事彻底分开，否则永远绕不出来：
//
//    (a) 这里写的 `class UClass { ... }` 是【一个 C++ 类型】。
//        整个程序里只有这一个 UClass 类型 —— 它本身就是一段 C++ 代码而已。
//
//    (b) 当 AActor::StaticClass() / APawn::StaticClass() 被调用时，
//        每个用户类都会在自己的函数内通过 `static UClass Instance(...)`
//        构造出【一个 UClass 实例】 —— 每个用户类各拥有【一个】这种实例，
//        全程序唯一、地址永不变。
//
//    简言之：
//        UClass（类型，1 个） → 用 C++ 写出来的"类型描述容器"
//        UClass 实例（很多个） → 每个用户类对应 1 个，用来代表"这个用户类"
//
//  类比：
//        Java：    `Class<?>`（类型）  ↔  `MyService.class`（实例，每个类 1 个）
//        Python：  `type`（类型）      ↔  `type(my_obj)` 返回的对象（每个类 1 个）
//        C# / Go： `Type`              ↔  `typeof(MyClass) / reflect.TypeOf(...)`
//        UE：      `UClass`            ↔  `UMyActor::StaticClass()` 返回的指针
//
//  → 反射系统的"身份机制"全部建立在【UClass 实例的指针地址】上：
//        IsA / IsChildOf / Cast 都是【指针比较】，不比较 ClassName 字符串。
//        ClassName 只是给人看的标签。
//
//  → 想看清"为什么每个用户类对应一个【独立】的 UClass 实例"，
//    去看 UObject.cpp::StaticClass() 的注释（讲 magic static slot 机制）
//    和 main.cpp 中的 ASCII 内存图（直观看到 slot_O / slot_A / slot_P 三块独立内存）。
// ============================================================================
// ============================================================================
//  ✦ UClass : UObject —— Step 6 进阶
// ----------------------------------------------------------------------------
//  UE 真版结构：UClass : UStruct : UField : UObject
//  我们简化为：  UClass : UObject（跳过 UStruct / UField 两层中间）
//
//  让 UClass 成为 UObject 的关键收益：
//    1) UClass 实例统一进入 GUObjectArray，有 InternalIndex；DumpAllObjects
//       能看到反射元数据本身也是被管理的对象
//    2) GetClass() 在任何对象上都有意义 —— 包括 UClass 自己
//         AMyCharacter::StaticClass()->GetClass() == UClass::StaticClass()
//         UClass::StaticClass()->GetClass()       == UClass::StaticClass()  (自引用！)
//    3) 反射 / GC / 序列化 一视同仁地处理"普通对象"和"类型对象"
//
//  ─── bootstrap 鸡生蛋问题 ───
//
//  UClass : UObject 后，构造一个 UClass 要先调 UObject 基类 ctor，
//  而 UObject ctor 通常需要 ClassPrivate。可 UClass 的 ClassPrivate 是…
//  UClass::StaticClass()！而 UClass::StaticClass() 也是一个 UClass 实例…
//
//      想造 UObject 的 UClass  → 需要 UClass::StaticClass() 已就位
//      想造 UClass 的 UClass   → 需要 UObject::StaticClass() 已就位
//
//  解法（与 UE 真版一致的思路）：
//      [1] UObject ctor 不再"找不到 InClass 就 fallback 到 StaticClass()"
//          —— 改为允许 InClass=nullptr，存什么是什么。
//      [2] 用一个 FReflectionBootstrap 结构【一次性原子构造】两个 UClass：
//          UObject 的 UClass 和 UClass 的 UClass。
//      [3] 两个 UClass 都构造完毕后，统一【回填】：
//             ObjectClass.ClassPrivate     = &ClassOfClasses
//             ClassOfClasses.ClassPrivate  = &ClassOfClasses    ← 自引用！
//             ClassOfClasses.SuperClass    = &ObjectClass
//      [4] 在 bootstrap 完成前被构造的其他 UClass（如 AActor::StaticClass()
//          先于 UClass::StaticClass() 被触发的情况）进入 PendingClassFixups
//          列表，bootstrap 完成那一刻一并回填。
//      [5] UClass 实例默认 SetFlags(RF_RootSet)，让 GC 永远不要 delete 它们
//          —— 它们活在 .data 段（静态存储），delete 会 UB。
//
//  ↑ 这就是 UE Z_Construct_UClass_UObject / Z_Construct_UClass_UClass 的
//    极简等价物。
// ============================================================================
class COREUOBJECT_API UClass : public UObject
{
public:
    // ------------------------------------------------------------------
    // StaticClass（Step 6 进阶）—— UClass 自己的反射元入口
    //
    //   返回"代表 UClass 类型的那个 UClass 实例"（class-of-classes）。
    //   返回值的 GetClass() 是它自己——自引用！
    //
    //   ★ 必须显式声明：UClass 继承 UObject，会"继承"到 UObject::StaticClass()
    //     这个 static 函数；但我们要让 UClass::StaticClass() 返回的是 UClass 的
    //     UClass 而不是 UObject 的 UClass，所以在派生类里【同名遮蔽】掉。
    // ------------------------------------------------------------------
    static UClass* StaticClass();

    // ------------------------------------------------------------------
    // ClassConstructorType（Step 5 新增）—— "怎么造一个 T 实例"的函数指针
    //
    //   语义：UClass 不知道 T 是什么具体类型（编译期信息已被擦除），
    //         但只要某人传给它一个能"造一个 T 出来"的小函数，UClass 就能
    //         在 CreateDefaultObject 里用它生出 CDO。
    //
    //   对应 UE：Class.h:2992
    //       typedef void (*ClassConstructorType)(const FObjectInitializer&);
    //   UE 真版传 FObjectInitializer 进来，里面装着 (Class, Outer, Name, Flags) 四件套；
    //   我们极简版直接传四件套。语义完全等同。
    //
    //   每个用户类的 StaticClass() 都要把这个函数指针传进来。我们用一个
    //   小工具 UClass::AddCDOConstructor<T>() 帮用户填，避免每个用户类自己写
    //   "static UObject* MyCtor(...) { return new T(...); }"。
    // ------------------------------------------------------------------
    using ClassConstructorType = UObject* (*)(UClass* InClass,
                                              const std::string& InName,
                                              EObjectFlags InFlags);

    // ------------------------------------------------------------------
    // 构造：每个类的 StaticClass() 在第一次调用时构造一个 UClass
    //   - InClassName       : 类名字符串
    //   - InSuperClass      : 父类的 UClass*（顶层 UObject 传 nullptr）
    //   - InClassConstructor: Step 5 新增，用来造 CDO 的小工厂函数指针
    // ------------------------------------------------------------------
    UClass(const std::string& InClassName,
           UClass*            InSuperClass,
           ClassConstructorType InClassConstructor = nullptr);

    // ------------------------------------------------------------------
    // 析构：把这个 UClass 拥有的 FProperty* 全部 delete
    //   ⚠️ 因为 UClass 实例几乎都活在 magic static 里（StaticClass()），
    //      析构会发生在程序退出阶段，可能晚于 GUObjectArray 等其它静态对象。
    //      Step 4 这里只关心"内存不泄漏"，不假设析构顺序。
    //   ⚠️ Step 5 注意：CDO 是普通的 UObject* 由 new 创建。我们把 delete CDO
    //      的责任放在 UClass 析构里，这样不管程序怎么退，每个类的 CDO 都会
    //      被回收。真实 UE 是交给 GC 处理的（CDO 是 RootSet 的一部分）。
    // ------------------------------------------------------------------
    ~UClass();

    // UClass 拥有 FProperty*，必须禁用拷贝避免双重 delete
    UClass(const UClass&) = delete;
    UClass& operator=(const UClass&) = delete;

    // ------------------------------------------------------------------
    // 元信息访问器
    // ------------------------------------------------------------------
    const std::string& GetClassName()  const { return ClassName; }
    UClass*            GetSuperClass() const { return SuperClass; }

    // ------------------------------------------------------------------
    // IsChildOf —— 沿 SuperClass 链向上比对
    //   APawn::StaticClass()->IsChildOf(UObject::StaticClass()) == true
    //   UObject::StaticClass()->IsChildOf(APawn::StaticClass()) == false
    //
    //   这是 UE 里 IsA / Cast / GC reachability 的基石。
    // ------------------------------------------------------------------
    bool IsChildOf(const UClass* Other) const;

    // 调试：打印继承链 "Pawn <- Actor <- Object"
    void DumpInheritance() const;

    // ------------------------------------------------------------------
    // Step 4: 属性元数据
    //
    //   设计要点：
    //     - AddProperty 取得 FProperty 的所有权，UClass 析构时统一 delete
    //     - GetProperties 只返回【这个类自己声明】的属性。父类的属性
    //       要遍历的话，从 SuperClass 链一路向上自己处理
    //       （UObject::DumpPropertiesRecursive 演示了这种递归遍历）
    //     - FindProperty 会自动沿 SuperClass 链向上找——这跟 UE 真实
    //       FindFieldChecked 的语义一致（"按名字找字段"应该看到完整继承）
    // ------------------------------------------------------------------
    void                              AddProperty(FProperty* Prop);
    FProperty*                        FindProperty(const std::string& InName) const;
    const std::vector<FProperty*>&    GetProperties() const { return Properties; }

    // ------------------------------------------------------------------
    // Step 8: 函数元数据
    //
    //   和属性列表完全对称：
    //     AddFunction     取得 UFunction* 所有权，UClass 析构时 delete
    //     FindFunction    沿 SuperClass 链向上查找（函数可被继承）
    //     GetFunctions    只返回本类自己声明的函数
    //
    //   对应 UE：UClass::FuncMap（TMap<FName, UFunction*>）
    //   真版用哈希表加速查找；我们用线性 vector 保持简单。
    // ------------------------------------------------------------------
    void                               AddFunction(UFunction* Func);
    UFunction*                         FindFunction(const std::string& InName) const;
    const std::vector<UFunction*>&     GetFunctions() const { return Functions; }

    // ------------------------------------------------------------------
    // Step 5: CDO API
    //
    //   GetDefaultObject(bCreateIfNeeded=true)
    //     - 懒构造入口：CDO 还没造就先造，造了直接返回。
    //     - 对应 UE：Class.h:3509
    //         UObject* GetDefaultObject(bool bCreateIfNeeded = true) const
    //         {
    //             if (ClassDefaultObject == nullptr && bCreateIfNeeded)
    //                 InternalCreateDefaultObjectWrapper();
    //             return ClassDefaultObject;
    //         }
    //
    //   CreateDefaultObject()
    //     - 真正干活：递归造好父类 CDO → 调 ClassConstructor 造自己 → 把
    //       父 CDO 的字段值"沿继承链拷一份"过来 → 调 PostInitProperties。
    //     - 对应 UE：Class.cpp:4951 UObject* UClass::CreateDefaultObject()
    //
    //   注意：UE 真版 CreateDefaultObject 是 virtual（Class.h:3881），
    //         给 UBlueprintGeneratedClass 等子类 override（蓝图 CDO 走稍不同
    //         的路径）。我们没有蓝图类，直接 non-virtual 即可。
    //
    //   返回的 CDO 指针所有权仍归 UClass —— 调用方只读引用，绝不 delete。
    // ------------------------------------------------------------------
    UObject* GetDefaultObject(bool bCreateIfNeeded = true);
    UObject* CreateDefaultObject();

    // ------------------------------------------------------------------
    // Step 6 进阶：GC 引用追踪 —— UClass 显式告诉 GC 它指向哪些 UObject
    //   - SuperClass         （也是个 UClass 实例）
    //   - ClassDefaultObject （CDO，自身已是 RF_ClassDefaultObject 根，
    //                         但走一遍 collector 让引用图更完整）
    // 对应 UE 真版：UClass::AddReferencedObjects（Class.cpp）
    // ------------------------------------------------------------------
    virtual void AddReferencedObjects(class FReferenceCollector& Collector) override;

    // ------------------------------------------------------------------
    // SetClassConstructor —— 给已构造的 UClass 补登记 ClassConstructor
    //
    //   只在 main.cpp 演示场景里偶尔用到（如果用户类 StaticClass() 写晚了
    //   ClassConstructor）。一般情况下应该在 UClass 构造时一次性传入，
    //   就不会用到这个。
    // ------------------------------------------------------------------
    void SetClassConstructor(ClassConstructorType InCtor) { ClassConstructor = InCtor; }
    ClassConstructorType GetClassConstructor() const { return ClassConstructor; }

    // ------------------------------------------------------------------
    // Step 6 进阶：Bootstrap 通道
    //
    //   UObject::StaticClass() 不再用自己的 magic static —— 改为委托给
    //   GetBootstrapObjectClass()，从而和 UClass::StaticClass() 共享同一
    //   个 FReflectionBootstrap 结构里的两个 UClass 成员。
    //   这是消除"UObject / UClass 谁先 StaticClass"竞争的根本手段。
    // ------------------------------------------------------------------
    static UClass* GetBootstrapObjectClass();

    // ------------------------------------------------------------------
    // BootstrapWire（Step 6 进阶）—— 仅供 FReflectionBootstrap 调用的接线函数
    //
    //   设为 UClass 的 static 成员，让它在不引入额外 friend 关系的前提下
    //   能直接访问 protected 的 ClassPrivate（从 UObject 继承）和 private 的
    //   SuperClass（UClass 自己的成员）。
    // ------------------------------------------------------------------
    static void BootstrapWire(UClass* ObjClass, UClass* ClassOfClassesPtr);

private:
    std::string             ClassName;
    UClass*                 SuperClass;   // nullptr 表示顶层（UObject 自己）
    std::vector<FProperty*> Properties;   // Step 4 新增；UClass 拥有这些指针
    std::vector<UFunction*> Functions;    // Step 8 新增；UClass 拥有这些指针

    // Step 5 新增：CDO + ClassConstructor
    UObject*                ClassDefaultObject = nullptr;   // 懒构造，第一次 GetDefaultObject 时填
    ClassConstructorType    ClassConstructor   = nullptr;   // 由用户类的 StaticClass() 注入
};

// ============================================================================
//  Step 5: 用户侧便利模板 —— 一行注册 ClassConstructor
// ----------------------------------------------------------------------------
//  用法：
//      static UClass Instance("MyChar", AActor::StaticClass(),
//                             &MakeDefaultClassConstructor<AMyCharacter>);
//
//  替代以前每个类都要手写：
//      static UObject* MyCharCtor(UClass* C, const std::string& N, EObjectFlags F) {
//          return new AMyCharacter(N, C, F);
//      }
//
//  对应 UE 真版的 InternalConstructor<TClass> —— ObjectMacros.h 里有同名模板，
//  UE 自动生成的反射代码每个类都用它。
// ============================================================================
template <typename T>
UObject* MakeDefaultClassConstructor(UClass* InClass,
                                     const std::string& InName,
                                     EObjectFlags InFlags)
{
    // CDO 路径：调 T 的 (Name, Class, Flags) 构造函数
    return new T(InName, InClass, InFlags);
}
