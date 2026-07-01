#pragma once

// ============================================================================
//  MiniUObject - Step 9: 宏包装（UCLASS / GENERATED_BODY）
// ----------------------------------------------------------------------------
//  到 Step 8 为止，写一个新的 UObject 派生类要【全手写】三坨样板：
//
//      (1) StaticClass()   —— magic static 构造 UClass + 注入 ClassConstructor
//      (2) 两条构造函数     —— 普通对象路径 + CDO 路径，且要记得在尾部
//                            `ClassPrivate = StaticClass()` 纠正被基类钉死的类型
//      (3) 属性注册         —— 每个字段一行 AddProperty(new FXxx(name, offsetof(...)))
//
//  这些代码【纯机械、逐类重复、极易写错】（尤其是坑 (2) 的 ClassPrivate 纠正，
//  忘一次就静默出错）。本步用宏把它们包起来 —— 这正是 UE 的 UCLASS /
//  GENERATED_BODY 在做的事。
//
//  ★ 本步最重要的认知（也是 README 一直强调的"先看清裸机制再加宏"的收获）：
//
//    宏能消除的，只有【声明/定义样板】这种"你写了一遍就知道怎么写第二遍"的东西。
//    宏【无法】做到的一件事是："枚举一个 C++ 类有哪些成员字段" —— 预处理器
//    看不见类型结构。所以属性注册这一步，UE 真版靠的是【UnrealHeaderTool(UHT)】
//    这个独立的代码生成器：它在编译前扫描你的 .h，为每个 UPROPERTY 生成
//    真正的注册代码，落到 XXX.generated.cpp 里。
//
//    我们没有 UHT，所以把"UHT 本该生成的注册代码"用 BEGIN_CLASS / ADD_PROPERTY
//    / END_CLASS 半自动地【手写在文件作用域】—— 它就是 .generated.cpp 的
//    极简替身。看清这一点，就真正理解了"UCLASS 宏 + UHT"这套组合到底各自
//    负责哪一半。
//
//  对应 UE 源码：
//      Engine/Source/Runtime/CoreUObject/Public/UObject/ObjectMacros.h
//          - #define UCLASS(...)            （标记宏，展开近乎为空，喂给 UHT）
//          - #define UPROPERTY(...)         （同上）
//          - #define UFUNCTION(...)         （同上）
//          - #define GENERATED_BODY(...)    （展开成 CURRENT_FILE_ID##_##LINE##_GENERATED_BODY，
//                                           最终由 UHT 生成的 .generated.h 里的宏兑现）
//          - DECLARE_CLASS(...)             （typedef Super/ThisClass + StaticClass 等）
//      UHT 生成物（对照我们的 BEGIN_CLASS/END_CLASS）：
//          - XXX.generated.cpp 里的 Z_Construct_UClass_XXX（构造 UClass、注册 FProperty）
//          - IMPLEMENT_CLASS 宏
// ============================================================================

#include "UObject.h"     // UObject / EObjectFlags / RF_*
#include "UClass.h"      // UClass / MakeDefaultClassConstructor<T>
#include "FProperty.h"   // FIntProperty 等（ADD_PROPERTY 里 new 出来）
#include "UFunction.h"   // 便于在 BEGIN_CLASS/END_CLASS 之间手写函数注册

#include <cstddef>       // offsetof
#include <string>

// ============================================================================
//  标记宏 —— UCLASS / UPROPERTY / UFUNCTION
// ----------------------------------------------------------------------------
//  在【真实 UE】里，这三个宏展开后【几乎是空的】。它们的唯一作用是给
//  UnrealHeaderTool 一个可被文本扫描的锚点：UHT 逐行读你的 .h，看到
//  `UPROPERTY(EditAnywhere, BlueprintReadWrite)` 就知道"下一行那个成员要生成
//  反射注册代码"，并把括号里的说明符（EditAnywhere 等）解析成元数据。
//
//  → 结论：这些宏不产生任何运行期代码，纯粹是"给工具看的注释"。
//    我们没有 UHT，所以把它们定义成【真·空宏】，仅用于让示例代码"长得像 UE"，
//    并时刻提醒读者："真正的注册不在这里，在下面的 BEGIN_CLASS 块里"。
//
//  用可变参数 (...) 是为了吃掉括号里任意多的说明符：UPROPERTY(EditAnywhere)、
//  UFUNCTION(BlueprintCallable, Category="Combat") 都能原样写、原样被忽略。
// ============================================================================
#define UCLASS(...)
#define UPROPERTY(...)
#define UFUNCTION(...)

// ============================================================================
//  GENERATED_BODY(TClass, TSuperClass) —— 塞进 class 体的样板声明
// ----------------------------------------------------------------------------
//  放置位置：紧跟在 `class AXxx : public ASuper {` 之后（和 UE 一样）。
//
//  它一次性生成过去要手写的东西：
//
//    typedef TClass ThisClass; typedef TSuperClass Super;
//        —— UE 的 DECLARE_CLASS 也生成这两个 typedef。有了 Super，派生类里
//           调父类实现能写 `Super::Serialize(Ar)`，不用重复类名；ADD_PROPERTY
//           里也靠 ThisClass 求 offsetof。
//
//    static UClass* StaticClass();
//        —— 只声明，定义交给文件作用域的 BEGIN_CLASS/END_CLASS（对应 UHT 生成物）。
//           这样 magic static + 属性注册可以离开头文件、集中在一处，更贴近 UE
//           "声明在 .h、注册代码在 .generated.cpp" 的分工。
//
//    两条构造函数：
//      (a) 普通对象路径 explicit TClass(const std::string& InName = "TClass")
//          ★ 关键修复：直接把【本类的 StaticClass()】沿三参构造链一路传到
//            UObject，让 ClassPrivate 从一开始就是正确的最派生类型 —— 
//            这【系统性根治】了 README「已知差异」第 2 行那个
//            "ClassPrivate 被基类 ctor 钉死、要在每个子类尾部手动纠正" 的坑。
//            以前手写时漏写一次 `ClassPrivate = StaticClass()` 就静默出错；
//            现在宏统一生成，想漏都漏不掉。
//      (b) CDO 路径 TClass(InName, UClass* InClass, EObjectFlags InFlags)
//          —— 供 MakeDefaultClassConstructor<TClass> 造 CDO 时走，把
//             (Class, Name, Flags) 透传给 Super，最终落到 UObject 的 CDO ctor。
//
//  ⚠️ 为什么 GENERATED_BODY 要显式传 (TClass, TSuperClass) 两个参数，而真 UE 的
//     GENERATED_BODY() 是【无参】的？—— 因为真 UE 的 UHT 在生成 .generated.h 时
//     已经知道"当前类叫什么、父类是谁"，能把类名填进生成代码；我们没有 UHT，
//     预处理器不认识"当前类名"，只能靠手动传参补上这一信息。这正是"有没有
//     代码生成器"带来的最直观差异。
//
//  访问级别：宏以 public: 开头声明这些成员，并以 public: 收尾 —— 让紧跟其后的
//            用户成员（UPROPERTY 字段）默认处于 public，符合示例代码习惯，也和
//            UE GENERATED_BODY 之后默认 public 的观感一致。
// ============================================================================
#define GENERATED_BODY(TClass, TSuperClass)                                     \
public:                                                                         \
    typedef TClass      ThisClass;                                              \
    typedef TSuperClass Super;                                                  \
                                                                                \
    /* 反射入口：定义见文件作用域的 BEGIN_CLASS/END_CLASS（≈ UHT 生成物） */    \
    static UClass* StaticClass();                                               \
                                                                                \
    /* (a) 普通对象构造路径：本类 StaticClass() 沿三参链传底，ClassPrivate 一次到位 */ \
    explicit TClass(const std::string& InName = #TClass)                        \
        : Super(InName, StaticClass(), RF_NoFlags)                              \
    {}                                                                          \
                                                                                \
    /* (b) CDO / 显式类构造路径：透传 (Name, Class, Flags) 给 Super */          \
    TClass(const std::string& InName, UClass* InClass, EObjectFlags InFlags)    \
        : Super(InName, InClass, InFlags)                                       \
    {}                                                                          \
public:

// ============================================================================
//  BEGIN_CLASS / ADD_PROPERTY / END_CLASS —— "UHT 生成物"的手写替身
// ----------------------------------------------------------------------------
//  放置位置：类定义【之后】的文件作用域（.cpp，或本项目的 main.cpp 里）。
//  它展开出 TClass::StaticClass() 的完整定义，等价于 UE 的
//  Z_Construct_UClass_TClass（构造 UClass 单例 + 注册所有 FProperty）。
//
//  结构（和过去 main.cpp 手写的 StaticClass 逐字对应）：
//
//      UClass* TClass::StaticClass()
//      {
//          // magic static：全程序唯一、懒构造、线程安全（见 UObject.cpp 长注释）
//          static UClass Instance("TClass", Super::StaticClass(),
//                                 &MakeDefaultClassConstructor<TClass>);
//
//          // 首次调用时跑一次属性/函数注册（同样用 magic static 保证只跑一次）
//          static bool bReflectionInited = [&]() -> bool {
//              using ThisClass = TClass;          // 给 ADD_PROPERTY 的 offsetof 用
//              ... ADD_PROPERTY / 手写 AddFunction ...
//              return true;
//          }();
//          return &Instance;
//      }
//
//  ADD_PROPERTY(FPropertyType, FieldName)
//      展开成 Instance.AddProperty(new FPropertyType("FieldName",
//                                     offsetof(ThisClass, FieldName)));
//      —— 把过去那行又长又容易写错（字段名字符串 / offsetof 的类和字段要一致）
//         的注册代码压成"类型 + 字段名"两个 token，读起来接近声明式。
//
//  ⚠️ 函数注册（UFunction + AddParam + BindNative/BindScript）没有对应的
//     ADD_xxx 糖：因为函数的实现体是【真业务逻辑的 lambda】，不是样板 ——
//     宏不该、也无法代劳。所以在 BEGIN_CLASS 和 END_CLASS 之间，你可以像以前
//     一样【直接手写】`Instance.AddFunction(...)`（那段就是普通 C++，能访问到
//     捕获进来的 Instance）。这体现了"宏只吃样板，不吃逻辑"的边界。
//
//  注意 (void)sizeof(ThisClass);：当一个类没有任何 ADD_PROPERTY（如空的 AActor）
//  时，`using ThisClass` 会触发 -Wunused-local-typedef 告警；用一次 sizeof
//  把它"用掉"，保持 -Wall -Wextra 零告警。
// ============================================================================
#define BEGIN_CLASS(TClass, TSuperClass)                                        \
    UClass* TClass::StaticClass()                                               \
    {                                                                           \
        static UClass Instance(#TClass,                                         \
                               TSuperClass::StaticClass(),                      \
                               &MakeDefaultClassConstructor<TClass>);           \
        static bool bReflectionInited = [&]() -> bool                           \
        {                                                                       \
            using ThisClass = TClass;                                           \
            (void)sizeof(ThisClass);

#define ADD_PROPERTY(FPropertyType, FieldName)                                  \
            Instance.AddProperty(                                               \
                new FPropertyType(#FieldName,                                   \
                                  offsetof(ThisClass, FieldName)));

#define END_CLASS()                                                             \
            return true;                                                        \
        }();                                                                    \
        (void)bReflectionInited;                                                \
        return &Instance;                                                       \
    }
