#pragma once

// ============================================================================
//  MiniUObject - Step 11: 游戏类头文件（供 UHT 扫描）
// ----------------------------------------------------------------------------
//  为什么要把 AActor / AMyCharacter 从 main.cpp 挪到这个头里？
//
//    因为 UHT 生成的 <Header>.gen.cpp 需要 #include 类定义，才能写出
//    `AMyCharacter::StaticClass() { ... }`。而 main.cpp 里有 main()，无法被
//    .gen.cpp 包含（会重复定义 main）。这正是 UE 强制"UCLASS 必须放在头文件里"
//    的根本原因 —— 生成的代码要能 include 到类定义。
//
//  本文件三处和 Step 9 的写法不同：
//    (1) GENERATED_BODY() 【无参】了（Step 9 还要写 GENERATED_BODY(本类, 父类)）。
//    (2) 末尾 #include "GameClasses.generated.h" —— 由 MiniUHT 生成，提供无参
//        GENERATED_BODY() 的真身。必须在类定义【之前】include（见 ObjectMacros.h）。
//    (3) 不再手写 StaticClass 定义/属性注册（BEGIN_CLASS 那坨）—— UHT 生成到
//        GameClasses.gen.cpp。
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "FProperty.h"
#include "UFunction.h"
#include "TObjectPtr.h"
#include "ObjectMacros.h"

#include <string>
#include <cstdint>

// ★ 最后一个 include，且必须在任何 UCLASS 之前：它由 MiniUHT 生成，
//   定义 CURRENT_FILE_ID 和每个类的 GENERATED_BODY 真身。
#include "GameClasses.generated.h"

// ----------------------------------------------------------------------------
//  AActor —— 无字段。类体只剩一行 GENERATED_BODY()。
// ----------------------------------------------------------------------------
UCLASS()
class AActor : public UObject
{
    GENERATED_BODY()
};

// ----------------------------------------------------------------------------
//  AMyCharacter —— 带 4 个 UPROPERTY 字段。UHT 扫描这些标记，自动生成
//  StaticClass() 里的属性注册（无需再手写 ADD_PROPERTY）。
// ----------------------------------------------------------------------------
UCLASS()
class AMyCharacter : public AActor
{
    GENERATED_BODY()

public:
    UPROPERTY() int32_t     Health      = 100;
    UPROPERTY() float       Speed       = 5.5f;
    UPROPERTY() std::string DisplayName = "<unnamed>";

    // TObjectPtr<AMyCharacter>：内存布局等价裸指针，offsetof 仍成立，
    // UHT 把它识别为 FObjectProperty（含 "TObjectPtr" 即对象引用）。
    UPROPERTY() TObjectPtr<AMyCharacter> Target = nullptr;
};

// ----------------------------------------------------------------------------
//  函数注册特化声明 —— 定义在 main.cpp。
//
//  UHT 生成的 GameClasses.gen.cpp 里，AMyCharacter::StaticClass() 会调用
//  RegisterClassFunctions<AMyCharacter>(Instance)。该调用必须在编译 .gen.cpp 时
//  就看到"有一个显式特化存在"，否则会实例化 ObjectMacros.h 里的空主模板、注册丢失。
//  所以在这里【声明】特化，让 .gen.cpp（include 本头）看得到；真正的实现体
//  （三个 UFunction 的业务 lambda）写在 main.cpp。
// ----------------------------------------------------------------------------
template <>
void RegisterClassFunctions<AMyCharacter>(UClass& Instance);
