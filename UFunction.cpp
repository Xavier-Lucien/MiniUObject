// ============================================================================
//  MiniUObject - Step 8: UFunction 实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Private/UObject/Class.cpp       —— UFunction 构造 / 析构 / Bind
//      Private/UObject/ScriptCore.cpp  —— UObject::ProcessEvent（Invoke 的真身）
// ============================================================================

#include "UFunction.h"
#include "UClass.h"
#include "FProperty.h"
#include "GarbageCollection.h"

#include <iostream>

// ============================================================================
//  UFunction::StaticClass
// ----------------------------------------------------------------------------
//  "Function" 这个 UClass 实例使用和 AActor 同样的模式：
//  magic static + UObject::StaticClass() 作为 Super。
//  它不需要 CDO（ClassConstructor=nullptr），UFunction 不走 NewObject 路径。
// ============================================================================
UClass* UFunction::StaticClass()
{
    static UClass Instance("Function",
                           UObject::StaticClass(),
                           /*ClassConstructor=*/nullptr);
    return &Instance;
}

// ============================================================================
//  构造
// ============================================================================
UFunction::UFunction(const std::string& InName, EFunctionFlags InFlags)
    : UObject(InName, StaticClass())
    , FunctionFlags(InFlags)
{
    // UFunction 的生命周期和所属 UClass 绑定（UClass 是 magic static）。
    // 打 RF_RootSet 防止 GC 主动回收 —— 清理由 UClass 析构负责。
    SetFlags(RF_RootSet);

    const char* FlagStr =
        HasAnyFunctionFlags(FUNC_BlueprintCallable)           ? "BlueprintCallable"           :
        HasAnyFunctionFlags(FUNC_BlueprintImplementableEvent) ? "BlueprintImplementableEvent" :
        HasAnyFunctionFlags(FUNC_BlueprintNativeEvent)        ? "BlueprintNativeEvent"        :
        "None";

    std::cout << "[UFunction] +Register  " << InName
              << "  Flags=" << FlagStr << "\n";
}

// ============================================================================
//  析构 —— 清理参数 FProperty
// ============================================================================
UFunction::~UFunction()
{
    for (FProperty* P : Params)
        delete P;
    Params.clear();
}

// ============================================================================
//  参数反射
// ============================================================================
void UFunction::AddParam(FProperty* Param)
{
    if (!Param) return;
    Params.push_back(Param);
    std::cout << "[UFunction]  +Param    " << GetName()
              << " :: " << Param->GetName()
              << " : "  << Param->GetPropertyTypeName()
              << "  @parms_offset=" << Param->GetOffset() << "\n";
}

FProperty* UFunction::FindParam(const std::string& InName) const
{
    for (FProperty* P : Params)
        if (P && P->GetName() == InName) return P;
    return nullptr;
}

// ============================================================================
//  绑定实现体
// ============================================================================
void UFunction::BindNative(FFunctionBody InNativeImpl)
{
    NativeImpl = std::move(InNativeImpl);
    std::cout << "[UFunction]  BindNative  " << GetName() << "\n";
}

void UFunction::BindScript(FFunctionBody InScriptImpl)
{
    ScriptImpl = std::move(InScriptImpl);
    std::cout << "[UFunction]  BindScript  " << GetName()
              << "  (Blueprint override active)\n";
}

void UFunction::ClearScript()
{
    ScriptImpl = nullptr;
    std::cout << "[UFunction]  ClearScript " << GetName()
              << "  (reverted to native)\n";
}

// ============================================================================
//  Invoke —— ProcessEvent 的实际分派
// ----------------------------------------------------------------------------
//  规则：ScriptImpl 存在 → Script 优先（蓝图覆盖了 C++ 实现）
//        ScriptImpl 为空 → 走 NativeImpl（C++ 默认实现）
//        两者都没有       → 警告（BlueprintImplementableEvent 未在蓝图里实现）
//
//  对应 UE：ScriptCore.cpp 里 ProcessEvent 对 FUNC_Native 位和 Script 字节码
//  的判断：
//      if (Function->Script.Num() > 0)  → 走字节码 VM（我们的 ScriptImpl）
//      else                             → 走 NativeFunc 指针（我们的 NativeImpl）
// ============================================================================
void UFunction::Invoke(UObject* Context, void* Parms) const
{
    if (ScriptImpl)
    {
        ScriptImpl(Context, Parms);
    }
    else if (NativeImpl)
    {
        NativeImpl(Context, Parms);
    }
    else
    {
        std::cout << "[UFunction]  WARNING: " << GetName()
                  << " has no implementation"
                  << " (BlueprintImplementableEvent not overridden in Blueprint?)\n";
    }
}

// ============================================================================
//  GC 追踪
// ============================================================================
void UFunction::AddReferencedObjects(FReferenceCollector& Collector)
{
    UObject::AddReferencedObjects(Collector);
    // ScriptImpl 可能通过 lambda capture 持有 UObject*，但 std::function
    // 不透明，无法反射追踪。这是已知的简化点：真版蓝图 VM 用显式引用列表。
}
