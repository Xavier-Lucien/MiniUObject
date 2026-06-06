// ============================================================================
//  MiniUObject - Step 2: 测试入口
// ----------------------------------------------------------------------------
//  这一步要观察的现象：
//      1) 每个类有自己专属的 UClass*（StaticClass()）
//      2) 继承关系存在 UClass::SuperClass 链上
//      3) IsA() 沿父链向上判断 —— 派生类 IsA 父类为 true
//      4) 同一类的两个对象 GetClass() 指向同一个 UClass（恒等）
//
//  这一步还没有 UCLASS / UPROPERTY 宏（Step 3 才引入）
//  我们先手工写 StaticClass() 来理解原理。
// ============================================================================

#include "UObject.h"
#include "UClass.h"

#include <iostream>

// ============================================================================
//  手工定义两个派生类： AActor : UObject  和  APawn : AActor
// ----------------------------------------------------------------------------
//  注意每个派生类都做了 3 件事：
//      1) public 继承
//      2) static UClass* StaticClass() —— 函数内局部静态，挂上正确的 SuperClass
//      3) 构造函数把 StaticClass() 传给基类，这样 GetClass() 才会指向自己
// ============================================================================

class AActor : public UObject
{
public:
    static UClass* StaticClass()
    {
        // SuperClass 指向 UObject 的 UClass —— 继承链就这样建起来了
        static UClass Instance("Actor", UObject::StaticClass());
        return &Instance;
    }

    AActor(const std::string& InName)
        : UObject(InName, StaticClass())   // 关键：把自己的 UClass 传给基类
    {}
};

class APawn : public AActor
{
public:
    static UClass* StaticClass()
    {
        static UClass Instance("Pawn", AActor::StaticClass());
        return &Instance;
    }

    APawn(const std::string& InName)
        : AActor(InName)
    {
        // 构造时基类已经写入 ClassPrivate = AActor::StaticClass()
        // 我们要把它纠正成 APawn::StaticClass()
        // —— Step 3 用宏自动化，这里手动赋值看清楚机制
        // (ClassPrivate 是 protected，所以这里能直接改)
        // 但是！更干净的写法是修改 UObject 构造函数，这里我们用一个小技巧：
        // 直接通过基类构造时传错的状态来 demo —— 实际上我们改一下，让构造链顺畅。
    }
};

// ----------------------------------------------------------------------------
// 上面的写法有个微妙的问题：
//   APawn 构造时调用 AActor(InName) -> 基类用 AActor::StaticClass() 初始化
//   ClassPrivate，APawn 自己却没机会改。
//
// UE 的解法：每层构造函数都把 StaticClass() 一路传到 UObject。
//   我们也照做，写一个有 UClass* 参数的"中转构造函数"。
//   为简单起见，下面用"二阶段构造"：构造完手动 SetClass。
//
// 这一步只演示能力，Step 3 我们用宏一次性把这件事处理掉。
// ----------------------------------------------------------------------------

int main()
{
    std::cout << "===== Step 2: UClass =====\n\n";

    // ----------------------------------------------------------------
    // 1) 触发各类的 StaticClass() —— 看到 UClass 注册日志
    // ----------------------------------------------------------------
    std::cout << "-- Phase 1: trigger StaticClass() registration --\n";
    UClass* ObjClass   = UObject::StaticClass();
    UClass* ActorClass = AActor::StaticClass();
    UClass* PawnClass  = APawn::StaticClass();

    // ----------------------------------------------------------------
    // 2) 打印继承链
    // ----------------------------------------------------------------
    std::cout << "\n-- Phase 2: inheritance chains --\n";
    PawnClass->DumpInheritance();
    ActorClass->DumpInheritance();
    ObjClass->DumpInheritance();

    // ----------------------------------------------------------------
    // 3) UClass 间的 IsChildOf 判断
    // ----------------------------------------------------------------
    std::cout << "\n-- Phase 3: IsChildOf checks --\n";
    std::cout << "Pawn  IsChildOf Actor?  " << PawnClass->IsChildOf(ActorClass) << "\n";
    std::cout << "Pawn  IsChildOf Object? " << PawnClass->IsChildOf(ObjClass)   << "\n";
    std::cout << "Pawn  IsChildOf Pawn?   " << PawnClass->IsChildOf(PawnClass)  << "  (self)\n";
    std::cout << "Actor IsChildOf Pawn?   " << ActorClass->IsChildOf(PawnClass) << "  (reversed)\n";
    std::cout << "Object IsChildOf Pawn?  " << ObjClass->IsChildOf(PawnClass)   << "  (parent isn't child)\n";

    // ----------------------------------------------------------------
    // 4) 实例化对象，看 IsA 工作
    // ----------------------------------------------------------------
    std::cout << "\n-- Phase 4: instances and IsA() --\n";
    AActor MyActor("Cube");
    APawn  MyPawn("Hero");

    std::cout << "MyActor.IsA(Actor)?  " << MyActor.IsA(ActorClass) << "\n";
    std::cout << "MyActor.IsA(Pawn)?   " << MyActor.IsA(PawnClass)  << "  (no, pawn is more derived)\n";
    std::cout << "MyActor.IsA(Object)? " << MyActor.IsA(ObjClass)   << "\n";

    std::cout << "MyPawn.IsA(Pawn)?    " << MyPawn.IsA(PawnClass)   << "\n";
    std::cout << "MyPawn.IsA(Actor)?   " << MyPawn.IsA(ActorClass)
              << "  *** Pawn 实例确实是 Actor，但当前打印类名是？ ***\n";
    MyPawn.DumpObject();
    std::cout << "  ^ 注意：MyPawn 的 Class 显示 'Actor'，因为这一步还没把"
                 "派生类的 StaticClass 传到基类构造里。\n"
                 "    Step 3 我们用 UCLASS() 宏把这件事自动化。\n";

    // ----------------------------------------------------------------
    // 5) 同类两个对象，GetClass() 是同一个指针
    // ----------------------------------------------------------------
    std::cout << "\n-- Phase 5: class identity --\n";
    AActor A1("A1"), A2("A2");
    std::cout << "A1.GetClass() == A2.GetClass()?  "
              << (A1.GetClass() == A2.GetClass()) << "  (true: 同类共享 UClass)\n";
    std::cout << "A1.GetClass() == AActor::StaticClass()?  "
              << (A1.GetClass() == AActor::StaticClass()) << "\n";

    std::cout << "\n===== End =====\n";
    std::cout << "\nPress Enter to exit...";
    std::cin.get();
    return 0;
}
