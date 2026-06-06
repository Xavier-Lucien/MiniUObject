#pragma once

// ============================================================================
//  MiniUObject - Step 2: UClass 类型元数据
// ----------------------------------------------------------------------------
//  目标：让"类"成为运行期可访问的对象 —— "类型即数据 (Type-as-Data)"
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Class.h
//
//  Step 2 的 UClass 极简版只关心 3 件事：
//      1) 类名             —— ClassName
//      2) 父类指针         —— SuperClass（链式向上构成继承树）
//      3) 类型判断 IsChildOf —— GC / 反射 / 蓝图 都要用
//
//  暂未实现（留给后续步骤）：
//      - 不继承 UObject     （Step 4 GUObjectArray 就绪后才让它继承）
//      - 不存对象大小       （Step 4 NewObject 才需要）
//      - 不存属性列表       （Step 5 FProperty）
//      - 不存 CDO          （Step 6）
//      - 不存构造函数指针   （Step 4）
//
// ⚠️ 关于"UClass 应该继承 UObject" 这件事：
//
//  真实 UE 的继承关系是：
//      UClass : UStruct : UField : UObject
//  我们 Step 2 故意让 UClass 不继承 UObject，原因是 UClass-继承-UObject
//  会引发经典的鸡生蛋问题：
//
//      "UClass 实例本身的 ClassPrivate 应该指向哪？" → 指向 UClass 自己
//      "构造一个 UObject 时要去 GUObjectArray 登记" → GUObjectArray 还没有
//
//  UE 自己的解法是：
//      1) GUObjectArray 先就位
//      2) 用特殊构造路径硬塞 UObject/UField/UStruct/UClass 的 UClass 实例
//      3) 启动期"回填" ClassPrivate（UClass 自己的 ClassPrivate 指向自己！）
//
//  我们在 Step 4 GUObjectArray 就绪后，再让 UClass 真正继承 UObject。
//  在那之前，把 UClass 当作"独立的元数据容器"理解就行。
// ============================================================================

#include <string>

class UClass
{
public:
    // ------------------------------------------------------------------
    // 构造：每个类的 StaticClass() 在第一次调用时构造一个 UClass
    //   - InClassName : 类名字符串
    //   - InSuperClass: 父类的 UClass*（顶层 UObject 传 nullptr）
    // ------------------------------------------------------------------
    UClass(const std::string& InClassName, UClass* InSuperClass);

    // ------------------------------------------------------------------
    // 元信息访问器
    // ------------------------------------------------------------------
    const std::string& GetClassName()  const { return ClassName; }
    UClass*            GetSuperClass() const { return SuperClass; }

    // ------------------------------------------------------------------
    // IsChildOf —— 沿 SuperClass 链向上比对
    //   APawn::StaticClass()->IsChildOf(UObject::StaticClass()) == true
    //   UObject::StaticClass()->IsChildOf(APawn::StaticClass()) == false
    //
    //   这是 UE 里 IsA / Cast / GC reachability 的基石。
    // ------------------------------------------------------------------
    bool IsChildOf(const UClass* Other) const;

    // 调试：打印继承链 "Pawn <- Actor <- Object"
    void DumpInheritance() const;

private:
    std::string ClassName;
    UClass*     SuperClass;   // nullptr 表示顶层（UObject 自己）
};
