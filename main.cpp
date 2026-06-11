// ============================================================================
//  MiniUObject - Step 6: 简易 GC（Mark & Sweep）演示
// ----------------------------------------------------------------------------
//  这一步要观察的现象（一一对应 main 里的 Phase）：
//
//      Phase 1: 创建一批对象，建立引用关系
//               Hero1 -> Enemy1（通过 Target 字段）
//               Hero2 -> Hero1（链式引用）
//               Loner 没被任何根引用
//
//      Phase 2: 把 Hero2 加入 RootSet（模拟 GameInstance 等长生命周期对象）
//               此时 GC 根 = { CDOs, Hero2 }
//               可达链：Hero2 -> Hero1 -> Enemy1
//               不可达：Loner
//
//      Phase 3: 第一次 CollectGarbage
//               预期：Loner 被回收（不可达）
//                    Hero1/Hero2/Enemy1 存活（被根引用链保护）
//
//      Phase 4: 断开引用链 —— Hero1->Target 设为 nullptr
//               此时 Enemy1 不再被任何可达对象引用
//
//      Phase 5: 第二次 CollectGarbage
//               预期：Enemy1 被回收
//                    Hero1/Hero2 仍存活
//
//      Phase 6: RemoveFromRoot(Hero2) —— 拔掉最后的根
//               此时 Hero1/Hero2 都不可达（CDO 不引用它们）
//
//      Phase 7: 第三次 CollectGarbage
//               预期：Hero1 和 Hero2 都被回收
//               只剩 CDOs
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"
#include "UObjectGlobals.h"
#include "FProperty.h"
#include "GarbageCollection.h"
#include "TObjectPtr.h"

#include <iostream>
#include <cstddef>

#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

// ============================================================================
//  派生类定义（同 Step 5，只保留必要部分）
// ============================================================================
class AActor : public UObject
{
public:
    static UClass* StaticClass()
    {
        static UClass Instance("Actor",
                               UObject::StaticClass(),
                               &MakeDefaultClassConstructor<AActor>);
        return &Instance;
    }
    AActor(const std::string& InName = "Actor")
        : UObject(InName, StaticClass())
    {}
    AActor(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
        : UObject(InName, InClass, InFlags)
    {}
};

class AMyCharacter : public AActor
{
public:
    int32_t     Health      = 100;
    float       Speed       = 5.5f;
    std::string DisplayName = "<unnamed>";

    // ★ Step 6 进阶：Target 从裸 UObject* 升级为 TObjectPtr<AMyCharacter>
    //   - 类型更严格：只能装 AMyCharacter*（或其派生类）
    //   - 内存布局等价裸指针：sizeof 不变、offsetof 仍然能拿到字段位置
    //   - 反射 / GC 不用动：FObjectProperty 通过 reinterpret_cast<UObject**>
    //     在字段偏移上读 8 字节 —— 此处恰好就是个 AMyCharacter*，
    //     单继承下 AMyCharacter* 和 UObject* 数值相等，引用追踪照样工作
    TObjectPtr<AMyCharacter> Target = nullptr;

    static UClass* StaticClass()
    {
        static UClass Instance("MyCharacter",
                               AActor::StaticClass(),
                               &MakeDefaultClassConstructor<AMyCharacter>);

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
        (void)bInited;

        return &Instance;
    }

    AMyCharacter(const std::string& InName = "MyChar")
        : AActor(InName)
    {
        ClassPrivate = StaticClass();
    }

    AMyCharacter(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
        : AActor(InName, InClass, InFlags)
    {
        ClassPrivate = InClass ? InClass : StaticClass();
    }
};

// ============================================================================
int main()
{
    std::cout << "===== Step 6: Mark & Sweep GC + TObjectPtr<T> =====\n\n";

    // ==================================================================
    // Phase 0: TObjectPtr<T> 模板课
    // ------------------------------------------------------------------
    //   这一段不调任何 UObject 系统，纯粹演示【模板类】的几个核心性质：
    //
    //     (a) 实例化是"编译期复印"—— 每个 <T> 是独立类型
    //     (b) sizeof 等于裸指针，零运行期开销
    //     (c) 派生类指针能装父类 TObjectPtr（SFINAE + enable_if 控制）
    //     (d) operator-> 和隐式 T* 转换让它"用起来像指针"
    //     (e) static_assert 在编译期挡住不合法的 T
    // ==================================================================
    std::cout << "-- Phase 0: TObjectPtr<T> template walkthrough --\n";

    // (a) + (b) 不同 <T> 是不同类型，但 sizeof 都等于裸指针
    std::cout << "sizeof(void*)                       = " << sizeof(void*)                        << "\n";
    std::cout << "sizeof(UObject*)                    = " << sizeof(UObject*)                     << "\n";
    std::cout << "sizeof(TObjectPtr<UObject>)         = " << sizeof(TObjectPtr<UObject>)          << "\n";
    std::cout << "sizeof(TObjectPtr<AActor>)          = " << sizeof(TObjectPtr<AActor>)           << "\n";
    std::cout << "sizeof(TObjectPtr<AMyCharacter>)    = " << sizeof(TObjectPtr<AMyCharacter>)     << "\n";
    std::cout << "→ 全是 " << sizeof(void*) << " 字节，TObjectPtr<T> 内只放一个 T* 指针\n\n";

    // 先造一个对象供下面演示
    AMyCharacter* RawHero = NewObject<AMyCharacter>("TutorialHero");

    // (c) 派生类 → 父类的"模板转换 ctor"
    TObjectPtr<AMyCharacter> SpecificPtr = RawHero;     // 普通 ctor: T*  → TObjectPtr<T>
    TObjectPtr<AActor>       ActorPtr    = SpecificPtr; // 模板转换 ctor: TObjectPtr<AMyCharacter> → TObjectPtr<AActor>
    TObjectPtr<UObject>      ObjPtr      = SpecificPtr; // 同上

    std::cout << "SpecificPtr (TObjectPtr<AMyCharacter>) -> " << SpecificPtr->GetName() << "\n";
    std::cout << "ActorPtr    (TObjectPtr<AActor>)       -> " << ActorPtr->GetName()    << "\n";
    std::cout << "ObjPtr      (TObjectPtr<UObject>)      -> " << ObjPtr->GetName()      << "\n";
    std::cout << "→ 三个 TObjectPtr 指向同一个对象，类型不同但数据相同\n\n";

    // (d) operator-> / 隐式 T* / nullptr
    if (SpecificPtr)                              // 隐式转 T* → 走 if(p) 习惯
    {
        std::cout << "SpecificPtr->Health = "     // operator->
                  << SpecificPtr->Health << "\n";
    }
    SpecificPtr = nullptr;                        // operator=(nullptr_t)
    std::cout << "After =nullptr, bool(SpecificPtr) = "
              << (SpecificPtr ? "true" : "false") << "\n\n";

    // (e) 不合法用法（解开注释就编译失败 —— 模板的"编译期防御"演示）
    //
    //   // ① static_assert 触发：int 不是 UObject 的派生类
    //   TObjectPtr<int> BadPtr1;
    //
    //   // ② SFINAE 剔除：UObject 不是 AMyCharacter 的派生类，
    //   //                 模板转换 ctor 不参与重载，没有可用构造函数
    //   TObjectPtr<UObject>      base = ObjPtr;
    //   TObjectPtr<AMyCharacter> derived = base;     // ✗ no matching ctor

    // 这个临时对象不再被引用 —— 留给后面 GC 自动回收（演示 GC 能找到它）
    (void)RawHero;
    std::cout << "→ TutorialHero is now orphan (no roots/refs) — GC will reap it later\n";

    // ==================================================================
    // Phase 0.5: UClass : UObject —— 现在 UClass 也是 UObject
    // ------------------------------------------------------------------
    //   这一步要观察：
    //     (a) 每个 UClass 实例都有 InternalIndex —— 它们进了 GUObjectArray
    //     (b) UClass::StaticClass()->GetClass() == UClass::StaticClass()
    //         ↑ class-of-classes 自引用 —— 反射元的"封口"
    //     (c) UObject::StaticClass()->GetClass() == UClass::StaticClass()
    //     (d) AMyCharacter::StaticClass()->GetClass() == UClass::StaticClass()
    //         ↑ 任何类型对象的类型，都是 UClass
    //     (e) UClass 实例自带 RF_RootSet —— GC 永远不动它们
    // ==================================================================
    std::cout << "\n-- Phase 0.5: UClass : UObject (meta-class relationships) --\n";

    UClass* ObjClass    = UObject::StaticClass();
    UClass* ClassClass  = UClass::StaticClass();
    UClass* ActorClass  = AActor::StaticClass();
    UClass* MyCharClass = AMyCharacter::StaticClass();

    auto printMeta = [](const char* tag, UClass* C) {
        std::cout << "  " << tag
                  << "  #"        << C->GetUniqueID()
                  << "  Name="    << C->GetName()
                  << "  Class="   << C->GetClass()->GetName()
                  << "  Super="   << (C->GetSuperClass() ? C->GetSuperClass()->GetName() : "<none>")
                  << "  RootSet=" << (C->HasAnyFlags(RF_RootSet) ? "yes" : "no")
                  << "\n";
    };
    printMeta("UObject::StaticClass()      ", ObjClass);
    printMeta("UClass::StaticClass()       ", ClassClass);
    printMeta("AActor::StaticClass()       ", ActorClass);
    printMeta("AMyCharacter::StaticClass() ", MyCharClass);

    std::cout << "\nMeta-relationships:\n"
              << "  UClass::StaticClass()->GetClass() == UClass::StaticClass()  ? "
              << (ClassClass->GetClass() == ClassClass ? "YES (self-reference)" : "no") << "\n"
              << "  UObject::StaticClass()->GetClass() == UClass::StaticClass() ? "
              << (ObjClass->GetClass() == ClassClass ? "YES" : "no") << "\n"
              << "  AMyCharacter::StaticClass()->IsA(UClass::StaticClass())     ? "
              << (MyCharClass->IsA(ClassClass) ? "YES" : "no") << "\n";

    // ------------------------------------------------------------------
    // Phase 1: 创建对象 + 建立引用关系
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 1: create objects + establish references --\n";

    AMyCharacter* Hero1  = NewObject<AMyCharacter>("Hero1");
    AMyCharacter* Hero2  = NewObject<AMyCharacter>("Hero2");
    AMyCharacter* Enemy1 = NewObject<AMyCharacter>("Enemy1");
    AMyCharacter* Loner  = NewObject<AMyCharacter>("Loner");

    Hero1->Target = Enemy1;    // Hero1 引用 Enemy1
    Hero2->Target = Hero1;     // Hero2 引用 Hero1（链式：Hero2 -> Hero1 -> Enemy1）
    // Loner 不被任何人引用

    std::cout << "\nObject graph:\n"
              << "  Hero2 -> Hero1 -> Enemy1\n"
              << "  Loner (isolated)\n";

    // ------------------------------------------------------------------
    // Phase 2: 把 Hero2 标记为 GC Root
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 2: AddToRoot(Hero2) --\n";
    AddToRoot(Hero2);
    std::cout << "Hero2 is now a GC root (RF_RootSet)\n";
    std::cout << "GC roots: { CDOs (x3), Hero2 }\n";
    std::cout << "Reachable chain: Hero2 -> Hero1 -> Enemy1\n";
    std::cout << "Unreachable: Loner\n";

    std::cout << "\n[GUObjectArray before GC]\n";
    GUObjectArray.DumpAllObjects();

    // ------------------------------------------------------------------
    // Phase 3: 第一次 GC —— Loner 应被回收
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 3: first CollectGarbage --\n";
    int32_t collected1 = CollectGarbage();
    std::cout << "Collected " << collected1 << " object(s). "
              << "Expected: 2 (Loner + TutorialHero from Phase 0)\n";

    std::cout << "\n[GUObjectArray after 1st GC]\n";
    GUObjectArray.DumpAllObjects();

    // ------------------------------------------------------------------
    // Phase 4: 断开引用 —— Hero1 不再引用 Enemy1
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 4: sever Hero1->Enemy1 reference --\n";
    Hero1->Target = nullptr;
    std::cout << "Hero1->Target = nullptr\n";
    std::cout << "Now Enemy1 is unreachable (no one points to it)\n";

    // ------------------------------------------------------------------
    // Phase 5: 第二次 GC —— Enemy1 应被回收
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 5: second CollectGarbage --\n";
    int32_t collected2 = CollectGarbage();
    std::cout << "Collected " << collected2 << " object(s). "
              << "Expected: 1 (Enemy1)\n";

    std::cout << "\n[GUObjectArray after 2nd GC]\n";
    GUObjectArray.DumpAllObjects();

    // ------------------------------------------------------------------
    // Phase 6: 拔掉根 —— Hero2 不再是 GC Root
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 6: RemoveFromRoot(Hero2) --\n";
    RemoveFromRoot(Hero2);
    std::cout << "Hero2 no longer a GC root\n";
    std::cout << "Now Hero1 and Hero2 are both unreachable\n";

    // ------------------------------------------------------------------
    // Phase 7: 第三次 GC —— Hero1 和 Hero2 都应被回收
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 7: third CollectGarbage --\n";
    int32_t collected3 = CollectGarbage();
    std::cout << "Collected " << collected3 << " object(s). "
              << "Expected: 2 (Hero1, Hero2)\n";

    std::cout << "\n[GUObjectArray after 3rd GC — only CDOs remain]\n";
    GUObjectArray.DumpAllObjects();

    std::cout << "\n===== End =====\n";
    std::cout << "\nPress Enter to exit...";
    std::cin.get();
    return 0;
}
