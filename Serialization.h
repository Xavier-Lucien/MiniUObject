#pragma once

// ============================================================================
//  MiniUObject - Step 7: 反射驱动序列化（FArchive）
// ----------------------------------------------------------------------------
//  核心问题：怎么把一个对象的字段值存到磁盘 / 网络，之后再读回来？
//
//  对应 UE 源码：
//      Public/Serialization/Archive.h        —— class FArchive（抽象基类）
//      Public/Serialization/MemoryWriter.h    —— FMemoryWriter（存到内存）
//      Public/Serialization/MemoryReader.h    —— FMemoryReader（从内存读）
//      Private/UObject/Obj.cpp                —— UObject::Serialize
//      Private/UObject/UnrealType.cpp         —— FProperty::SerializeItem
//
//  ============================================================================
//  ✦ FArchive 最反直觉、也最精妙的设计：【一套代码同时干"存"和"读"】
//
//      一般人第一反应是写两套函数：Save(obj) 和 Load(obj)。UE 不这么干。
//      FArchive 用一个【方向无关】的运算符 << 同时表达两件事：
//
//          Ar << Value;
//
//      - 如果 Ar 是【存档（Saving）】：把 Value 的字节【写进】Ar
//      - 如果 Ar 是【读档（Loading）】：从 Ar 把字节【读进】Value
//
//      于是 UObject::Serialize 只写一遍，存和读复用同一段遍历逻辑 ——
//      永远不会出现"存的字段顺序和读的顺序对不上"这种经典 bug。
//
//      方向由具体的 Archive 子类决定：
//          FMemoryWriter::IsSaving()  == true   →  << 往 buffer 追加字节
//          FMemoryReader::IsLoading() == true   →  << 从 buffer 取出字节
//
//  ✦ 一切的地基：一个字节原语 Serialize(void*, int64)
//
//      所有 operator<< 最终都调到这一个纯虚函数：
//          virtual void Serialize(void* Data, int64_t Length) = 0;
//      - Writer 实现：把 [Data, Data+Length) 这段字节 append 到 vector
//      - Reader 实现：从 buffer 当前游标处 copy Length 字节到 Data，游标前进
//
//      int / float 这种定长 POD 直接 Serialize(&v, sizeof v)；
//      string 这种变长的，先写一个 int32 长度，再写 Length 个字符字节。
//
//  ✦ 我们对 UE 真版的简化：
//      ✗ 不做字节序（endianness）转换 —— 假设存读在同一架构
//      ✗ 不做版本号（FArchive::CustomVer / UEVersion）—— 不考虑格式演进
//      ✗ 不做 import/export 表 —— 对象引用用"按名字查 GUObjectArray"代替
//                                  （真版用 FPackageIndex 指向 import/export 表）
//      ✓ 只保留 "对称 << + 字节原语 Serialize + 反射遍历字段" 三件事
// ============================================================================

#include <cstdint>
#include <vector>
#include <string>

#include "CoreUObjectAPI.h"   // Step 10：COREUOBJECT_API

// ----------------------------------------------------------------------------
// FArchive —— 序列化抽象基类
//
//   对应 UE：Archive.h 里的 class FArchive。UE 真版有上百个虚函数和状态位，
//   我们只取最本质的：方向标志 + 字节原语 + 三个 operator<< 积木。
// ----------------------------------------------------------------------------
class COREUOBJECT_API FArchive
{
public:
    virtual ~FArchive() = default;

    // 方向查询 —— 对应 UE 的 ArIsLoading / ArIsSaving 位标志
    bool IsLoading() const { return bIsLoading; }
    bool IsSaving()  const { return !bIsLoading; }

    // ------------------------------------------------------------------
    // ★ 字节原语 —— 整个序列化体系唯一的纯虚函数。
    //   Writer：把 Length 字节从 Data 写入底层存储
    //   Reader：从底层存储读 Length 字节填进 Data
    //   对应 UE：Archive.h  virtual void Serialize(void* V, int64 Length)
    // ------------------------------------------------------------------
    virtual void Serialize(void* Data, int64_t Length) = 0;

    // ------------------------------------------------------------------
    // operator<< 积木 —— 方向对称
    //   定长 POD（int/float）：直接 Serialize 它的字节。
    //   变长 string：先 << 长度（复用 int32 重载），读时按长度 resize 再读字符。
    //   对应 UE：Archive.h 里一大堆 friend operator<<(FArchive&, T&)
    // ------------------------------------------------------------------
    FArchive& operator<<(int32_t& Value);
    FArchive& operator<<(float& Value);
    FArchive& operator<<(std::string& Value);

protected:
    // 子类构造时设定方向：Writer 设 false，Reader 设 true。
    bool bIsLoading = false;
};

// ----------------------------------------------------------------------------
// FMemoryWriter —— 把字节写进一块内存 buffer（IsSaving）
//
//   对应 UE：MemoryWriter.h  class FMemoryWriter : public FMemoryArchive
//   真版写进 TArray<uint8>&，我们写进自己持有的 std::vector<uint8_t>。
// ----------------------------------------------------------------------------
class COREUOBJECT_API FMemoryWriter : public FArchive
{
public:
    FMemoryWriter() { bIsLoading = false; }

    void Serialize(void* Data, int64_t Length) override;

    const std::vector<uint8_t>& GetBytes() const { return Bytes; }

private:
    std::vector<uint8_t> Bytes;
};

// ----------------------------------------------------------------------------
// FMemoryReader —— 从一块内存 buffer 顺序读字节（IsLoading）
//
//   对应 UE：MemoryReader.h  class FMemoryReader : public FMemoryArchive
//   持有 buffer 的 const 引用 + 一个游标 Pos，每次 Serialize 前进游标。
// ----------------------------------------------------------------------------
class COREUOBJECT_API FMemoryReader : public FArchive
{
public:
    explicit FMemoryReader(const std::vector<uint8_t>& InBytes)
        : Bytes(InBytes)
    {
        bIsLoading = true;
    }

    void Serialize(void* Data, int64_t Length) override;

    size_t Tell() const { return Pos; }
    bool   AtEnd() const { return Pos >= Bytes.size(); }

private:
    const std::vector<uint8_t>& Bytes;
    size_t                      Pos = 0;   // 读游标
};
