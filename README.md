# DiskMan

Windows 10 / 11 专业磁盘空间分析与安全清理工具。

当前版本 0.1.0（开发中）：实现了只读本地盘符枚举、容量统计、
Qt Quick 磁盘概览、卷详情及空间分析（多线程目录扫描、目录下钻、
Treemap、前 100 大文件、文件分配空间与硬链接去重统计），以及安全清理初版
（固定规则、只读扫描、分类勾选、逐文件预览、确认后清理及最近清理记录）。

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
& $cmake -S . -B build/qt-mingw-cleanup -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=D:/Qt/Tools/mingw1510_64/bin/g++.exe -DCMAKE_PREFIX_PATH=D:/Qt/6.12.1/mingw_64 -DCMAKE_MAKE_PROGRAM=D:/Qt/Tools/Ninja/ninja.exe
& $cmake --build build/qt-mingw-cleanup --parallel
& "D:\Qt\Tools\CMake_64\bin\ctest.exe" --test-dir build/qt-mingw-cleanup --output-on-failure
& "D:\Qt\6.12.1\mingw_64\bin\windeployqt.exe" --release --qmldir ui/qml build/qt-mingw-cleanup/DiskMan.exe
```

### GitHub Release 自动发行

工作流位于 `.github/workflows/release.yml`。仅推送 `v*` 版本 tag 才会自动发行（不随普通分支 push 触发），要求版本格式为 `v主版本.次版本.修订版本`，可附带预发行后缀，例如 `v0.2.0-beta.1`。

发行前可在 GitHub Actions → Build Windows Release → Run workflow 手动验证 `main` 等分支。手动运行会完整构建、测试、打包并生成可下载的 artifact，但不会发布 Release；遇到冒烟测试失败时可下载诊断日志 artifact。确认通过后再推送新版本 tag。

先提交并推送包含工作流及待发行代码的分支，再在目标提交上手动创建并推送 tag：

```powershell
git tag -a v0.1.0 -m "DiskMan v0.1.0"
git push origin v0.1.0
```

GitHub Actions 使用 Windows Server 2022 x64、Qt 6.8.3、配套 MinGW-w64 13.1、CMake/Ninja，自动执行 Release 编译、CTest、独立部署目录中的 CLI/桌面应用冒烟测试、ZIP 打包、SHA-256 校验和 GitHub Release 发布。版本号来自 tag，并显示在软件侧栏。带连字符后缀的版本标记为 Pre-release。

发行附件示例：

- `DiskMan-0.1.0-windows-x64.zip`：免安装发行包，完整解压后运行 `DiskMan.exe`；附带 `diskman-cli.exe`、Qt QML/插件及 MinGW 运行库。
- `DiskMan-0.1.0-windows-x64.zip.sha256`：ZIP 的 SHA-256 校验文件。

无需配置个人访问令牌；发布任务使用 GitHub 内置 `GITHUB_TOKEN` 且仅该任务具有 `contents: write` 权限（仓库或组织策略须允许 Actions 发布）。测试或部署失败不会进入发布任务。已存在的同名 Release 不会被覆盖；请使用新版本 tag，不要修改已发布的 tag。

本地可复用打包脚本（需先完成 Release 构建，并将匹配的 MinGW 放到 PATH 前部）：

```powershell
./scripts/package-release.ps1 -BuildDirectory build/qt-mingw-cleanup -OutputDirectory out/release -Version 0.1.0 -QtRoot D:\Qt\6.12.1\mingw_64
```

打包版本应与构建时 `-DDISKMAN_RELEASE_VERSION` 一致。产物当前为未签名的 Windows x64 ZIP，而非安装程序；公开发行前应核对第三方库的许可证、对应源代码及再分发义务，并在目标 Windows 10/11 环境实际验证。

### 空间分析的统计口径

- 默认使用 4 个工作线程，批量枚举文件元数据，不打开文件正文。
- 优先使用 GetFileInformationByHandleEx(FileIdExtdDirectoryInfo) 批量获取文件逻辑大小、分配大小和 128 位文件 ID；不支持时回退 FindFirstFileExW，分配空间标为未知。
- 逻辑大小按目录条目计数；已知分配空间按卷序列号和文件 ID 对扫描范围内的硬链接去重，同一文件的分配空间归入字典序最小的已观察路径。切换统计口径会同步改变排序、占比和 Treemap。
- 已知分配空间是文件系统报告的值（主数据流），不含完整 NTFS 元数据、其他数据流、系统保留空间或无法访问/跳过的内容。不能从该值推断删除某个硬链接可释放多少空间；未扫描的其他链接也可能存在。
- 默认跳过重解析点（包括目录联接、符号链接和部分云占位文件）；无权限目录单独记录。
- 扫描取消为协作式；已经读取的部分结果仍可查看。扫描不是文件系统原子快照。
- 当前扫描完成后生成目录树；进度实时更新，结果不会逐文件刷新界面。
- 只支持本地磁盘路径；尚未实现直接解析 MFT 文件大小/数据属性、USN 增量、内容去重或自动清理。

命令行扫描对照（目录请按需替换，均为只读）：

```powershell
.\build\qt-mingw-cleanup\diskman-cli.exe --scan D:\Qt\6.12.1\mingw_64\include
.\build\qt-mingw-cleanup\diskman-cli.exe --scan D:\Qt\6.12.1\mingw_64\include --legacy
```

### NTFS MFT 辅助扫描（实验）

- 空间分析页可在「标准扫描」和「MFT 辅助（实验）」之间选择；标准扫描仍为默认。
- MFT 模式只对本地固定 NTFS 整卷尝试使用只读 `FSCTL_ENUM_USN_DATA` 建立目录文件引用索引，用于目录扫描调度及有限的容量预分配。不会启用、删除或修改 USN 日志，也不会自动请求管理员权限。
- 文件大小、分配空间、可见路径、硬链接及权限处理仍由标准目录枚举负责；不支持的卷、目录扫描、权限不足、接口异常、数据异常或索引超过资源上限时，自动回退标准扫描并显示原因。
- 索引读取以批次处理并支持取消；UI 和 CLI 显示索引记录数、目录数、采用的调度提示数和索引耗时。
- 这不是直接解析 MFT 数据属性的完整快扫引擎。需在适合测试的 NTFS 整卷、具有相应访问权限的环境下，与标准模式比较完整耗时及统计结果；尚未验证性能提升。

```powershell
.\build\qt-mingw-cleanup\diskman-cli.exe --scan D:\ --mft
```

### 空间分析可视化

- 选择目录只更新待扫描路径，用户点击「开始扫描」后才执行扫描；更换路径时保留上次扫描结果并提示待扫描状态。

- 双栏结果工作区：中间为矩形树图或旭日图，右侧为当前目录的文件夹与文件列表；可拖动分隔线调整比例。
- 两种图表共用逻辑大小/已知分配空间口径。图表显示最大的 24 个非零大小项目，每个目录预览最大的 8 个非零大小子项，其余归入“其他”；完整项目仍保留在列表中。
- 单击图表定位右侧对应项目，双击进入所属目录；列表选择、悬停与图表联动，切换图表保留选择。图表悬停 320 ms 后显示当前区块的路径、大小、占比及操作提示；仅改变显示，不执行清理。
- 未知分配、零大小项目仍可在列表中检查；图表占比不是可释放空间估计。

### 文件分类与高级筛选 v1

- 在空间分析完成后选择“分类筛选”，对本次扫描范围内的全部已扫描文件执行查询，不包含目录条目，不重新访问磁盘。
- 支持文件名、扩展名、完整路径（不区分大小写的子串）、九类扩展名分类、最小大小（MiB）、30/90/180/365 天未修改条件的组合；大小筛选随当前逻辑大小/已知分配口径切换。
- 支持大小升降序、名称升序、修改时间新旧排序；未知修改时间在时间筛选中排除，在时间排序中置后；已知分配未知的文件不会满足正数分配大小下限。
- 分类视图展示其他条件匹配、尚未限制文件类型的统计，点击分类可筛选或取消。右侧列表显示实际匹配文件及类型、修改时间；矩形树图和旭日图显示筛选后最大的 24 个非零大小文件，其余合并为“其他”，占比以匹配文件总大小为分母。
- 查询在后台工作线程执行，支持取消；复用内存中的扫描快照，两个 Win32 枚举路径均采集最后修改时间，不读取文件内容。分类基于扩展名规则，不验证文件内容；硬链接已知占用仍按已有归属路径去重，不能推断可释放空间。

### 空间分析文件操作 v1

- 在目录视图、大文件或筛选结果中选择项目，使用右键菜单或“操作”按钮：资源管理器定位、复制完整路径、查看扫描快照属性。
- 回收站操作仅接受单个普通文件；预览确认展示完整路径及实时大小/修改时间，取消不触发文件操作，不提供永久删除、批量删除、目录递归删除或清空回收站入口。
- 当前仅支持本地固定 NTFS 卷内非根级文件，排除系统保护目录、隐藏/系统父目录、重解析点、只读、隐藏、离线、加密、硬链接等不安全文件。执行前及 Shell 删除回调中重新核对文件标识、父目录标识、规范路径、大小、创建/修改/更改时间，操作期间保留父目录句柄。
- Windows Shell `IFileOperation` 使用 `FOFX_RECYCLEONDELETE` 请求回收，不调用永久删除备选路径；仅收到回收站项目回执才标记成功。Shell 是基于路径的操作，不能保证针对恶意并发文件系统修改的原子性；遇到异常请取消原生提示。回收不等于释放磁盘空间，操作完成或结果不确定时重新扫描原范围。
- 自动测试通过测试专用文件验证预览、拒绝和取消；没有实际回收用户文件，也未执行永久删除，真实 Shell 回收行为仍需在 Windows 10/11 上使用自建测试文件验证。

### 安全清理 v1

初版规则固定为当前用户 LocalAppData 下的以下目录，不接受自定义删除路径：

| 规则 | 范围 | 最短年龄 |
| --- | --- | --- |
| 用户临时文件 | Temp 下 .tmp / .temp | 创建和修改均满 14 天 |
| DirectX 着色器缓存 | D3DSCache | 创建和修改均满 7 天 |
| Edge 缓存 | Microsoft/Edge/User Data/Default/Cache/Cache_Data | 7 天 |
| Chrome 缓存 | Google/Chrome/User Data/Default/Cache/Cache_Data | 7 天 |

- 扫描为只读，全部分类默认不选；选择分类、查看清单、明确确认后才执行永久删除。
- 浏览器规则不包含 Cookies、历史、登录凭据或其他配置目录；建议先退出关联应用。
- 执行器逐项重新校验根目录身份、规范化路径、所有祖先目录、文件 ID、大小、创建/修改/变更时间、单硬链接及独占访问。仅通过已验证的文件句柄请求删除，不递归删除目录、不解锁文件、不修改属性、不自动提权。
- 拒绝相对路径越界、重解析点、隐藏、系统、只读、离线、加密、多硬链接及不符合年龄限制的项目。路径校验为活跃文件系统上的保守检查，不是文件系统事务或安全沙箱。
- 每规则最多检查 100,000 项、收录 10,000 个候选文件、深入 16 层；达到上限的分类明确标记。
- 取消时停止处理后续项目；已经删除的文件不会恢复。执行后使原清单失效并要求重新扫描。
- 最近 10 条清理摘要保存在本地 QSettings 中，不持久化候选文件路径或内容。
- 文件分配大小只作估计，不代表实测释放空间。初版为分类选择，不支持逐文件排除、回收站撤销、系统级清理或外部规则包。
- 测试在自动创建的临时夹具目录运行，包含预览、拒绝越界路径、同名文件替换、锁定文件和实际删除的检查，不清理真实用户缓存。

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

下一阶段：逐文件排除、更多经过独立验证的安全清理规则、百万条目基准、NTFS MFT/USN 专项验证。
