# DiskMan

Windows 10 / 11 专业磁盘空间分析与安全清理工具。

当前版本 0.1.0（开发中）：实现了只读本地盘符枚举、容量统计、
Qt Quick 磁盘概览及卷详情源代码。尚未实现文件扫描与删除功能。

## 编译

要求：Windows x64、CMake 3.25+、支持 C++20 的 MSVC。
桌面程序额外要求 Qt 6.8+（MSVC x64，含 Qt Quick / Quick Controls /
Concurrent）。从 Visual Studio x64 开发者终端执行：

```powershell
cmake --preset core-msvc
cmake --build --preset core-msvc
ctest --preset core-msvc
.\build\core\diskman-cli.exe
```

将实际 Qt kit 路径传给 CMake：

```powershell
cmake --preset desktop-msvc -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64"
cmake --build --preset desktop-msvc
.\build\desktop\DiskMan.exe
```

Qt 路径仅为示例，以安装的版本为准。分发前用对应 kit 的 windeployqt
打包 Qt 运行时；确认 Qt 授权与第三方组件许可。

## 架构

- `src/core`：标准 C++ 数据模型和格式化，无 Qt 依赖。
- `src/platform/windows`：Win32 卷信息适配器。
- `apps/cli`：独立诊断程序。
- `apps/desktop`：Qt Quick 入口。
- `ui/models`：异步数据获取和 QML 数据模型。
- `ui/qml`：原创 Fluent 风格首页、卷详情、主题。
- `tests`：核心容量计算与本地卷枚举测试。

容量采用 IEC 单位（GiB、TiB）。按当前用户可见容量计算使用率，
同时单独提供卷剩余空间。网络驱动器暂不枚举；尚未涉及未挂载盘符的卷。

下一阶段：可取消的标准目录扫描、紧凑文件索引、目录聚合、空间分析视图。
