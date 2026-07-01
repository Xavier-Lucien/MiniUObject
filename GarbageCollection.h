#pragma once

// ============================================================================
//  MiniUObject - Step 6: 简易 GC（Mark & Sweep）
// ----------------------------------------------------------------------------
//  核心问题：怎么不用手写 delete？
//
//  对应 UE 源码：
//      Public/UObject/GarbageCollection.h       —— CollectGarbage 入口
//      Private/UObject/GarbageCollection.cpp    —— Mark & Sweep 实现
//      Public/UObject/GCObject.h                —— FGCObject / FReferenceCollector
//      Private/UObject/GarbageCollectionInternalFlags.h —— 可达性标记
//
//  ============================================================================
//  ✦ UE 真版 GC 的极简概括：
//
//      Phase 1 — Mark（可达性分析）
//          ① 把 GUObjectArray 里所有活对象标记为"可能不可达"
//          ② 从 GC Root 集合（CDO、RF_RootSet 对象、FGCObject 等）出发
//          ③ 对每个根对象调 AddReferencedObjects → 递归标记所有可达对象
//
//      Phase 2 — Sweep（清扫）
//          遍历 GUObjectArray，凡是仍然标记为"不可达"的 → 调析构 + 释放内存
//
//  ✦ 我们的简化：
//      ✗ UE 真版用双标志位交替避免每周期清所有对象的标志
//      ✗ UE 真版支持增量（分多帧完成）
//      ✗ UE 真版有 Cluster（批量管理同生共死的对象群）
//      ✗ UE 真版有 FGCObject（让非 UObject 也能参与 GC）
//      ✓ 我们只保留 "标记根 → 递归追踪 → 清扫" 三件事
//
//  ✦ GC Root 判定（我们的简化版）：
//      - 带 RF_ClassDefaultObject 的对象（CDO）：永远是根
//      - 带 RF_RootSet 的对象：用户手动标记的根
//      对应 UE：GarbageCollection.cpp:4201~4278 MarkRootObjectsAsReachable
// ============================================================================

#include <vector>
#include <cstdint>

#include "CoreUObjectAPI.h"   // Step 10：COREUOBJECT_API

class UObject;

// ============================================================================
//  FReferenceCollector —— GC 引用收集器
// ----------------------------------------------------------------------------
//  对应 UE：Public/UObject/GCObject.h —— class FReferenceCollector
//
//  GC 在 Mark 阶段把这个对象传给 UObject::AddReferencedObjects，
//  对象通过 AddReference 把自己持有的 UObject* 交给收集器。
//  收集器内部把这些对象标记为"可达"并加入待处理队列。
// ============================================================================
class COREUOBJECT_API FReferenceCollector
{
public:
    void AddReference(UObject* Obj);

    const std::vector<UObject*>& GetPendingObjects() const { return PendingObjects; }
    void ClearPending() { PendingObjects.clear(); }

private:
    std::vector<UObject*> PendingObjects;
};

// ============================================================================
//  CollectGarbage —— 全局入口
// ----------------------------------------------------------------------------
//  对应 UE：GarbageCollection.h
//      void CollectGarbage(EObjectFlags KeepFlags, bool bPerformFullPurge = true);
//
//  我们的极简版不接受参数，直接做一轮完整 Mark & Sweep。
//  返回被回收的对象数量（方便日志 / 测试验证）。
// ============================================================================
int32_t COREUOBJECT_API CollectGarbage();
