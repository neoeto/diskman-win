# DiskMan

Windows 10 / 11 专业磁盘空间分析与安全清理工具。

当前版本 0.1.0（开发中）：实现了只读本地盘符枚举、容量统计、
Qt Quick 磁盘概览、卷详情及空间分析（多线程目录扫描、目录下钻、
Treemap、前 100 大文件）。尚未实现垃圾清理或删除功能。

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

### 本机 Qt MinGW 构建

Qt 6.12.1 / MinGW 15.1（本机安装于 D:/Qt）使用独立构建目录：

```powershell
$env:PATH = "D:\Qt\Tools\mingw1510_64\bin;D:\Qt\Tools\Ninja;D:\Qt\6.12.1\mingw_64\bin;" + $env:PATH
$cmake = "D:\Qt\Tools\CMake_64\bin\cmake.exe"
& $cmake -S . -B build/qt-mingw-scan -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=D:/Qt/Tools/mingw1510_64/bin/g++.exe -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64 -DCMAKE_MAKE_PROGRAM=D:/Qt/Tools/Ninja/ninja.exe
& $cmake --build build/qt-mingw-scan --parallel
& "D:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir build/qt-mingw-scan --output-on-failure
& "D:\Qt\6.12.1\mingw_64\bin\windeployqt.exe" --release --qmldir ui/qml build/qt-mingw-scan/DiskMan.exe
```

### 空间分析的统计口径

- 默认使用 4 个工作线程，批量枚举文件元数据，不打开文件正文。
- 大小为逻辑文件大小，硬链接可能重复计数；不是实际分配空间或可释放空间。
- 默认跳过重解析点（包括目录联接、符号链接和部分云占位文件）；无权限目录单独记录。
- 扫描取消为协作式；已经读取的部分结果仍可查看。扫描不是文件系统原子快照。
- 当前扫描完成后生成目录树；进度实时更新，结果不会逐文件刷新界面。
- 只支持本地磁盘路径；未实现 NTFS MFT、USN、文件去重或自动清理。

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

下一阶段：扫描性能基准、实际分配大小与硬链接统计、NTFS 快速扫描及安全清理规则。
