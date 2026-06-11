// ============================================================================
//  MiniUObject - Step 5: ClassDefaultObject (CDO) 演示
// ----------------------------------------------------------------------------
//  这一步要观察的现象（一一对应 main 里的 Phase）：
//
//      Phase 1: AMyCharacter::StaticClass() 第一次被取的同时，把 ClassConstructor
//               注册到 UClass —— 这给后面"造 CDO"的能力埋好。
//
//      Phase 2: 显式触发 CDO 构造
//               GetDefaultObject() 第一次调用：
//                  - 父类 CDO（AActor → UObject）先递归构造
//                  - 自己的 CDO 用 ClassConstructor 造，名字 "Default__MyCharacter"
//                  - 继承字段的默认值由 C++ ctor 链自然给出（父 ctor 先跑、子 ctor 可覆盖）
//                  - 末尾调 PostInitProperties
//                看 CDO 自带 [CDO] 前缀，且字段是 C++ ctor 写的硬编码默认值
//
//      Phase 3: NewObject 一个普通实例
//                  (a) C++ ctor 跑完     —— 字段是 C++ 写的硬编码值
//                  (b) 沿继承链遍历 FProperty: CopyCompleteValue(NewObj, CDO)
//                  (c) PostInitProperties
//                因为 CDO 上还没改过，新对象字段值 == C++ 硬编码默认值
//                看不出 (a) 和 (b) 的差别 —— 这是预期，因为他们是【一致的】
//
//      Phase 4: ★ 改 CDO 上的默认值 ★（演示 CDO 真正的存在意义）
//                  通过 CDO 把 Health 从 100 改成 999
//                  之后再 NewObject —— 新实例的 Health 自动是 999
//                  这就是蓝图编辑器调字段背后的机制
//
//      Phase 5: 演示 父类 CDO 的字段值能传给子类 CDO
//                  改 AActor 的 CDO 上的某个字段（如果 AActor 有字段的话），
//                  本 Step 我们简化只演示 AMyCharacter 自己的字段
//
//      Phase 6: 全表 Dump：能看到 GUObjectArray 里多了几个 CDO 槽位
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
//  手工定义派生类（同 Step 2/3/4，反射宏要等 Step 8 才上）
//
//  Step 5 起，每个派生类要支持两条构造路径：
//      普通构造：T(Name)                          ← NewObject 走这条
//      CDO 构造：T(Name, Class, Flags)            ← CreateDefaultObject 走这条
//  StaticClass() 要把 MakeDefaultClassConstructor<T> 作为第三个参数登记。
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
    // CDO 路径
    AActor(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
        : UObject(InName, InClass, InFlags)
    {}
};

// ============================================================================
//  AMyCharacter —— Step 5 主角
//
//  关键变化（相对 Step 4）：
//    + 加了 (Name, Class, Flags) 的 CDO 构造重载
//    + StaticClass 把 MakeDefaultClassConstructor<AMyCharacter> 作为第 3 个参数
//      登记给 UClass —— 这一行让 UClass 在 CreateDefaultObject 里能造出 CDO
//    + 字段反射注册的位置不变：StaticClass 的 lambda 里只跑一次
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
        // 注意第三个参数：MakeDefaultClassConstructor<AMyCharacter>
        // 这是 UE 真版 InternalConstructor<TClass> 的极简等价物——
        // 它在 CreateDefaultObject 里被调一次，造出 "Default__MyCharacter"。
        static UClass Instance("MyCharacter",
                               AActor::StaticClass(),
                               &MakeDefaultClassConstructor<AMyCharacter>);

        // 字段注册 —— 也是函数内 static，所以只跑一次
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

    // 普通构造（NewObject 走这条）
    AMyCharacter(const std::string& InName = "MyChar")
        : AActor(InName)
    {
        // 老问题（README 已知差异 #2）：基类构造时 ClassPrivate 钉死成 AActor，
        // 这里手动纠正成 AMyCharacter。
        ClassPrivate = StaticClass();
    }

    // CDO 构造（CreateDefaultObject 走这条）
    AMyCharacter(const std::string& InName, UClass* InClass, EObjectFlags InFlags)
        : AActor(InName, InClass, InFlags)
    {
        // 这里 InClass 已经是 AMyCharacter::StaticClass()，但因为我们走的是
        // AActor 的 (Name, Class, Flags) 重载，AActor 把它写到 ClassPrivate
        // 已经写对了——不需要再纠正。这一行可以省，但保留一致写法更稳。
        ClassPrivate = InClass ? InClass : StaticClass();
    }
};

// ============================================================================
int main()
{
    std::cout << "===== Step 5: ClassDefaultObject (CDO) =====\n\n";

    // ------------------------------------------------------------------
    // Phase 1: 触发 UClass 注册（含 ClassConstructor）+ FProperty 注册
    //   预期日志比 Step 4 多了 "[has ctor]" 标记
    //   还没造 CDO —— GetDefaultObject 还没被调
    // ------------------------------------------------------------------
    std::cout << "-- Phase 1: register UClass + ClassConstructor + FProperty --\n";
    UClass* MyClass = AMyCharacter::StaticClass();
    MyClass->DumpInheritance();
    std::cout << "MyCharacter has " << MyClass->GetProperties().size()
              << " own-declared properties.\n";

    // ------------------------------------------------------------------
    // Phase 2: 显式触发 CDO 构造（GetDefaultObject 是懒构造入口）
    //   预期日志（按时序）：
    //     [UClass]   CreateCDO  Class=Object   -> 'Default__Object'
    //     [UObject] +Construct  #N  [CDO]  Name=Default__Object Class=Object
    //     [UObject]  PostInit    #N  [CDO]
    //     [UClass]   CreateCDO  Class=Actor    -> 'Default__Actor'
    //     [UObject] +Construct  #N+1 [CDO]
    //     [UObject]  PostInit
    //     [UClass]   CreateCDO  Class=MyCharacter -> 'Default__MyCharacter'
    //     [UObject] +Construct  #N+2 [CDO]
    //     [UObject]  PostInit
    //   父类 CDO 先就位 → 子类 CDO 才造，这是关键的递归结构
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 2: trigger CDO creation (lazy) --\n";
    UObject* CDOAsObj  = MyClass->GetDefaultObject();
    AMyCharacter* CDO  = static_cast<AMyCharacter*>(CDOAsObj);

    std::cout << "\n[main] CDO pointer = " << CDO
              << "  Name='" << CDO->GetName()
              << "'  Flags=0x" << std::hex << (uint32_t)CDO->GetFlags()
              << std::dec << "  IsDefault?="
              << (CDO->HasAnyFlags(RF_ClassDefaultObject) ? "yes" : "no")
              << "\n";
    CDO->DumpObject();

    // 再调一次 GetDefaultObject —— 应当复用同一指针（懒构造的"幂等"性质）
    UObject* CDOAgain = MyClass->GetDefaultObject();
    std::cout << "GetDefaultObject() called again -> "
              << (CDOAgain == CDO ? "same pointer (idempotent ✓)"
                                  : "DIFFERENT! BUG")
              << "\n";

    // ------------------------------------------------------------------
    // Phase 3: NewObject 时从 CDO 拷默认值（CDO 没改过 → 值与硬编码一致）
    //   关键点：仔细看日志里 [NewObject] copy CDO defaults 这一行
    //   —— 它说明字段确实是从 CDO 拷过来的，不是 C++ ctor 直接给的
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 3: NewObject reads CDO (CDO yet unchanged) --\n";
    AMyCharacter* Hero1 = NewObject<AMyCharacter>("Hero1");
    Hero1->DumpObject();   // Health=100  Speed=5.5  DisplayName=<unnamed>  Target=nullptr

    // ------------------------------------------------------------------
    // Phase 4: ★★★ 改 CDO，再 NewObject ★★★
    //   现象：CDO 上的字段被改成 999；之后 NewObject 出来的实例自动带 999
    //   这就是 UE 蓝图编辑器调字段背后的"默认值传播"机制
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 4: mutate CDO -> later NewObject inherits new defaults --\n";
    std::cout << "[main] before mutation, CDO.Health = " << CDO->Health << "\n";
    CDO->Health      = 999;
    CDO->Speed       = 13.37f;
    CDO->DisplayName = "From CDO";
    std::cout << "[main] after  mutation, CDO.Health = " << CDO->Health << "\n";

    AMyCharacter* Hero2 = NewObject<AMyCharacter>("Hero2");
    Hero2->DumpObject();   // 预期：Health=999 Speed=13.37 DisplayName="From CDO" Target=nullptr

    // ------------------------------------------------------------------
    // Phase 5: 把已构造的实例和 CDO 比对
    //   - Hero1 出生时 CDO 还是默认值 → Hero1 还停在 100
    //   - Hero2 出生时 CDO 已经被改   → Hero2 拿到 999
    //   - 修改 CDO【不会】回溯影响已构造的对象（这点和 UE 真版一致：
    //     运行期改 CDO 只影响"以后"的 NewObject，不会动现存对象）
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 5: existing instances are NOT retroactively updated --\n";
    std::cout << "Hero1 (created BEFORE CDO mutation):\n";
    Hero1->DumpObject();
    std::cout << "Hero2 (created AFTER  CDO mutation):\n";
    Hero2->DumpObject();

    // ------------------------------------------------------------------
    // Phase 6: 引用关系（沿用 Step 4 的 FObjectProperty 演示）+ 全表 Dump
    //   关键看点：GUObjectArray 中能看到三个 CDO（Default__Object/Actor/MyCharacter）
    //   带 RF_ClassDefaultObject 标志，与普通对象一起统一管理
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 6: object references + GUObjectArray dump --\n";
    Hero2->Target = Hero1;
    Hero2->DumpObject();

    std::cout << "\n[main] full GUObjectArray (注意 #0..#2 是 CDO):\n";
    GUObjectArray.DumpAllObjects();

    // ------------------------------------------------------------------
    // Phase 7: 清理 —— 注意只 delete 普通对象。CDO 由 UClass 析构时统一回收。
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 7: cleanup --\n";
    DeleteObject(Hero1);
    DeleteObject(Hero2);
    std::cout << "(CDO will be cleaned up by ~UClass at process exit.)\n";

    std::cout << "\n----- GUObjectArray after cleanup (CDOs still alive) -----\n";
    GUObjectArray.DumpAllObjects();

    std::cout << "\n===== End =====\n";
    std::cout << "\nPress Enter to exit...";
    std::cin.get();
    return 0;
}
