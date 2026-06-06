#pragma once

// ============================================================================
//  MiniUObject - Step 3: UObject（接入 GUObjectArray）
// ----------------------------------------------------------------------------
//  Step 3 的改动：
//    + InternalIndex 改由 GUObjectArray 分配（构造时登记，析构时注销）
//    - 删除手写的 AllocateInternalIndex（被 GUObjectArray 取代）
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Object.h
// ============================================================================

#include <string>
#include <cstdint>

class UClass;

class UObject
{
public:
    static UClass* StaticClass();

    UObject(const std::string& InName = "None", UClass* InClass = nullptr);

    virtual ~UObject();

    UObject(const UObject&) = delete;
    UObject& operator=(const UObject&) = delete;

    const std::string& GetName()     const { return NamePrivate; }
    UClass*            GetClass()    const { return ClassPrivate; }
    int32_t            GetUniqueID() const { return InternalIndex; }

    bool IsA(const UClass* SomeClass) const;

    virtual void DumpObject() const;

protected:
    int32_t      InternalIndex;
    UClass*      ClassPrivate;
    std::string  NamePrivate;
};
