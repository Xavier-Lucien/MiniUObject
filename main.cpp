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
    UObject*    Target      = nullptr;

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
    std::cout << "===== Step 6: Mark & Sweep GC =====\n\n";

    // ------------------------------------------------------------------
    // Phase 1: 创建对象 + 建立引用关系
    // ------------------------------------------------------------------
    std::cout << "-- Phase 1: create objects + establish references --\n";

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
              << "Expected: 1 (Loner)\n";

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
