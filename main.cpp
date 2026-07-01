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
#include "Serialization.h"
#include "UFunction.h"    // Step 8
#include "ObjectMacros.h" // Step 9：UCLASS / GENERATED_BODY 宏包装

#include <iostream>
#include <iomanip>
#include <cstddef>

#if defined(__GNUC__) || defined(__clang__)
#  pragma GCC diagnostic ignored "-Winvalid-offsetof"
#endif

// ============================================================================
//  派生类定义（Step 9：改用 UCLASS / GENERATED_BODY 宏）
// ----------------------------------------------------------------------------
//  对照一下"手写时代"这个 AActor 长什么样（Step 6 版本）：
//
//      class AActor : public UObject
//      {
//      public:
//          static UClass* StaticClass()
//          {
//              static UClass Instance("Actor", UObject::StaticClass(),
//                                     &MakeDefaultClassConstructor<AActor>);
//              return &Instance;
//          }
//          AActor(const std::string& InName = "Actor")
//              : UObject(InName, StaticClass()) {}
//          AActor(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
//              : UObject(InName, InClass, InFlags) {}
//      };
//
//  现在 GENERATED_BODY 一行把上面那 10 行样板全吃掉了。AActor 没有字段，所以
//  类体除了宏什么都不用写。UCLASS() 是空标记宏（真 UE 里给 UHT 扫描用）。
// ============================================================================
UCLASS()
class AActor : public UObject
{
    GENERATED_BODY(AActor, UObject)
};

UCLASS()
class AMyCharacter : public AActor
{
    GENERATED_BODY(AMyCharacter, AActor)

public:
    // UPROPERTY() 是空标记宏 —— 在真 UE 里它只是给 UHT 扫描的锚点，不产生代码。
    // 字段值仍然是普通 C++ 成员，内存布局和不写反射时一模一样。真正的"注册"
    // 发生在文件末尾的 BEGIN_CLASS(...) 块里（对应 UHT 生成的 .generated.cpp）。
    UPROPERTY() int32_t     Health      = 100;
    UPROPERTY() float       Speed       = 5.5f;
    UPROPERTY() std::string DisplayName = "<unnamed>";

    // ★ Target：TObjectPtr<AMyCharacter>（Step 6 进阶）
    //   - 内存布局等价裸指针：sizeof 不变、offsetof 仍能拿到字段位置
    //   - 反射 / GC 不用动：FObjectProperty 在字段偏移上按 UObject** 读 8 字节，
    //     单继承下 AMyCharacter* 与 UObject* 数值相等，引用追踪照样工作
    UPROPERTY() TObjectPtr<AMyCharacter> Target = nullptr;
};

// ============================================================================
//  反射注册块 —— 相当于 UHT 生成的 XXX.generated.cpp
// ----------------------------------------------------------------------------
//  为什么这一坨没法像 StaticClass()/构造函数那样被 GENERATED_BODY 一并吃掉？
//  因为预处理器【看不见一个类有哪些成员字段】。真 UE 靠 UnrealHeaderTool 扫描
//  .h 里的 UPROPERTY 标记，自动生成下面这些注册代码。我们没有 UHT，就把它
//  半自动地手写在这里：BEGIN_CLASS/END_CLASS 展开 StaticClass() 骨架，
//  ADD_PROPERTY 把"类型 + 字段名"翻译成 new FXxxProperty(name, offsetof(...))。
//
//  ★ 对比一下 ADD_PROPERTY 帮我们省掉了什么：
//        手写: Instance.AddProperty(new FIntProperty("Health",
//                                       offsetof(AMyCharacter, Health)));
//        宏  : ADD_PROPERTY(FIntProperty, Health)
//    字段名不再需要写两遍（字符串一次 + offsetof 一次），也不会出现"字符串写
//    'Helth' 但 offsetof 写对了"这种对不上的低级错误。
// ============================================================================

// AActor 没有任何字段/函数，注册块是空的（但 StaticClass() 定义仍要展开出来）。
BEGIN_CLASS(AActor, UObject)
END_CLASS()

BEGIN_CLASS(AMyCharacter, AActor)
    // ── 字段反射（Step 4）：ADD_PROPERTY 用掉了 ThisClass（= AMyCharacter）──
    ADD_PROPERTY(FIntProperty,    Health)
    ADD_PROPERTY(FFloatProperty,  Speed)
    ADD_PROPERTY(FStrProperty,    DisplayName)
    ADD_PROPERTY(FObjectProperty, Target)

    // ── 函数反射（Step 8）──────────────────────────────────────────────
    //   注意：这里【故意保持手写】。UFunction 的实现体是业务逻辑 lambda，
    //   不是样板 —— 宏不该也无法代劳。BEGIN_CLASS/END_CLASS 之间就是普通
    //   C++，可以直接用捕获进来的 Instance 注册函数。这划清了"宏吃样板、
    //   不吃逻辑"的边界。
    //
    // 场景 A: BlueprintCallable —— C++ 实现，蓝图可调用
    // Parms 布局：struct { int32_t Damage; float Multiplier; }
    {
        auto* F = new UFunction("TakeDamage", FUNC_BlueprintCallable);
        F->AddParam(new FIntProperty  ("Damage",     0));
        F->AddParam(new FFloatProperty("Multiplier", sizeof(int32_t)));
        F->BindNative([](UObject* Ctx, void* Parms) {
            auto*   Self = static_cast<AMyCharacter*>(Ctx);
            auto*   P    = static_cast<uint8_t*>(Parms);
            int32_t Dmg  = *reinterpret_cast<int32_t*>(P);
            float   Mul  = *reinterpret_cast<float*>  (P + sizeof(int32_t));
            int32_t Real = static_cast<int32_t>(Dmg * Mul);
            Self->Health -= Real;
            std::cout << "  [TakeDamage] " << Self->GetName()
                      << "  damage=" << Dmg
                      << " * " << Mul << " = " << Real
                      << "  -> Health=" << Self->Health << "\n";
        });
        Instance.AddFunction(F);
    }

    // 场景 B: BlueprintImplementableEvent —— C++ 声明，蓝图实现
    {
        auto* F = new UFunction("OnDeath", FUNC_BlueprintImplementableEvent);
        // 故意不 BindNative —— 演示"未实现"时的警告
        Instance.AddFunction(F);
    }

    // 场景 C: BlueprintNativeEvent —— C++ 有默认实现，蓝图可覆盖
    {
        auto* F = new UFunction("OnHit", FUNC_BlueprintNativeEvent);
        F->AddParam(new FFloatProperty("ImpulseStrength", 0));
        F->BindNative([](UObject* Ctx, void* Parms) {
            auto* Self     = static_cast<AMyCharacter*>(Ctx);
            float Impulse  = *static_cast<float*>(Parms);
            std::cout << "  [OnHit C++ default] " << Self->GetName()
                      << "  impulse=" << Impulse << "\n";
        });
        Instance.AddFunction(F);
    }
END_CLASS()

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

    // ==================================================================
    // Phase 0.7: Step 7 —— 反射驱动序列化（FArchive 存档 / 读档往返）
    // ------------------------------------------------------------------
    //   要观察的现象：
    //     (a) 同一段 UObject::Serialize 代码，喂 Writer 就是"存"，喂 Reader 就是"读"
    //     (b) 值字段（Health/Speed/DisplayName）完整往返，一字节不差
    //     (c) 对象引用（Target）不存裸指针，存"名字"，读时按名字解析回指针
    //   这一段对象自成一体，结束时就地 DeleteObject 清掉，不干扰后面的 GC 计数。
    // ==================================================================
    std::cout << "\n-- Phase 0.7: Step 7 reflection-driven serialization --\n";

    // 被引用对象：序列化 Target 时会存它的名字，读回时按名字解析到它
    AMyCharacter* RefSword = NewObject<AMyCharacter>("SwordOfTruth");

    // 源对象：改几个字段，建立一个对象引用
    AMyCharacter* SaveSrc = NewObject<AMyCharacter>("SaveSrc");
    SaveSrc->Health      = 777;
    SaveSrc->Speed       = 12.5f;
    SaveSrc->DisplayName = "Hero of Serialization";
    SaveSrc->Target      = RefSword;

    std::cout << "\n[before save] SaveSrc:\n";
    SaveSrc->DumpObject();

    // (1) 存档：喂一个 Writer，Serialize 把字段字节写进 buffer
    FMemoryWriter Writer;
    SaveSrc->Serialize(Writer);
    const std::vector<uint8_t>& Blob = Writer.GetBytes();

    std::cout << "\n[serialized] " << Blob.size() << " bytes:\n  ";
    for (size_t i = 0; i < Blob.size(); ++i)
    {
        std::cout << std::hex << std::setw(2) << std::setfill('0')
                  << (int)Blob[i] << ' ';
        if ((i + 1) % 16 == 0) std::cout << "\n  ";
    }
    std::cout << std::dec << std::setfill(' ') << "\n";

    // (2) 读档：全新对象（默认值）+ 喂一个 Reader，Serialize 把字节读回字段
    AMyCharacter* LoadDst = NewObject<AMyCharacter>("LoadDst");
    std::cout << "\n[before load] LoadDst (defaults):\n";
    LoadDst->DumpObject();

    FMemoryReader Reader(Blob);
    LoadDst->Serialize(Reader);

    std::cout << "\n[after load] LoadDst (restored from blob):\n";
    LoadDst->DumpObject();

    std::cout << "\nRound-trip check:\n"
              << "  Health      " << SaveSrc->Health      << " == " << LoadDst->Health
              << (SaveSrc->Health == LoadDst->Health ? "  OK\n" : "  FAIL\n")
              << "  DisplayName '" << SaveSrc->DisplayName << "' == '" << LoadDst->DisplayName << "'"
              << (SaveSrc->DisplayName == LoadDst->DisplayName ? "  OK\n" : "  FAIL\n")
              << "  Target      resolved to '"
              << (LoadDst->Target ? LoadDst->Target->GetName() : "nullptr") << "'"
              << (LoadDst->Target == RefSword ? "  OK (same object)\n" : "  FAIL\n");

    // 清理本阶段对象，保持 GUObjectArray 干净（不影响后面 GC 计数）
    DeleteObject(SaveSrc);
    DeleteObject(LoadDst);
    DeleteObject(RefSword);

    // ==================================================================
    // Phase 0.8: Step 8 —— UFunction + ProcessEvent（C++/蓝图交互）
    // ------------------------------------------------------------------
    //   要观察的现象：
    //   (A) BlueprintCallable
    //       C++ 注册了 TakeDamage，任何代码都能通过 ProcessEvent 调它。
    //       调用方传入 Parms struct，Native 实现体收到后按偏移读参数。
    //
    //   (B) BlueprintImplementableEvent
    //       OnDeath 在 C++ 声明但没有实现体。
    //       第一次调用：ProcessEvent 打警告（蓝图未实现）。
    //       BindScript 后再调：蓝图实现体被执行。
    //
    //   (C) BlueprintNativeEvent
    //       OnHit 有 C++ 默认实现。
    //       第一次调用：走 NativeImpl（C++ 默认）。
    //       BindScript（模拟"在蓝图里连好节点并编译"）后再调：走 ScriptImpl。
    //       ClearScript（模拟"删掉蓝图覆盖"）后再调：退回 NativeImpl。
    //
    //   这三段展示了 ProcessEvent 分派逻辑的全貌：
    //       ScriptImpl 存在 → Script 优先（蓝图 override）
    //       ScriptImpl 为空 → NativeImpl 兜底（C++ 实现）
    //       两者都空        → 警告（ImplementableEvent 未实现）
    // ==================================================================
    std::cout << "\n-- Phase 0.8: Step 8 UFunction + ProcessEvent --\n";

    AMyCharacter* Fighter = NewObject<AMyCharacter>("Fighter");
    Fighter->Health = 200;

    // ----------------------------------------------------------------
    // 场景 A: BlueprintCallable —— 蓝图调 C++ 函数
    // ----------------------------------------------------------------
    std::cout << "\n[A] BlueprintCallable: TakeDamage\n";
    std::cout << "  Fighter.Health before = " << Fighter->Health << "\n";

    // Parms struct 按 UFunction::AddParam 注册的顺序排列
    struct FTakeDamageParms { int32_t Damage; float Multiplier; };

    FTakeDamageParms Parms_A1{ 50, 1.0f };
    Fighter->ProcessEvent(Fighter->FindFunction("TakeDamage"), &Parms_A1);

    FTakeDamageParms Parms_A2{ 30, 1.5f };   // 45 实际伤害
    Fighter->ProcessEvent(Fighter->FindFunction("TakeDamage"), &Parms_A2);

    std::cout << "  Fighter.Health after  = " << Fighter->Health << "\n";

    // ----------------------------------------------------------------
    // 场景 B: BlueprintImplementableEvent —— C++ 触发，蓝图响应
    // ----------------------------------------------------------------
    std::cout << "\n[B] BlueprintImplementableEvent: OnDeath\n";

    UFunction* OnDeathFunc = Fighter->FindFunction("OnDeath");

    std::cout << "  (1) 未绑定蓝图实现时调用：\n";
    Fighter->ProcessEvent(OnDeathFunc, nullptr);   // 期望看到警告

    std::cout << "  (2) 绑定蓝图实现（模拟蓝图编辑器连好节点并编译）：\n";
    OnDeathFunc->BindScript([](UObject* Ctx, void* /*Parms*/) {
        auto* Self = static_cast<AMyCharacter*>(Ctx);
        std::cout << "  [Blueprint] OnDeath —— " << Self->GetName()
                  << " 播放死亡动画，通知 GameMode 更新分数\n";
    });

    std::cout << "  (3) 绑定后再调用：\n";
    Fighter->ProcessEvent(OnDeathFunc, nullptr);   // 期望走蓝图实现

    // ----------------------------------------------------------------
    // 场景 C: BlueprintNativeEvent —— C++ 有默认，蓝图可覆盖
    // ----------------------------------------------------------------
    std::cout << "\n[C] BlueprintNativeEvent: OnHit\n";

    UFunction*       OnHitFunc = Fighter->FindFunction("OnHit");
    struct FOnHitParms { float ImpulseStrength; };

    std::cout << "  (1) 无蓝图覆盖，走 C++ 默认实现：\n";
    FOnHitParms ParmHit1{ 800.0f };
    Fighter->ProcessEvent(OnHitFunc, &ParmHit1);

    std::cout << "  (2) 蓝图覆盖 OnHit（优先级高于 C++）：\n";
    OnHitFunc->BindScript([](UObject* Ctx, void* Parms) {
        auto* Self    = static_cast<AMyCharacter*>(Ctx);
        float Impulse = *static_cast<float*>(Parms);
        std::cout << "  [Blueprint] OnHit —— " << Self->GetName()
                  << " 播放受击特效，impulse=" << Impulse << "\n";
        // 蓝图里如果要调父类实现，相当于在节点里连 "Call to Parent"
        // 我们这里演示"只走蓝图，不调 C++ 默认"
    });

    FOnHitParms ParmHit2{ 400.0f };
    Fighter->ProcessEvent(OnHitFunc, &ParmHit2);   // 期望走蓝图

    std::cout << "  (3) 移除蓝图覆盖，退回 C++ 默认实现：\n";
    OnHitFunc->ClearScript();

    FOnHitParms ParmHit3{ 200.0f };
    Fighter->ProcessEvent(OnHitFunc, &ParmHit3);   // 期望走 Native

    // 清理
    DeleteObject(Fighter);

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
    // Loner 不被任何人引用（故意留成孤儿，演示 GC 回收）——它只经 GUObjectArray
    // 被追踪，C++ 局部变量本身用不到，(void) 一下避免 -Wunused-variable。
    (void)Loner;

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
