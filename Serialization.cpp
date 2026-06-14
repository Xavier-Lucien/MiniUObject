// ============================================================================
//  MiniUObject - Step 7: FArchive / FMemoryWriter / FMemoryReader 实现
// ----------------------------------------------------------------------------
//  对应 UE 源码：
//      Private/Serialization/MemoryWriter.cpp / MemoryReader 在头里 inline
//      Public/Serialization/Archive.h —— operator<< 系列
// ============================================================================

#include "Serialization.h"

#include <cstring>   // std::memcpy
#include <iostream>

// ============================================================================
//  FArchive::operator<< —— 方向对称的积木
// ----------------------------------------------------------------------------
//  注意这三个函数体里【没有任何 if (IsSaving)/(IsLoading) 分支】——
//  方向差异全部下沉到子类的 Serialize(void*, int64) 里。这正是 FArchive
//  设计的优雅之处：上层逻辑写一遍，存读都对。
// ============================================================================

FArchive& FArchive::operator<<(int32_t& Value)
{
    // 定长 4 字节：Writer 写出 Value 的字节，Reader 把字节读进 Value。
    Serialize(&Value, sizeof(Value));
    return *this;
}

FArchive& FArchive::operator<<(float& Value)
{
    Serialize(&Value, sizeof(Value));
    return *this;
}

FArchive& FArchive::operator<<(std::string& Value)
{
    // ------------------------------------------------------------------
    // 变长字符串：先存/读一个 int32 长度前缀，再处理 Length 个字符字节。
    //
    //   存：Len = 当前字符串长度 → 写出 Len → 写出 Len 个字符
    //   读：读出 Len → resize(Len) 腾出空间 → 读入 Len 个字符
    //
    //   `*this << Len` 复用上面的 int32 重载 —— 同一行存读都成立：
    //     Saving  : Len 是真实长度，被写进 buffer
    //     Loading : Len 从 buffer 读出，决定下面 resize 多少
    // ------------------------------------------------------------------
    int32_t Len = (int32_t)Value.size();
    *this << Len;

    if (IsLoading())
    {
        Value.resize((size_t)Len);
    }
    if (Len > 0)
    {
        // &Value[0] 在 C++11 起保证是连续可写缓冲区
        Serialize(&Value[0], Len);
    }
    return *this;
}

// ============================================================================
//  FMemoryWriter —— 往 vector 追加字节
// ============================================================================
void FMemoryWriter::Serialize(void* Data, int64_t Length)
{
    if (Length <= 0) return;

    const uint8_t* Src = static_cast<const uint8_t*>(Data);
    Bytes.insert(Bytes.end(), Src, Src + Length);
}

// ============================================================================
//  FMemoryReader —— 从 vector 顺序读字节
// ----------------------------------------------------------------------------
//  越界保护：读超过 buffer 尾部时报错并清零目标，避免读到垃圾内存。
//  真实 UE 用 ArIsError 标志 + SetError()；我们极简版打日志即可。
// ============================================================================
void FMemoryReader::Serialize(void* Data, int64_t Length)
{
    if (Length <= 0) return;

    if (Pos + (size_t)Length > Bytes.size())
    {
        std::cerr << "[FMemoryReader] read past end: need " << Length
                  << " bytes at pos " << Pos
                  << " but buffer size is " << Bytes.size() << "\n";
        std::memset(Data, 0, (size_t)Length);
        return;
    }

    std::memcpy(Data, Bytes.data() + Pos, (size_t)Length);
    Pos += (size_t)Length;
}
