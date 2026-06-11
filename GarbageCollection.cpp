// ============================================================================
//  MiniUObject - Step 6: GC 实现（Mark & Sweep）
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Private/UObject/GarbageCollection.cpp
//
//  Mark & Sweep 的两个阶段在此文件中完整实现。
// ============================================================================

#include "GarbageCollection.h"
#include "UObject.h"
#include "UClass.h"
#include "UObjectArray.h"

#include <iostream>
#include <unordered_set>

// ============================================================================
//  FReferenceCollector 实现
// ============================================================================

void FReferenceCollector::AddReference(UObject* Obj)
{
    if (Obj)
    {
        PendingObjects.push_back(Obj);
    }
}

// ============================================================================
//  CollectGarbage —— Mark & Sweep 主流程
// ----------------------------------------------------------------------------
//  对应 UE：GarbageCollection.cpp
//      PreCollectGarbageImpl   → MarkObjectsAsUnreachable
//      CollectGarbageImpl      → PerformReachabilityAnalysis
//      PostCollectGarbageImpl  → GatherUnreachableObjects + Purge
//
//  我们的极简版把三个阶段合成一个函数，同步完成。
// ============================================================================
int32_t CollectGarbage()
{
    std::cout << "\n[GC] ===== CollectGarbage BEGIN =====\n";

    const auto& Items = GUObjectArray.GetItems();

    // ------------------------------------------------------------------
    // Phase 1: Mark（可达性分析）
    // ------------------------------------------------------------------
    //   1a) 把所有活对象视为"不可达"（用一个 set 记录"已标记可达"的对象）
    //   1b) 找出 Root 对象：RF_ClassDefaultObject 或 RF_RootSet
    //   1c) 从 Root 出发，BFS / DFS 递归追踪 AddReferencedObjects
    //
    //   对应 UE 真版：
    //     MarkObjectsAsUnreachable → 用双标志位交替（我们用 set）
    //     MarkRootObjectsAsReachable → 遍历 GRoots + KeepFlags
    //     PerformReachabilityAnalysis → 调 AddReferencedObjects 递归
    // ------------------------------------------------------------------

    std::unordered_set<UObject*> Reachable;
    FReferenceCollector Collector;

    // 1b) 收集所有根对象
    for (size_t i = 0; i < Items.size(); ++i)
    {
        UObject* Obj = Items[i].Object;
        if (!Obj) continue;

        bool bIsRoot = Obj->HasAnyFlags(
            (EObjectFlags)(RF_ClassDefaultObject | RF_RootSet));

        if (bIsRoot)
        {
            if (Reachable.insert(Obj).second)
            {
                std::cout << "[GC]  root   #" << Obj->GetUniqueID()
                          << "  " << Obj->GetClass()->GetClassName()
                          << " '" << Obj->GetName() << "'"
                          << (Obj->HasAnyFlags(RF_ClassDefaultObject) ? " [CDO]" : "")
                          << (Obj->HasAnyFlags(RF_RootSet) ? " [RootSet]" : "")
                          << "\n";
                Collector.AddReference(Obj);
            }
        }
    }

    // 1c) BFS 递归追踪引用
    //   从 Collector 的待处理队列取对象 → 调 AddReferencedObjects →
    //   新发现的引用加入队列 → 直到队列空
    while (!Collector.GetPendingObjects().empty())
    {
        std::vector<UObject*> Batch = Collector.GetPendingObjects();
        Collector.ClearPending();

        for (UObject* Obj : Batch)
        {
            Obj->AddReferencedObjects(Collector);

            // 把新发现的引用标记为可达
            std::vector<UObject*> NewRefs = Collector.GetPendingObjects();
            Collector.ClearPending();
            for (UObject* Ref : NewRefs)
            {
                if (Ref && Reachable.insert(Ref).second)
                {
                    std::cout << "[GC]  mark   #" << Ref->GetUniqueID()
                              << "  " << Ref->GetClass()->GetClassName()
                              << " '" << Ref->GetName() << "'"
                              << "  <- referenced by '" << Obj->GetName() << "'\n";
                    Collector.AddReference(Ref);
                }
            }
        }
    }

    std::cout << "[GC]  reachable=" << Reachable.size()
              << "  total_live=" << GUObjectArray.GetNumLiveObjects() << "\n";

    // ------------------------------------------------------------------
    // Phase 2: Sweep（清扫）
    // ------------------------------------------------------------------
    //   遍历 GUObjectArray，凡是活着但不在 Reachable 集合里的 → 回收。
    //
    //   对应 UE 真版：
    //     GatherUnreachableObjects → 收集不可达对象列表
    //     UnhashUnreachableObjects → 调 BeginDestroy
    //     IncrementalDestroyGarbage → 调 FinishDestroy + 析构 + 释放内存
    //
    //   我们简化为直接 delete（析构函数会自动调 GUObjectArray.FreeUObjectIndex）。
    //   ⚠️ 遍历期间 delete 会修改 GUObjectArray（FreeUObjectIndex），所以先收集
    //      待删除列表，再统一删。
    // ------------------------------------------------------------------

    std::vector<UObject*> Garbage;
    for (size_t i = 0; i < Items.size(); ++i)
    {
        UObject* Obj = Items[i].Object;
        if (!Obj) continue;

        if (Reachable.find(Obj) == Reachable.end())
        {
            std::cout << "[GC]  sweep  #" << Obj->GetUniqueID()
                      << "  " << Obj->GetClass()->GetClassName()
                      << " '" << Obj->GetName() << "'\n";
            Garbage.push_back(Obj);
        }
    }

    for (UObject* Obj : Garbage)
    {
        delete Obj;
    }

    std::cout << "[GC]  collected=" << Garbage.size()
              << "  remaining=" << GUObjectArray.GetNumLiveObjects()
              << "\n[GC] ===== CollectGarbage END =====\n\n";

    return (int32_t)Garbage.size();
}
