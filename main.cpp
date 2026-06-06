// ============================================================================
//  MiniUObject - Step 1: 测试入口
// ----------------------------------------------------------------------------
//  我们这一步要观察的现象：
//      1) 每个 UObject 都有唯一的 InternalIndex
//      2) 每个 UObject 都有自己的名字
//      3) 构造 / 析构日志成对出现（生命周期）
//
//  编译（在 e:\CODE\MiniUObject 目录下）：
//      g++ -std=c++17 main.cpp UObject.cpp -o MiniUObject.exe
//      或 cl /std:c++17 /EHsc main.cpp UObject.cpp /Fe:MiniUObject.exe
//
//  运行：
//      .\MiniUObject.exe
// ============================================================================

#include "UObject.h"

#include <iostream>
#include <vector>
#include <memory>

int main()
{
    std::cout << "===== Step 1: Minimal UObject =====\n\n";

    // ----------------------------------------------------------------
    // 1) 栈上构造一个 UObject —— 看到 +Construct 日志
    // ----------------------------------------------------------------
    {
        std::cout << "-- Block A: stack-allocated objects --\n";
        UObject A("PlayerPawn");
        UObject B("Sword");
        UObject C("HealthComponent");

        A.DumpObject();
        B.DumpObject();
        C.DumpObject();

        std::cout << "(leaving Block A — destructors fire in reverse order)\n";
    } // 这里 C, B, A 依次析构

    std::cout << "\n";

    // ----------------------------------------------------------------
    // 2) 堆上构造一批 UObject —— 模拟 NewObject 的雏形
    //    （Step 4 我们会用 NewObject<T>() 取代 new）
    // ----------------------------------------------------------------
    std::cout << "-- Block B: heap-allocated objects --\n";

    std::vector<std::unique_ptr<UObject>> Objects;
    Objects.emplace_back(std::make_unique<UObject>("Enemy_01"));
    Objects.emplace_back(std::make_unique<UObject>("Enemy_02"));
    Objects.emplace_back(std::make_unique<UObject>("Enemy_03"));

    std::cout << "\nAll heap objects:\n";
    for (const auto& Obj : Objects)
    {
        Obj->DumpObject();
    }

    std::cout << "\n(clearing vector — heap objects destruct now)\n";
    Objects.clear();

    std::cout << "\n===== End =====\n";

    // 防止 PowerShell 在程序瞬间结束时"吃掉"末尾输出
    // —— 跟程序逻辑无关，纯属对付 Windows 终端的显示问题
    std::cout << "\nPress Enter to exit...";
    std::cin.get();

    return 0;
}
