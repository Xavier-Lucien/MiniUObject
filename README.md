# MiniUObject

一个**一步一步从零实现 UE UObject 系统**的学习项目。
每个 commit 对应学习路线上的一个 Step，可以按 commit 顺序读，也可以 checkout 到任意一步。

## 学习路线

| Step | 主题 | 学到的概念 |
|------|------|-----------|
| 1 | 最小 UObject 基类 | 对象身份（Name / Index / Class）|
| 2 | UClass 类型元数据 | 类型即对象（metaclass）|
| 3 | 静态注册器 + UCLASS 宏 | UE 启动期的 `Z_Construct_*` 机制 |
| 4 | NewObject + GUObjectArray | 对象工厂 + 全局对象表 |
| 5 | FProperty 属性反射 | UPROPERTY 的本质 |
| 6 | ClassDefaultObject (CDO) | 默认值的来源 |
| 7 | 简易 GC（Mark & Sweep）| UE GC 的核心思想 |
| 8 | 基于反射的序列化（FArchive）| 反射与序列化的耦合 |

## 编译运行

```bash
g++ -std=c++17 main.cpp UObject.cpp -o main.exe
./main.exe
```

(后续 Step 加入新的 .cpp 后，把它们也加到编译命令里。)

## 设计原则

- **每一步都能编译运行**，不会出现"中间状态"。
- **命名风格故意贴近 UE 源码**（`ClassPrivate` / `NamePrivate` / `InternalIndex` 等），方便对照阅读 `Engine/Source/Runtime/CoreUObject/`。
- **简化但不歪曲**：用 `std::string` 替代 `FName`、用裸指针替代 `TObjectPtr`，但核心机制（反射、CDO、GC、序列化）和 UE 原版保持同构。
