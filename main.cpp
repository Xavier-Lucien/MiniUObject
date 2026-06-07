// ============================================================================
//  MiniUObject - Step 4: FProperty 属性反射 演示
// ----------------------------------------------------------------------------
//  这一步要观察的现象：
//
//      1) 用户类（AMyCharacter）在 StaticClass() 里通过 AddProperty 把
//         自己的字段【显式注册】到 UClass —— 反射元数据从此存在
//
//      2) UObject::DumpObject 不知道 AMyCharacter 这个类型，但能把它的
//         全部字段（Health / Speed / DisplayName / Target）打印出来
//         —— 这就是"反射驱动行为"的最简形态
//
//      3) FindProperty("Health") 能按名字找到字段，沿继承链向上查 ——
//         这是后续序列化、网络复制按字段名查找的基础
//
//      4) FObjectProperty 演示对象引用：把一个对象的 Target 指向另一个，
//         反射打印就能看见引用链 —— Step 6 GC 就靠这个发现可达对象
//
//  对比 Step 1–3：现在 UClass 不仅"知道自己叫什么、父类是谁"，还知道
//  "我有哪些字段、每个字段的类型和位置"，反射系统从骨架升级到能驱动行为。
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"
#include "UObjectGlobals.h"
#include "FProperty.h"

#include <iostream>
#include <cstddef>   // offsetof

// ----------------------------------------------------------------------------
// 关掉 -Winvalid-offsetof：UObject 派生类不是 standard-layout（继承自带虚函数
// 的 UObject），但所有主流编译器都正常实现 offsetof，UE 自己的反射也这么用。
// 详细说明见 FProperty.h 头注释最末段。
// ----------------------------------------------------------------------------
#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

// ============================================================================
//  手工定义派生类（同 Step 2/3，反射宏要等 Step 8 才上）
// ============================================================================
class AActor : public UObject
{
public:
    static UClass* StaticClass()
    {
        static UClass Instance("Actor", UObject::StaticClass());
        return &Instance;
    }
    AActor(const std::string& InName = "Actor")
        : UObject(InName, StaticClass())
    {}
};

// ============================================================================
//  AMyCharacter —— Step 4 主角，演示带 4 种字段的反射注册
//
//  关键：StaticClass() 第一次被调用时，magic static 构造完 UClass 之后，
//  紧跟一个 "static bool bInited = []{...}();" lambda —— 这一行也是 magic
//  static，全程序只跑一次，专门把字段元数据注册到 UClass 上。
//
//  这就是 UE 真实 Z_Construct_UClass_AMyCharacter() 的极简等价物：
//      - 第一次调 StaticClass() → 构造 UClass + 注册所有 FProperty
//      - 后续调 StaticClass()   → bInited 已是 true，整个 lambda 被跳过
// ============================================================================
class AMyCharacter : public AActor
{
public:
    // 普通的 C++ 字段 —— 值就存在这里，反射不改变内存布局
    int32_t     Health      = 100;
    float       Speed       = 5.5f;
    std::string DisplayName = "<unnamed>";
    UObject*    Target      = nullptr;

    static UClass* StaticClass()
    {
        static UClass Instance("MyCharacter", AActor::StaticClass());

        // 字段注册 —— 也是函数内 static，所以只跑一次
        // lambda 里的 [&] 是为了能引用上面的 Instance
        static bool bInited = [&]() -> bool
        {
            Instance.AddProperty(new FIntProperty   ("Health",
                offsetof(AMyCharacter, Health)));
            Instance.AddProperty(new FFloatProperty ("Speed",
                offsetof(AMyCharacter, Speed)));
            Instance.AddProperty(new FStrProperty   ("DisplayName",
                offsetof(AMyCharacter, DisplayName)));
            Instance.AddProperty(new FObjectProperty("Target",
                offsetof(AMyCharacter, Target)));
            return true;
        }();
        (void)bInited;   // 防止 -Wunused-variable

        return &Instance;
    }

    AMyCharacter(const std::string& InName = "MyChar")
        : AActor(InName)
    {
        // ⚠️ ClassPrivate 在 AActor 构造时已被钉死成 AActor 的 UClass
        //    —— 这是 README "已知差异 #2"，会在后续 Step 修复。
        //    Step 4 演示反射时手动纠正一下，让 GetClass() 能正确返回
        //    AMyCharacter::StaticClass()，否则 DumpObject 不会走到 MyChar
        //    自己的字段那一层。
        ClassPrivate = StaticClass();
    }
};

// ============================================================================
int main()
{
    std::cout << "===== Step 4: FProperty (reflection-driven dump) =====\n\n";

    // ------------------------------------------------------------------
    // Phase 1: 触发 UClass + FProperty 注册
    //   预期日志：
    //     [UClass]  +Register  Class=Object Super=<none>
    //     [UClass]  +Register  Class=Actor  Super=Object
    //     [UClass]  +Register  Class=MyCharacter Super=Actor
    //     [UClass]  +Prop      MyCharacter::Health      : int     @offset=...
    //     [UClass]  +Prop      MyCharacter::Speed       : float   @offset=...
    //     [UClass]  +Prop      MyCharacter::DisplayName : string  @offset=...
    //     [UClass]  +Prop      MyCharacter::Target      : Object* @offset=...
    // ------------------------------------------------------------------
    std::cout << "-- Phase 1: trigger UClass + FProperty registration --\n";
    UClass* MyClass = AMyCharacter::StaticClass();

    std::cout << "MyCharacter has " << MyClass->GetProperties().size()
              << " own-declared properties.\n";
    MyClass->DumpInheritance();

    // ------------------------------------------------------------------
    // Phase 2: 创建 2 个 AMyCharacter，赋不同字段值
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 2: create characters and assign fields --\n";

    AMyCharacter* Hero = NewObject<AMyCharacter>("Hero");
    Hero->Health      = 250;
    Hero->Speed       = 7.25f;
    Hero->DisplayName = "Conan";

    AMyCharacter* Sidekick = NewObject<AMyCharacter>("Sidekick");
    Sidekick->Health      = 80;
    Sidekick->Speed       = 4.0f;
    Sidekick->DisplayName = "Subotai";

    // ------------------------------------------------------------------
    // Phase 3: 反射驱动的 DumpObject
    //   关键看点：DumpObject 这段代码在 UObject.cpp 里，对 AMyCharacter
    //            一无所知，但能把它的 4 个字段都打印出来。
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 3: reflection-driven DumpObject --\n";
    Hero->DumpObject();
    Sidekick->DumpObject();

    // ------------------------------------------------------------------
    // Phase 4: 按名字反查字段值
    //   - FindProperty 会沿继承链向上找；MyCharacter 上的 Health 能找到
    //   - 父类 AActor / UObject 没声明字段，找一个不存在的会返回 nullptr
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 4: FindProperty + GetValueAsString --\n";
    if (FProperty* HP = MyClass->FindProperty("Health"))
    {
        std::cout << "Hero.Health (via reflection) = "
                  << HP->GetValueAsString(Hero) << "\n";
        std::cout << "Sidekick.Health (via reflection) = "
                  << HP->GetValueAsString(Sidekick) << "\n";
    }
    if (FProperty* Missing = MyClass->FindProperty("NoSuchField"))
    {
        std::cout << "(unexpected) found NoSuchField -> "
                  << Missing->GetPropertyTypeName() << "\n";
    }
    else
    {
        std::cout << "FindProperty(\"NoSuchField\") = nullptr (expected)\n";
    }

    // ------------------------------------------------------------------
    // Phase 5: 让 Hero 的 Target 指向 Sidekick，再 Dump 看引用
    //   这是 Step 6 GC 的预演 —— GC 就是靠遍历 FObjectProperty 找出
    //   "我引用了谁"，从 Root 出发标记可达。
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 5: object reference via FObjectProperty --\n";
    Hero->Target = Sidekick;
    Hero->DumpObject();

    // ------------------------------------------------------------------
    // Phase 6: 清理
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 6: cleanup --\n";
    DeleteObject(Hero);
    DeleteObject(Sidekick);

    std::cout << "\n----- GUObjectArray after cleanup -----\n";
    GUObjectArray.DumpAllObjects();

    std::cout << "\n===== End =====\n";
    std::cout << "\nPress Enter to exit...";
    std::cin.get();
    return 0;
}
