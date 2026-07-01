#pragma once

// ============================================================================
//  MiniUObject - Step 3: 全局对象表 GUObjectArray
// ----------------------------------------------------------------------------
//  核心问题：UObject 区别于普通 C++ 类的最关键一点 ——
//          所有 UObject 实例在创建时都自动登记到一张全局表里。
//
//  这张表能解决：
//      1) GC 要遍历"所有活着的对象"——只需扫描这张表
//      2) 网络复制 / 序列化 用 InternalIndex 而不是裸指针引用对象（更稳定）
//      3) 编辑器的 "World Outliner / Object Browser" 直接展示这张表
//      4) 调试器的 "Find Object" 也是查这张表
//
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Public/UObject/UObjectArray.h
//          - struct FUObjectItem    （表中一项）
//          - class  FUObjectArray   （表本身）
//          - extern FUObjectArray GUObjectArray;   （全局单例）
//
//  我们简化：
//      ✗ UE 真实版有"位压缩"（ptr + flag 塞进一个 64 位字）
//      ✗ UE 真实版有 chunk 分块（千万级对象时减少内存碎片）
//      ✗ UE 真实版有 SerialNumber 防野指针
//      ✓ 我们只保留 "登记 / 注销 / 遍历" 三件事
// ============================================================================

#include <vector>
#include <cstdint>
#include <string>

#include "CoreUObjectAPI.h"   // Step 10：COREUOBJECT_API

class UObject;

// ----------------------------------------------------------------------------
// FUObjectItem —— 表中一项
//   真实 UE 还有 Flags/SerialNumber/ClusterRootIndex/RefCount 等字段，
//   我们暂时只放对象指针。Step 6 GC 时会加 Flags（RF_RootSet/RF_PendingKill）。
// ----------------------------------------------------------------------------
struct FUObjectItem
{
    UObject* Object = nullptr;   // nullptr 表示这个槽位是空的（已被回收）
};

// ----------------------------------------------------------------------------
// FUObjectArray —— 全局对象表
// ----------------------------------------------------------------------------
class COREUOBJECT_API FUObjectArray
{
public:
    // ------------------------------------------------------------------
    // AllocateUObjectIndex
    //   语义：为一个新构造的 UObject 分配 InternalIndex。
    //   策略：
    //     - 优先复用 FreeIndices 里的空槽（避免 vector 一直增长）
    //     - 没空槽就 push_back 到末尾
    // ------------------------------------------------------------------
    int32_t AllocateUObjectIndex(UObject* Object);

    // ------------------------------------------------------------------
    // FreeUObjectIndex
    //   语义：UObject 析构时调用，把它的槽位标记为空，并回收 InternalIndex。
    // ------------------------------------------------------------------
    void FreeUObjectIndex(UObject* Object);

    // ------------------------------------------------------------------
    // 查询
    // ------------------------------------------------------------------
    UObject* IndexToObject(int32_t Index) const;
    int32_t  GetObjectArrayNum() const { return (int32_t)Objects.size(); }
    int32_t  GetNumLiveObjects() const;   // 排除空槽

    // ------------------------------------------------------------------
    // FindObjectByName（Step 7 新增）—— 按名字查活对象
    //   序列化时 FObjectProperty 把引用存成对象名字；反序列化时用这个函数
    //   把名字解析回当前进程的指针。返回第一个匹配（名字不保证唯一）。
    //   对应 UE：StaticFindObject / 包加载期 import 解析（FLinkerLoad）。
    // ------------------------------------------------------------------
    UObject* FindObjectByName(const std::string& Name) const;

    // ------------------------------------------------------------------
    // 迭代 —— 暴露原 vector 给上层遍历用（Step 6 GC 会大量用）
    //   注意：这里返回 const&，调用方只能读不能改。
    // ------------------------------------------------------------------
    const std::vector<FUObjectItem>& GetItems() const { return Objects; }

    // 调试：打印所有活着的对象
    void DumpAllObjects() const;

private:
    std::vector<FUObjectItem> Objects;
    std::vector<int32_t>      FreeIndices;   // 回收待复用的索引
};

// ----------------------------------------------------------------------------
// 全局单例 —— 名字故意和 UE 保持一致
//   UE 里这是 extern，定义在 .cpp。我们也照做。
//
//   Step 10：★ 必须加 COREUOBJECT_API ★
//   这是全进程唯一的对象总表。若不导出，exe 侧会拿到自己的一份空表，
//   dll 造的对象和 exe 造的对象进两张不同的表，GC / 序列化全乱。
//   （见 CoreUObjectAPI.h 铁律 [1]。）
// ----------------------------------------------------------------------------
extern COREUOBJECT_API FUObjectArray GUObjectArray;
