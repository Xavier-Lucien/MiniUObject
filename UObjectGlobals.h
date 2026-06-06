#pragma once

// ============================================================================
//  MiniUObject - Step 3: NewObject / DeleteObject
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectGlobals.h
//          - template<typename T> T* NewObject(...)
//          - StaticAllocateObject / StaticConstructObject_Internal
//
//  ✦ 真实 UE 的 NewObject 流程（极简版）：
//        1) StaticAllocateObject —— 从 UObject 内存池里分配一块裸内存
//        2) 用 placement new 在那块内存上构造对象
//                 —— 构造前 ClassPrivate / InternalIndex / Outer / Flags 已经写好
//        3) 调用 PostInitProperties 让对象初始化字段
//
//  ✦ 我们 Step 3 的简化：
//        - 不上 placement new，直接 new T(...)
//        - UObject 构造函数里自动登记到 GUObjectArray
//        - 不要求 Outer（Step 4 之后再加）
//
//  ✦ 为什么 NewObject 是模板？
//        因为它要对每个具体类型生成不同的代码：
//            NewObject<APawn>("X")  → new APawn("X")
//            NewObject<AActor>("X") → new AActor("X")
//        模板让我们写一次，编译器为每个 T 生成一个版本。
//        这是 C++ 模板最朴素的用途："泛型函数"。
// ============================================================================

#include "UObject.h"
#include "UObjectArray.h"

#include <string>
#include <type_traits>

// ----------------------------------------------------------------------------
// NewObject<T>
//   - T 必须是 UObject 的派生类（用 static_assert 编译期检查）
//   - 返回值类型自动推导为 T*，调用方不用 cast
// ----------------------------------------------------------------------------
template<typename T>
T* NewObject(const std::string& InName = "None")
{
    // 编译期检查：T 必须继承自 UObject。
    //   写错时给出友好的错误信息，比 link error 友好得多。
    static_assert(std::is_base_of<UObject, T>::value,
                  "NewObject<T>: T must derive from UObject");

    // 构造对象 —— UObject 构造函数会自动调 GUObjectArray.AllocateUObjectIndex
    T* Obj = new T(InName);
    return Obj;
}

// ----------------------------------------------------------------------------
// DeleteObject
//   - 真实 UE 没有这个接口！UE 用 GC 自动管理。
//   - 我们 Step 3 还没 GC，先暴露一个手动 delete 给测试用。
//   - Step 6 GC 上线后，这个函数会被废弃。
// ----------------------------------------------------------------------------
inline void DeleteObject(UObject* Obj)
{
    delete Obj;   // 析构会自动调 GUObjectArray.FreeUObjectIndex
}
