#pragma once

// ============================================================================
//  MiniUObject - Step 5: NewObject / DeleteObject（接入 CDO 默认值传播）
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectGlobals.h
//          - template<typename T> T* NewObject(...)
//      Engine/Source/Runtime/CoreUObject/Private/UObject/UObjectGlobals.cpp
//          - StaticConstructObject_Internal             （NewObject 走的核心入口）
//          - FObjectInitializer::PostConstructInit       （ctor 之后的收尾）
//          - FObjectInitializer::InitProperties (line 4508) （沿 PropertyLink 链拷 CDO）
//
//  ✦ 真实 UE 的 NewObject 流程（极简版）：
//        1) StaticAllocateObject —— 从 UObject 内存池里分配一块裸内存
//        2) 用 placement new 在那块内存上跑 ClassConstructor
//                 （在 FObjectInitializer 构造期间）
//        3) FObjectInitializer 析构时：
//             a) InitProperties: 沿继承链遍历 FProperty, 对每个调
//                P->CopyCompleteValue_InContainer(NewObj, CDO)  ← 关键的一行
//             b) Obj->PostInitProperties()                       ← UE 真版 line 4378
//
//  ✦ 我们 Step 5 的简化（关键看点）：
//        - 不上 placement new，直接 new T(...)
//        - 用 CDO 取代 FObjectInitializer：构造完后取 Class 的 CDO，
//          沿继承链遍历 FProperty 调 CopyCompleteValue(NewObj, CDO)
//        - 末尾调 PostInitProperties
//        —— 这是 UE 真版 PostConstructInit 的最朴素同构版本
//
//  ✦ 关键现象（main.cpp 会演示）：
//        Class::GetDefaultObject() 返回的 CDO 是个普通 UObject，可以读写。
//        改 CDO 上的字段 → 之后 NewObject 出来的实例自带新默认值。
//        这就是蓝图编辑器、DataAsset、PIE 还原默认值机制的根基。
// ============================================================================

#include "UObject.h"
#include "UClass.h"
#include "FProperty.h"
#include "UObjectArray.h"

#include <iostream>
#include <string>
#include <type_traits>
#include <vector>

// ----------------------------------------------------------------------------
// CopyDefaultsFromCDO —— 沿继承链把 CDO 的字段拷到新对象
//
//   独立成 free function 是因为它"按 UClass 链遍历 FProperty"的逻辑和
//   类型 T 无关，没必要塞进 NewObject 模板里被多次实例化。
//
//   策略：从【最祖先】（UObject）开始向下拷，确保父类字段先就位、子类字段后覆盖。
//   这与 UE 真版 InitProperties 沿 PropertyLink 链顺序一致（PropertyLink 在
//   StaticLink 时按 super-first 顺序串好）。
// ----------------------------------------------------------------------------
inline void CopyDefaultsFromCDO(UObject* NewObj, UObject* CDO)
{
    if (!NewObj || !CDO) return;

    // 收集 NewObj 的 ClassPrivate 这条继承链（[祖先 ... 自己]）
    std::vector<const UClass*> Chain;
    for (const UClass* C = NewObj->GetClass(); C != nullptr; C = C->GetSuperClass())
    {
        Chain.push_back(C);
    }
    // 从根往叶子方向拷
    for (auto It = Chain.rbegin(); It != Chain.rend(); ++It)
    {
        for (FProperty* P : (*It)->GetProperties())
        {
            if (!P) continue;
            P->CopyCompleteValue(NewObj, CDO);
        }
    }
}

// ----------------------------------------------------------------------------
// NewObject<T>（Step 5 重写）
//   - T 必须是 UObject 的派生类（用 static_assert 编译期检查）
//   - 流程：
//       (1) new T(InName)             ← 字段拿到 C++ ctor 写的硬编码初始值
//       (2) 取 Class 的 CDO            ← 第一次会触发 CreateDefaultObject
//       (3) CopyDefaultsFromCDO        ← 用 CDO 覆盖 (1) 的初始值
//       (4) PostInitProperties         ← 留给"运行期补初始化"的口子
//   - CDO 自身永远不会触发这个流程：CDO 由 UClass::CreateDefaultObject 单独构造，
//     带 RF_ClassDefaultObject。
// ----------------------------------------------------------------------------
template<typename T>
T* NewObject(const std::string& InName = "None")
{
    // 编译期检查：T 必须继承自 UObject
    static_assert(std::is_base_of<UObject, T>::value,
                  "NewObject<T>: T must derive from UObject");

    // (1) C++ 路径构造：字段拿到硬编码初始值，UObject 基类把对象登记到 GUObjectArray
    T* Obj = new T(InName);

    // (2) 取 Class 的 CDO（第一次会触发懒构造；不能让 CDO 自己再走一遍 NewObject —
    //     CDO 的 RF_ClassDefaultObject 是在 UClass::CreateDefaultObject 里直接给的）
    UClass* Cls = T::StaticClass();
    UObject* CDO = Cls->GetDefaultObject(/*bCreateIfNeeded=*/true);

    // 防御：自己就是 CDO 的话不要拷自己（虽然现在的设计 CDO 不走这条路径）
    if (CDO && CDO != Obj)
    {
        // (3) 从 CDO 拷字段默认值
        std::cout << "[NewObject]  copy CDO defaults  -> '"
                  << Obj->GetName() << "' (#" << Obj->GetUniqueID() << ")"
                  << std::endl;
        CopyDefaultsFromCDO(Obj, CDO);
    }

    // (4) 运行期补初始化钩子
    Obj->PostInitProperties();

    return Obj;
}

// ----------------------------------------------------------------------------
// DeleteObject —— Step 6 起废弃
//   UE 真版没有这个接口。Step 3~5 用它手动清理，Step 6 起改用 CollectGarbage()。
//   保留此函数仅为向后兼容演示代码，正常路径应走 GC。
// ----------------------------------------------------------------------------
inline void DeleteObject(UObject* Obj)
{
    delete Obj;
}

// ----------------------------------------------------------------------------
// AddToRoot / RemoveFromRoot —— 手动管理 GC 根集
//
//   对应 UE：UObjectBase::AddToRoot / RemoveFromRoot
//      UObjectBaseUtility.h:
//          void AddToRoot()      { SetFlags(RF_RootSet); }
//          void RemoveFromRoot() { ClearFlags(RF_RootSet); }
//
//   标记为 RF_RootSet 的对象不会被 GC 回收，直到 RemoveFromRoot。
//   典型用法：GameInstance、World、长生命周期的 Manager 对象。
// ----------------------------------------------------------------------------
inline void AddToRoot(UObject* Obj)
{
    if (Obj) Obj->SetFlags(RF_RootSet);
}

inline void RemoveFromRoot(UObject* Obj)
{
    if (Obj) Obj->ClearFlags(RF_RootSet);
}
