// ============================================================================
//  MiniUObject - Step 3: 全局对象表实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Private/UObject/UObjectArray.cpp
// ============================================================================

#include "UObjectArray.h"
#include "UObject.h"

#include <iostream>

// ----------------------------------------------------------------------------
// 全局单例定义
//   - UE 真实版本是 extern + 在 .cpp 里定义
//   - 这是文件级 static 的反例 —— UE 故意暴露成全局，方便整个引擎访问
// ----------------------------------------------------------------------------
FUObjectArray GUObjectArray;

// ----------------------------------------------------------------------------
// AllocateUObjectIndex —— 把对象登记到表里
// ----------------------------------------------------------------------------
int32_t FUObjectArray::AllocateUObjectIndex(UObject* Object)
{
    int32_t Index = -1;

    if (!FreeIndices.empty())
    {
        // 优先复用回收槽
        Index = FreeIndices.back();
        FreeIndices.pop_back();
        Objects[Index].Object = Object;
    }
    else
    {
        // 没空槽就追加
        Index = (int32_t)Objects.size();
        Objects.push_back(FUObjectItem{ Object });
    }
    return Index;
}

// ----------------------------------------------------------------------------
// FreeUObjectIndex —— 注销对象
// ----------------------------------------------------------------------------
void FUObjectArray::FreeUObjectIndex(UObject* Object)
{
    if (!Object) return;

    const int32_t Index = Object->GetUniqueID();

    // 边界 + 一致性检查
    if (Index < 0 || Index >= (int32_t)Objects.size())
    {
        std::cerr << "[GUObjectArray] FreeUObjectIndex: invalid index " << Index << "\n";
        return;
    }
    if (Objects[Index].Object != Object)
    {
        std::cerr << "[GUObjectArray] FreeUObjectIndex: index " << Index
                  << " mismatch (slot has different object)\n";
        return;
    }

    Objects[Index].Object = nullptr;
    FreeIndices.push_back(Index);
}

// ----------------------------------------------------------------------------
// 查询
// ----------------------------------------------------------------------------
UObject* FUObjectArray::IndexToObject(int32_t Index) const
{
    if (Index < 0 || Index >= (int32_t)Objects.size())
    {
        return nullptr;
    }
    return Objects[Index].Object;
}

int32_t FUObjectArray::GetNumLiveObjects() const
{
    int32_t Count = 0;
    for (const auto& Item : Objects)
    {
        if (Item.Object) ++Count;
    }
    return Count;
}

// ----------------------------------------------------------------------------
// FindObjectByName（Step 7）—— 反序列化时把"对象名字"解析回指针
//   线性扫描就够（学习项目对象数极少）。真版用名字哈希表 + 包隔离做到 O(1)。
//   需要 GetName()，所以依赖下面 #include "UObject.h"（文件顶部已 include）。
// ----------------------------------------------------------------------------
UObject* FUObjectArray::FindObjectByName(const std::string& Name) const
{
    for (const auto& Item : Objects)
    {
        if (Item.Object && Item.Object->GetName() == Name)
        {
            return Item.Object;
        }
    }
    return nullptr;
}

// ----------------------------------------------------------------------------
// 调试：打印所有活着的对象
//   注意 #include <UObject.h> + <UClass.h> 才能调 GetClass()/GetClassName()
// ----------------------------------------------------------------------------
#include "UClass.h"

void FUObjectArray::DumpAllObjects() const
{
    std::cout << "[GUObjectArray] Live=" << GetNumLiveObjects()
              << " / Total slots=" << Objects.size()
              << " / FreeSlots=" << FreeIndices.size() << "\n";

    for (size_t i = 0; i < Objects.size(); ++i)
    {
        const FUObjectItem& Item = Objects[i];
        if (Item.Object)
        {
            std::cout << "  [#" << i << "] "
                      << (Item.Object->GetClass() ? Item.Object->GetClass()->GetClassName() : "<no-class>")
                      << " '" << Item.Object->GetName() << "'\n";
        }
        else
        {
            std::cout << "  [#" << i << "] <empty>\n";
        }
    }
}
