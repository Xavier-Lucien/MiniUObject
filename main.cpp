// ============================================================================
//  MiniUObject - Step 3: 测试入口（GUObjectArray + NewObject）
// ----------------------------------------------------------------------------
//  这一步要观察的现象：
//      1) 所有 UObject 实例在创建时都自动登记到 GUObjectArray
//      2) NewObject<T>() 是创建对象的统一入口（C++ 模板）
//      3) 析构后槽位会被回收，下次复用 —— 看 InternalIndex 怎么变化
//      4) GUObjectArray 能反查：给一个 InternalIndex 拿到对象指针
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"
#include "UObjectGlobals.h"

#include <iostream>

// ============================================================================
//  手工定义两个派生类（同 Step 2，反射宏要等 Step 8 才上）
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

class APawn : public AActor
{
public:
    static UClass* StaticClass()
    {
        static UClass Instance("Pawn", AActor::StaticClass());
        return &Instance;
    }
    APawn(const std::string& InName = "Pawn")
        : AActor(InName)
    {}
};

// ============================================================================
//  辅助：在每个阶段后打印一下 GUObjectArray 状态
// ============================================================================
static void DumpArray(const std::string& Label)
{
    std::cout << "\n----- GUObjectArray after " << Label << " -----\n";
    GUObjectArray.DumpAllObjects();
}

int main()
{

    std::cout << "===== Step 3: GUObjectArray + NewObject =====\n\n";

    // ------------------------------------------------------------------
    // Phase 1: 触发 UClass 注册（这些 UClass 不进 GUObjectArray —— 因为
    //          UClass 暂时还没继承 UObject。等 Step 末尾或后续修正。）
    // ------------------------------------------------------------------
    std::cout << "-- Phase 1: trigger UClass registration --\n";
    std::cout << "&UObject UClass = " << UObject::StaticClass() << "\n";
    std::cout << "&AActor  UClass = " << AActor::StaticClass()  << "\n";
    std::cout << "&APawn   UClass = " << APawn::StaticClass()   << "\n";
    std::cout << "&UObject UClass again = " << UObject::StaticClass() << "\n";

    DumpArray("Phase 1 (no UObjects yet)");

    // ------------------------------------------------------------------
    // Phase 2: 用 NewObject<T> 创建对象 —— 看到自动登记
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 2: NewObject<T> creates and registers --\n";
    UObject* O1 = NewObject<UObject>("RawObj");
    AActor*  A1 = NewObject<AActor>("Cube");
    AActor*  A2 = NewObject<AActor>("Sphere");
    APawn*   P1 = NewObject<APawn>("Hero");

    DumpArray("Phase 2 (4 objects created)");

    // ------------------------------------------------------------------
    // Phase 3: 反查 —— 用 InternalIndex 找回对象
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 3: reverse lookup by InternalIndex --\n";
    for (int32_t i = 0; i < GUObjectArray.GetObjectArrayNum(); ++i)
    {
        UObject* Found = GUObjectArray.IndexToObject(i);
        if (Found)
        {
            std::cout << "  IndexToObject(" << i << ") -> '"
                      << Found->GetName() << "'\n";
        }
    }

    // ------------------------------------------------------------------
    // Phase 4: 删除一个对象 —— 看到槽位被回收
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 4: DeleteObject frees a slot --\n";
    DeleteObject(A1);
    A1 = nullptr;

    DumpArray("Phase 4 (deleted #" + std::to_string(1) + ")");

    // ------------------------------------------------------------------
    // Phase 5: 再创建一个 —— 看到回收的槽位被复用
    //   （注意新对象的 InternalIndex 应该是刚才被空出来的那个）
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 5: new object reuses the freed slot --\n";
    APawn* P2 = NewObject<APawn>("Enemy");

    DumpArray("Phase 5 (slot reused)");

    // ------------------------------------------------------------------
    // Phase 6: 全部清理
    // ------------------------------------------------------------------
    std::cout << "\n-- Phase 6: cleanup --\n";
    DeleteObject(O1);
    DeleteObject(A2);
    DeleteObject(P1);
    DeleteObject(P2);

    DumpArray("Phase 6 (all freed)");

    std::cout << "\n===== End =====\n";
    std::cout << "\nPress Enter to exit...";
    std::cin.get();
    return 0;
}
