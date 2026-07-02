#pragma once

// ============================================================================
//  MiniUObject - Step 11: 接入 UHT（UCLASS / 无参 GENERATED_BODY）
// ----------------------------------------------------------------------------
//  Step 9 我们用带参宏 `GENERATED_BODY(本类, 父类)` + 手写
//  `BEGIN_CLASS/ADD_PROPERTY/END_CLASS` 消除样板 —— 但那两个参数和那坨手写注册
//  之所以躲不掉，根因是【没有代码生成器】：预处理器看不见"当前类叫什么、有哪些
//  字段"。
//
//  Step 11 由 MiniUBT 里的 mini-UHT 补上这一环。于是本文件发生两处质变：
//
//    (1) GENERATED_BODY() 变回【无参】—— 和真 UE 一模一样。
//        原理是 UE 的经典宏拼接：它展开成
//            CURRENT_FILE_ID ## _ ## __LINE__ ## _GENERATED_BODY
//        而这个"按 文件名+行号 命名"的宏，由 UHT 生成到 <Header>.generated.h 里，
//        内容正是该类的 typedef Super/ThisClass + 构造函数 + StaticClass() 声明。
//        →★ 使用 GENERATED_BODY() 的头文件，必须在类定义之前
//           #include "<自己>.generated.h"（UHT 生成，见 GameClasses.h）。
//
//    (2) 手写的 BEGIN_CLASS/ADD_PROPERTY/END_CLASS 退役 —— StaticClass() 定义
//        和属性注册改由 UHT 生成到 <Header>.gen.cpp。用户再也不用手写。
//
//  对应 UE 源码：
//      Public/UObject/ObjectMacros.h
//          #define GENERATED_BODY(...) BODY_MACRO_COMBINE(CURRENT_FILE_ID,_,__LINE__,_GENERATED_BODY)
//      UHT 生成物：XXX.generated.h（GENERATED_BODY 真身）/ XXX.gen.cpp（Z_Construct_UClass_XXX）
// ============================================================================

#include "UObject.h"     // UObject / EObjectFlags / RF_*
#include "UClass.h"      // UClass / MakeDefaultClassConstructor<T>
#include "FProperty.h"   // FIntProperty 等
#include "UFunction.h"   // RegisterClassFunctions 特化里会用到

#include <cstddef>       // offsetof
#include <string>

// ============================================================================
//  标记宏 —— UCLASS / UPROPERTY / UFUNCTION
// ----------------------------------------------------------------------------
//  它们展开后【真的是空的】：唯一作用是给 UHT 一个可被文本扫描的锚点。
//  Step 9 时它们只是"给人看的观感"（没人扫描）；Step 11 起，MiniUBT 里的
//  mini-UHT 会真正逐行扫描 UCLASS / UPROPERTY，据此生成反射代码。
//
//  可变参数 (...) 用来吃掉括号里任意说明符：UPROPERTY(EditAnywhere)、
//  UFUNCTION(BlueprintCallable, Category="Combat") 都能原样写、原样被忽略。
// ============================================================================
#define UCLASS(...)
#define UPROPERTY(...)
#define UFUNCTION(...)

// ============================================================================
//  GENERATED_BODY() —— 无参（UE 的 __LINE__ 拼接机制）
// ----------------------------------------------------------------------------
//  展开链（以 GameClasses.h 第 78 行的 AActor 为例）：
//
//    GENERATED_BODY()
//      -> UHT_JOIN(CURRENT_FILE_ID, _, __LINE__, _GENERATED_BODY)
//      -> UHT_JOIN(GameClasses_h,  _, 78,       _GENERATED_BODY)   // 先展开实参
//      -> GameClasses_h ## _ ## 78 ## _GENERATED_BODY             // 再拼接
//      -> GameClasses_h_78_GENERATED_BODY                          // 一个宏名
//
//  这个宏名由 UHT 生成的 GameClasses.generated.h 定义，内容 = 该类的样板声明。
//  两层 UHT_JOIN 是必须的：外层负责把 CURRENT_FILE_ID / __LINE__ 先展开成值，
//  内层的 ## 才在"值"上拼接（宏展开的经典陷阱，UE 也是两层）。
//
//  ⚠️ CURRENT_FILE_ID 由 <Header>.generated.h 定义。所以任何用 GENERATED_BODY()
//     的头，必须在类定义之前 #include 自己的 .generated.h，否则 CURRENT_FILE_ID
//     未定义、拼出的宏名也不存在 —— 会编译报错。这正是 UE 强制
//     "#include \"X.generated.h\" 必须是最后一个 include" 的原因。
// ============================================================================
#define UHT_JOIN_INNER(A, B, C, D) A##B##C##D
#define UHT_JOIN(A, B, C, D)       UHT_JOIN_INNER(A, B, C, D)
#define GENERATED_BODY(...)        UHT_JOIN(CURRENT_FILE_ID, _, __LINE__, _GENERATED_BODY)

// ============================================================================
//  RegisterClassFunctions<T> —— 函数注册钩子
// ----------------------------------------------------------------------------
//  UHT 生成的 StaticClass()（在 <Header>.gen.cpp 里）会调用一次
//  RegisterClassFunctions<本类>(Instance)。
//
//  为什么函数注册不像属性那样由 UHT 自动生成？—— 因为 UFunction 的实现体是
//  【真业务逻辑的 lambda】，不是样板，UHT 不该也无法代劳（真 UE 里 UHT 只生成
//  函数的 thunk/元数据，函数体仍是你手写的 C++）。
//
//  机制：主模板默认【空实现】（大多数类没有 UFUNCTION，什么都不做）。需要注册
//  函数的类（如 AMyCharacter），在自己的 .cpp 里提供一个【显式特化】：
//
//      template<> void RegisterClassFunctions<AMyCharacter>(UClass& Instance)
//      {
//          auto* F = new UFunction("TakeDamage", FUNC_BlueprintCallable);
//          ... F->BindNative([]{...}); Instance.AddFunction(F);
//      }
//
//  ★ 特化必须在"被调用处（.gen.cpp）"之前【声明】可见，否则编译器会实例化空的
//    主模板，导致注册丢失 / ODR 冲突。所以在类所在的头文件里声明该特化
//    （见 GameClasses.h 末尾）。
// ============================================================================
template <typename T>
inline void RegisterClassFunctions(UClass& /*Instance*/)
{
    // 默认：这个类没有需要注册的 UFunction。
}
