#pragma once

// ============================================================================
//  MiniUObject - Step 8: UFunction + ProcessEvent（C++/蓝图交互核心）
// ----------------------------------------------------------------------------
//  核心问题：怎么让蓝图调 C++ 函数、让 C++ 触发蓝图实现的事件？
//
//  对应 UE 源码：
//      Public/UObject/Class.h          —— class UFunction : public UStruct
//      Public/UObject/ObjectMacros.h   —— EFunctionFlags / FNativeFuncPtr
//      Private/UObject/ScriptCore.cpp  —— UObject::ProcessEvent（蓝图 VM 分派核心）
//
//  UE 真版继承链：UFunction : UStruct : UField : UObject
//  我们简化为：   UFunction : UObject（跳过 UStruct / UField）
//
// ============================================================================
//  ✦ FProperty（字段反射）与 UFunction（函数反射）完全对称：
//
//      FProperty  描述一个"字段"：Name + Offset + 类型操作虚函数
//      UFunction  描述一个"函数"：Name + 参数 FProperty 列表 + 实现体
//
//  两者都挂在 UClass 上，都通过 UClass 继承链向上查找，都让
//  "不知道 T 是什么具体类型的代码"能操作 T 的数据/行为。
//
// ============================================================================
//  ✦ ProcessEvent —— C++/蓝图交互的统一入口
//
//      UObject::ProcessEvent(UFunction* Function, void* Parms)
//
//  - 所有蓝图→C++ 调用都经过 ProcessEvent
//  - 所有 C++→蓝图事件触发也经过 ProcessEvent
//  - Parms 是一块用户分配的内存，里面按 UFunction 的参数 FProperty 列表
//    排列各参数值（本质是一个"函数调用栈帧"的简化版）
//
//  UE 真版 Parms 的布局由 UFunction::ParmsSize 决定，内存在调用者栈上分配：
//      DECLARE_FUNCTION(execTakeDamage) { ... }  // 自动生成的 thunk
//  我们用用户自定义 struct 手动布局，清晰但等价。
//
// ============================================================================
//  ✦ 三种 UFUNCTION 模式的交互语义：
//
//  模式                         C++ 端            蓝图端
//  --------------------------   ----------------  ----------------------------
//  BlueprintCallable            提供实现          可调用（蓝图 → C++）
//  BlueprintImplementableEvent  声明接口（空）    必须实现（C++ 触发→蓝图响应）
//  BlueprintNativeEvent         提供默认实现      可覆盖（优先级高于 C++）
//
//  ProcessEvent 分派规则（ScriptImpl 优先，NativeImpl 兜底）：
//      ScriptImpl 存在  → 调 ScriptImpl   ← 蓝图覆盖 / 蓝图实现
//      ScriptImpl 为空  → 调 NativeImpl   ← C++ 默认实现
//      两者都空         → 警告 + no-op    ← BlueprintImplementableEvent 未实现
//
// ============================================================================
//  ✦ 我们对 UE 真版的简化：
//      ✗ 不做 FFrame（局部变量栈帧 + 字节码 PC）
//      ✗ 不做真实字节码 VM（Kismet VM / execXxx 指令集）
//      ✗ 不做函数的 OutParms（输出参数回写）
//      ✓ 用 std::function 作为"蓝图实现"的替身
//      ✓ 保留 ProcessEvent 的分派逻辑（Script 优先 → Native 兜底）
//      ✓ 保留 UFunction 上的参数 FProperty 列表（接口反射）
// ============================================================================

#include "UObject.h"
#include <functional>
#include <vector>
#include <cstdint>

class FProperty;
class FReferenceCollector;

// ============================================================================
//  EFunctionFlags —— 函数的分类标签
// ----------------------------------------------------------------------------
//  对应 UE：ObjectMacros.h  enum EFunctionFlags（真版有 40+ 个 flag）
//  Step 8 只取最本质的 3 个，够覆盖所有 C++/蓝图交互模式。
// ============================================================================
enum EFunctionFlags : uint32_t
{
    FUNC_None                        = 0x00000000,
    FUNC_BlueprintCallable           = 0x00000001,  // C++ 实现，蓝图可调用
    FUNC_BlueprintImplementableEvent = 0x00000002,  // C++ 声明接口，蓝图提供实现
    FUNC_BlueprintNativeEvent        = 0x00000004,  // C++ 有默认实现，蓝图可覆盖
};

// ============================================================================
//  FFunctionBody —— 函数实现体类型
// ----------------------------------------------------------------------------
//  对应 UE：ObjectMacros.h  typedef void (UObject::*FNativeFuncPtr)(FFrame&, void*);
//  UE 真版是成员函数指针，参数携带 FFrame（完整调用栈帧）。
//  我们简化为 std::function，参数是 (Context, Parms)：
//      Context = 调用对象（UObject*，调用者自己负责 static_cast）
//      Parms   = 参数块（void*，指向用户自定义的参数 struct）
//  用 std::function 而不是裸函数指针，是为了让 lambda 可以捕获外部状态
//  （蓝图 VM 等"携带状态的实现"在真实 UE 里需要这种能力）。
// ============================================================================
using FFunctionBody = std::function<void(UObject* Context, void* Parms)>;

// ============================================================================
//  UFunction —— 函数描述器
// ============================================================================
class COREUOBJECT_API UFunction : public UObject
{
public:
    // ------------------------------------------------------------------
    // 反射入口 —— UFunction 本身也是有类型的对象
    //   UFunction::StaticClass()->GetClassName() == "Function"
    //   任意 UFunction 实例->GetClass()          == UFunction::StaticClass()
    // ------------------------------------------------------------------
    static UClass* StaticClass();

    // ------------------------------------------------------------------
    // 构造
    //   InName  : 函数名（如 "TakeDamage" / "OnDeath"）
    //   InFlags : BlueprintCallable / ImplementableEvent / NativeEvent
    //
    //   UFunction 实例在构造时自动 SetFlags(RF_RootSet)，因为它的生命周期
    //   与所属 UClass 绑定（UClass 是 magic static，活到程序结束）。
    //   GC 不应该主动回收 UFunction——它们由 UClass 析构时 delete。
    // ------------------------------------------------------------------
    UFunction(const std::string& InName, EFunctionFlags InFlags = FUNC_None);
    ~UFunction();

    UFunction(const UFunction&) = delete;
    UFunction& operator=(const UFunction&) = delete;

    // ------------------------------------------------------------------
    // 参数反射 —— 用 FProperty 描述每个参数（类比 UClass 上的字段 FProperty）
    //
    //   FProperty::Offset 在这里的含义不同于字段反射：
    //     字段反射：偏移相对于 UObject 实例首地址
    //     参数反射：偏移相对于 Parms 块首地址
    //   两者用同一个 FProperty 类型，只是语境不同。
    //
    //   AddParam 取得 FProperty 所有权，析构时 delete。
    //   这些参数描述符主要供"反射工具"（蓝图编辑器、调试器、序列化）使用；
    //   原生 C++ 实现体直接 cast Parms 指针，不走 FProperty 偏移计算。
    // ------------------------------------------------------------------
    void                           AddParam(FProperty* Param);
    FProperty*                     FindParam(const std::string& InName) const;
    const std::vector<FProperty*>& GetParams() const { return Params; }

    // ------------------------------------------------------------------
    // 绑定实现体
    //
    //   BindNative  ← 在 C++ 端调用，注册"原生实现"（对应 UFUNCTION + C++ 函数体）
    //   BindScript  ← 在"蓝图"端调用，注册蓝图覆盖（我们用 lambda 模拟蓝图 VM）
    //   ClearScript ← 移除蓝图覆盖，让 NativeEvent 退回 C++ 默认实现
    //
    //   时序约定（和 UE 一致）：
    //     编译期  → BindNative（注册 C++ 实现体，在 StaticClass() / 启动时完成）
    //     运行期  → BindScript（模拟"打开蓝图编辑器，连好节点，编译"的效果）
    // ------------------------------------------------------------------
    void BindNative(FFunctionBody InNativeImpl);
    void BindScript(FFunctionBody InScriptImpl);
    void ClearScript();

    bool HasScriptImpl() const { return (bool)ScriptImpl; }
    bool HasNativeImpl() const { return (bool)NativeImpl; }

    // ------------------------------------------------------------------
    // 标志查询
    // ------------------------------------------------------------------
    EFunctionFlags GetFunctionFlags() const { return FunctionFlags; }
    bool HasAnyFunctionFlags(EFunctionFlags F) const
    {
        return ((uint32_t)FunctionFlags & (uint32_t)F) != 0;
    }

    // ------------------------------------------------------------------
    // Invoke —— 实际分派，由 UObject::ProcessEvent 调用
    //
    //   分派规则：ScriptImpl 存在则优先；否则走 NativeImpl；都没有则警告。
    //   不应由用户代码直接调用——总是通过 ProcessEvent 走反射路径。
    // ------------------------------------------------------------------
    void Invoke(UObject* Context, void* Parms) const;

    // GC 追踪（UFunction 目前没有 UObject* 成员，基类反射驱动版即可）
    virtual void AddReferencedObjects(FReferenceCollector& Collector) override;

private:
    EFunctionFlags           FunctionFlags;
    std::vector<FProperty*>  Params;      // 参数描述符，UFunction 持有所有权
    FFunctionBody            NativeImpl;  // C++ 原生实现
    FFunctionBody            ScriptImpl;  // 蓝图实现（运行时绑定）
};
