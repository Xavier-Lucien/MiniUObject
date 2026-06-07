#pragma once

// ============================================================================
//  MiniUObject - Step 4: UClass 类型元数据（加属性表）
// ----------------------------------------------------------------------------
//  Step 2 引入：让"类"成为运行期可访问的对象 —— "类型即数据 (Type-as-Data)"
//  Step 4 加上：UClass 能保存自己有哪些字段（FProperty 列表）
//
//  对应 UE 源码：Engine/Source/Runtime/CoreUObject/Public/UObject/Class.h
//
//  当前 UClass 关心 4 件事：
//      1) 类名             —— ClassName
//      2) 父类指针         —— SuperClass（链式向上构成继承树）
//      3) 类型判断 IsChildOf —— GC / 反射 / 蓝图 都要用
//      4) 属性列表         —— Properties（Step 4 新增；只存自己声明的，
//                              父类的靠 SuperClass 链向上递归找）
//
//  暂未实现（留给后续步骤）：
//      - 不继承 UObject     （后续 Step；要 GUObjectArray + 启动期回填配合）
//      - 不存对象大小       （Step 5 CDO 用）
//      - 不存 CDO          （Step 5）
//      - 不存构造函数指针   （后续 Step）
//
// ⚠️ 关于"UClass 应该继承 UObject" 这件事：
//
//  真实 UE 的继承关系是：
//      UClass : UStruct : UField : UObject
//  我们故意让 UClass 不继承 UObject，原因是 UClass-继承-UObject
//  会引发经典的鸡生蛋问题：
//
//      "UClass 实例本身的 ClassPrivate 应该指向哪？" → 指向 UClass 自己
//      "构造一个 UObject 时要去 GUObjectArray 登记" → GUObjectArray 还没有
//
//  UE 自己的解法是：
//      1) GUObjectArray 先就位（我们 Step 3 已做）
//      2) 用特殊构造路径硬塞 UObject/UField/UStruct/UClass 的 UClass 实例
//      3) 启动期"回填" ClassPrivate（UClass 自己的 ClassPrivate 指向自己！）
//
//  我们计划在后续单独的小步里完成这个修复。在那之前，把 UClass 当作
//  "独立的元数据容器"理解就行。
// ============================================================================

#include <string>
#include <vector>

class FProperty;   // Step 4：前置声明，避免循环 include

// ============================================================================
//  UClass —— "类的描述对象"（类型即数据）
// ----------------------------------------------------------------------------
//  ⚠️ 把两件事彻底分开，否则永远绕不出来：
//
//    (a) 这里写的 `class UClass { ... }` 是【一个 C++ 类型】。
//        整个程序里只有这一个 UClass 类型 —— 它本身就是一段 C++ 代码而已。
//
//    (b) 当 AActor::StaticClass() / APawn::StaticClass() 被调用时，
//        每个用户类都会在自己的函数内通过 `static UClass Instance(...)`
//        构造出【一个 UClass 实例】 —— 每个用户类各拥有【一个】这种实例，
//        全程序唯一、地址永不变。
//
//    简言之：
//        UClass（类型，1 个） → 用 C++ 写出来的"类型描述容器"
//        UClass 实例（很多个） → 每个用户类对应 1 个，用来代表"这个用户类"
//
//  类比：
//        Java：    `Class<?>`（类型）  ↔  `MyService.class`（实例，每个类 1 个）
//        Python：  `type`（类型）      ↔  `type(my_obj)` 返回的对象（每个类 1 个）
//        C# / Go： `Type`              ↔  `typeof(MyClass) / reflect.TypeOf(...)`
//        UE：      `UClass`            ↔  `UMyActor::StaticClass()` 返回的指针
//
//  → 反射系统的"身份机制"全部建立在【UClass 实例的指针地址】上：
//        IsA / IsChildOf / Cast 都是【指针比较】，不比较 ClassName 字符串。
//        ClassName 只是给人看的标签。
//
//  → 想看清"为什么每个用户类对应一个【独立】的 UClass 实例"，
//    去看 UObject.cpp::StaticClass() 的注释（讲 magic static slot 机制）
//    和 main.cpp 中的 ASCII 内存图（直观看到 slot_O / slot_A / slot_P 三块独立内存）。
// ============================================================================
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
    // 析构：把这个 UClass 拥有的 FProperty* 全部 delete
    //   ⚠️ 因为 UClass 实例几乎都活在 magic static 里（StaticClass()），
    //      析构会发生在程序退出阶段，可能晚于 GUObjectArray 等其它静态对象。
    //      Step 4 这里只关心"内存不泄漏"，不假设析构顺序。
    // ------------------------------------------------------------------
    ~UClass();

    // UClass 拥有 FProperty*，必须禁用拷贝避免双重 delete
    UClass(const UClass&) = delete;
    UClass& operator=(const UClass&) = delete;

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

    // ------------------------------------------------------------------
    // Step 4: 属性元数据
    //
    //   设计要点：
    //     - AddProperty 取得 FProperty 的所有权，UClass 析构时统一 delete
    //     - GetProperties 只返回【这个类自己声明】的属性。父类的属性
    //       要遍历的话，从 SuperClass 链一路向上自己处理
    //       （UObject::DumpPropertiesRecursive 演示了这种递归遍历）
    //     - FindProperty 会自动沿 SuperClass 链向上找——这跟 UE 真实
    //       FindFieldChecked 的语义一致（"按名字找字段"应该看到完整继承）
    // ------------------------------------------------------------------
    void                              AddProperty(FProperty* Prop);
    FProperty*                        FindProperty(const std::string& InName) const;
    const std::vector<FProperty*>&    GetProperties() const { return Properties; }

private:
    std::string             ClassName;
    UClass*                 SuperClass;   // nullptr 表示顶层（UObject 自己）
    std::vector<FProperty*> Properties;   // Step 4 新增；UClass 拥有这些指针
};
