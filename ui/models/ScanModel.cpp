#include "ScanModel.h"
#include "core/VolumeInfo.h"
#include <QDateTime>
#include <QTimeZone>
#include <QGuiApplication>
#include <QClipboard>
#include <QWindow>
#include <QDir>
#include <QLocale>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <functional>
#include <numeric>
#include <cmath>
#include <utility>

namespace {
QString number(std::uint64_t n) { return QLocale().toString(static_cast<qulonglong>(n)); }
QString sizeText(std::uint64_t n) { return QString::fromStdWString(diskman::formatBytes(n)); }
QString recycleError(diskman::RecycleError error) {
    using E=diskman::RecycleError;
    switch(error){
    case E::none:return {};
    case E::invalidPath:return QStringLiteral("路径无效或不在本次扫描范围内");
    case E::protectedPath:return QStringLiteral("该路径属于受保护位置，不允许移入回收站");
    case E::unsupportedVolume:return QStringLiteral("仅支持本地固定 NTFS 卷上的普通文件");
    case E::unavailable:return QStringLiteral("文件或父目录不可访问、已变化或受到保护");
    case E::unsafeFile:return QStringLiteral("不支持目录、硬链接、重解析点或受保护文件");
    case E::changed:return QStringLiteral("文件已变化，请重新扫描后再试");
    case E::unconfirmed:return QStringLiteral("未能确认回收站操作结果，正在重新扫描；请检查回收站");
    default:return QStringLiteral("Windows 拒绝或取消了回收站操作，未执行永久删除备选操作");
    }
}
constexpr std::uint64_t fileTimeEpoch = 116444736000000000ULL;
QString modifiedText(std::uint64_t ticks) {
    if (!ticks) return QStringLiteral("未知");
    const auto ms = static_cast<qint64>(ticks / 10000) - static_cast<qint64>(fileTimeEpoch / 10000);
    return QDateTime::fromMSecsSinceEpoch(ms, QTimeZone::utc()).toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
}
QString categoryName(int category) {
    static const QStringList names{QStringLiteral("视频"),QStringLiteral("图片"),QStringLiteral("音频"),
        QStringLiteral("文档"),QStringLiteral("压缩包"),QStringLiteral("程序"),QStringLiteral("磁盘映像"),
        QStringLiteral("代码与配置"),QStringLiteral("其他")};
    return names.value(category);
}
QString allocationText(const diskman::ScanNode& n) {
    if (n.sharedLink) return QStringLiteral("共用");
    if (n.unknownAllocation) return n.allocatedBytes ? QStringLiteral("≥ ") + sizeText(n.allocatedBytes) : QStringLiteral("未知");
    return sizeText(n.allocatedBytes);
}
}

ScanModel::ScanModel(QObject* parent) : QAbstractListModel(parent) {
    connect(this,&QAbstractItemModel::modelAboutToBeReset,this,[this]{preview_={};});
    connect(&actionWatcher_,&QFutureWatcher<diskman::RecycleResult>::finished,this,[this]{
        const auto result=actionWatcher_.result();actionBusy_=false;
        actionStatus_=result.recycled ? QStringLiteral("已移入回收站（回收站占用空间尚未释放）") : recycleError(result.error);
        if(result.rescan){auto root=root_;startScan(root);}else emit changed();
    });
    connect(&filterWatcher_, &QFutureWatcher<QueryResult>::finished, this, [this] {
        auto future = filterWatcher_.future();
        auto result = future.takeResult();
        filterBusy_ = false;
        if (filterStop_.stop_requested() || result.result.cancelled || !result.error.isEmpty()) {
            fileAnalysis_ = false;
            filterStatus_ = result.error.isEmpty() ? QStringLiteral("筛选已取消") : QStringLiteral("筛选失败：") + result.error;
            updateRows(); return;
        }
        beginResetModel();
        rows_ = std::move(result.result.rows);
        chartRows_ = std::move(result.result.chartRows);
        matched_ = result.result.matched;
        categoryStats_ = result.result.categories;
        endResetModel();
        updateCategories(); updateTreemap();
        filterStatus_ = QStringLiteral("筛选完成 · %1 个匹配文件").arg(number(matched_.count));
        emit changed();
    });
    timer_.setInterval(150);
    connect(&timer_, &QTimer::timeout, this, &ScanModel::changed);
    connect(&watcher_, &QFutureWatcher<Result>::finished, this, [this] {
        auto result = watcher_.result();
        timer_.stop();
        busy_ = false;
        snapshot_ = std::move(result.snapshot);
        current_ = 0;
        largest_ = false;
        allocated_ = false;
        if (!result.error.isEmpty()) status_ = QStringLiteral("扫描失败：") + result.error;
        else if (snapshot_) {
            root_ = QString::fromStdWString(snapshot_->root);
            if (snapshot_->rootFailed) status_ = QStringLiteral("无法访问扫描根目录");
            else if (snapshot_->cancelled) status_ = QStringLiteral("已取消 · 以下为部分结果");
            else if (snapshot_->errors || snapshot_->skipped) status_ = QStringLiteral("扫描完成 · 存在无法访问或跳过的项目");
            else status_ = QStringLiteral("扫描完成");
        }
        updateRows();
    });
}
ScanModel::~ScanModel() {
    stop_.request_stop();
    filterStop_.request_stop();
    watcher_.waitForFinished();
    filterWatcher_.waitForFinished();
    actionWatcher_.waitForFinished();
}
int ScanModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}
QHash<int, QByteArray> ScanModel::roleNames() const {
    return {{Node,"nodeId"},{Name,"entryName"},{Directory,"isDirectory"},{Size,"entrySize"},
            {Ratio,"entryRatio"},{Path,"entryPath"},{Note,"entryNote"},{Modified,"entryModified"},{Category,"entryCategory"}};
}
QVariant ScanModel::data(const QModelIndex& index, int role) const {
    if (!hasResults() || !index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto id = rows_[static_cast<std::size_t>(index.row())];
    const auto& node = snapshot_->nodes[id];
    const auto name = snapshot_->name(id);
    const auto total = fileAnalysis_ ? (allocated_ ? matched_.allocatedBytes : matched_.logicalBytes) : snapshot_->size(largest_ ? 0 : current_, allocated_);
    switch (role) {
    case Node: return id;
    case Name: return QString::fromWCharArray(name.data(), static_cast<qsizetype>(name.size()));
    case Directory: return node.directory;
    case Size: return allocated_ ? allocationText(node) : sizeText(node.bytes);
    case Ratio: return total ? static_cast<double>(snapshot_->size(id, allocated_)) / static_cast<double>(total) : 0.0;
    case Path: return QString::fromStdWString(snapshot_->path(id));
    case Modified: return modifiedText(node.modifiedTicks);
    case Category: return node.directory ? QString{} : categoryName(static_cast<int>(diskman::classifyFile(name)));
    case Note:
        if (node.sharedLink) return QStringLiteral("硬链接：此文件的分配空间已计入其他路径");
        if (node.unknownAllocation) return QStringLiteral("%1 个文件分配空间未知").arg(number(node.unknownAllocation));
        return QStringLiteral("已知分配空间：%1").arg(sizeText(node.allocatedBytes));
    default: return {};
    }
}
QString ScanModel::currentPath() const {
    return hasResults() ? QString::fromStdWString(snapshot_->path(largest_ || fileAnalysis_ ? 0 : current_)) : root_;
}
QString ScanModel::bytesText() const {
    if (busy_ && progress_) return sizeText(progress_->bytes.load());
    return hasResults() ? sizeText(snapshot_->nodes[0].bytes) : QStringLiteral("—");
}
QString ScanModel::allocatedText() const {
    if (busy_) return QStringLiteral("统计中");
    return hasResults() ? allocationText(snapshot_->nodes[0]) : QStringLiteral("—");
}
void ScanModel::setMftMode(bool value) {
    if(busy_||filterBusy_||actionBusy_||mftMode_==value)return;
    mftMode_=value;emit changed();
}
QString ScanModel::engineSummary() const {
    using S=diskman::MftStatus;
    const auto state=busy_&&progress_?progress_->mftStatus.load():snapshot_?snapshot_->mftStatus:S::notRequested;
    const auto records=busy_&&progress_?progress_->mftRecords.load():snapshot_?snapshot_->mftRecords:0;
    const auto dirs=busy_&&progress_?progress_->mftDirectories.load():snapshot_?snapshot_->mftDirectories:0;
    const auto hints=busy_&&progress_?progress_->mftHints.load():snapshot_?snapshot_->mftHints:0;
    const auto ms=busy_&&progress_?progress_->mftElapsedMs.load():snapshot_?snapshot_->mftElapsedMs:0;
    const auto error=busy_&&progress_?progress_->mftError.load():snapshot_?snapshot_->mftError:0;
    if(state==S::notRequested)return mftMode_?QStringLiteral("MFT 辅助（实验）：仅本地固定 NTFS 整卷；不支持时自动使用标准扫描"):QString{};
    if(state==S::indexing)return QStringLiteral("正在读取 MFT 目录索引 · %1 条记录 · %2 个目录引用（非扫描结果）").arg(number(records),number(dirs));
    if(state==S::ready)return QStringLiteral("MFT 索引 %1 条记录 · %2 个目录引用 · 使用 %3 个调度提示 · 索引耗时 %4 秒 · 大小由标准枚举验证")
        .arg(number(records),number(dirs),number(hints),QString::number(ms/1000.0,'f',2));
    if(state==S::cancelled)return QStringLiteral("MFT 索引已取消");
    QString reason;
    switch(state){
    case S::unsupportedScope:reason=QStringLiteral("仅支持整卷，当前为子目录");break;
    case S::unsupportedVolume:reason=QStringLiteral("卷类型不支持");break;
    case S::accessDenied:reason=QStringLiteral("卷读取权限不足");break;
    case S::invalidData:reason=QStringLiteral("索引记录格式或游标无效");break;
    case S::limitReached:reason=QStringLiteral("索引达到资源上限");break;
    default:reason=QStringLiteral("MFT 读取失败");break;
    }
    if(error)reason+=QStringLiteral("（Win32 %1）").arg(error);
    return QStringLiteral("已回退标准扫描 · %1").arg(reason);
}
QString ScanModel::allocationSummary() const {
    if (busy_ && progress_) return QStringLiteral("扩展枚举 %1 目录 · 回退 %2 目录 · 分配空间将在扫描结束后合并")
        .arg(number(progress_->metadataDirectories.load()), number(progress_->legacyDirectories.load()));
    if (!hasResults()) return QStringLiteral("逻辑大小与已知分配空间分别统计");
    return QStringLiteral("扩展枚举 %1 目录 · 回退 %2 目录 · 合并 %3 条硬链接 · %4 个文件分配未知")
        .arg(number(snapshot_->metadataDirectories), number(snapshot_->legacyDirectories),
             number(snapshot_->sharedLinks), number(snapshot_->nodes[0].unknownAllocation));
}
QString ScanModel::filesText() const {
    return busy_ && progress_ ? number(progress_->files.load()) : snapshot_ ? number(snapshot_->files) : QStringLiteral("—");
}
QString ScanModel::directoriesText() const {
    return busy_ && progress_ ? number(progress_->directories.load()) : snapshot_ ? number(snapshot_->directories) : QStringLiteral("—");
}
QString ScanModel::issuesText() const {
    if (!progress_) return QStringLiteral("—");
    const auto errors = busy_ ? progress_->errors.load() : snapshot_ ? snapshot_->errors : 0;
    const auto skipped = busy_ ? progress_->skipped.load() : snapshot_ ? snapshot_->skipped : 0;
    return QStringLiteral("%1 错误 / %2 跳过").arg(number(errors), number(skipped));
}
QStringList ScanModel::issueDetails() const {
    QStringList result;
    if (snapshot_) for (const auto& issue : snapshot_->issues)
        result << QStringLiteral("%1 · Win32 %2").arg(QString::fromStdWString(issue.path)).arg(issue.win32Error);
    return result;
}
QString ScanModel::elapsedText() const {
    if (!busy_ && !snapshot_) return QStringLiteral("—");
    const double ms = busy_ ? static_cast<double>(QDateTime::currentMSecsSinceEpoch() - started_)
                            : static_cast<double>(snapshot_->elapsedMs);
    return QString::number(ms / 1000, 'f', 1) + QStringLiteral(" 秒");
}
QString ScanModel::localFolderPath(const QUrl& url) const {
    return url.isLocalFile() ? QDir::toNativeSeparators(url.toLocalFile()) : QString{};
}
void ScanModel::startScan(const QString& path) {
    if (busy_ || filterBusy_ || actionBusy_) return;
    if (path.trimmed().isEmpty()) { status_ = QStringLiteral("请输入目录"); emit changed(); return; }
    root_ = QDir::toNativeSeparators(path.trimmed());
    beginResetModel();
    rows_.clear(); snapshot_.reset(); treemap_.clear(); categories_.clear(); chartRows_.clear(); matched_ = {};
    fileAnalysis_ = false; filterStatus_.clear(); query_ = {};
    current_ = 0; largest_ = false; allocated_ = false;
    endResetModel();
    stop_ = std::stop_source{};
    progress_ = std::make_shared<diskman::ScanProgress>();
    const auto token = stop_.get_token();
    const auto progress = progress_;
    const auto root = root_.toStdWString();
    const auto mode = mftMode_ ? diskman::ScanMode::mftAssisted : diskman::ScanMode::automatic;
    started_ = QDateTime::currentMSecsSinceEpoch();
    busy_ = true;
    status_ = QStringLiteral("正在扫描文件元数据…");
    timer_.start();
    emit changed();
    watcher_.setFuture(QtConcurrent::run([root, token, progress, mode]() -> Result {
        try { return {std::make_shared<diskman::ScanSnapshot>(diskman::scanDirectory(root, token, *progress,4,mode)), {}}; }
        catch (const std::exception& ex) { return {{}, QString::fromLocal8Bit(ex.what())}; }
        catch (...) { return {{}, QStringLiteral("未知扫描异常")}; }
    }));
}
void ScanModel::cancel() {
    if (!busy_) return;
    stop_.request_stop();
    status_ = QStringLiteral("正在取消…");
    emit changed();
}
void ScanModel::openNode(quint32 id) {
    if (!hasResults() || busy_ || filterBusy_ || actionBusy_ || fileAnalysis_ || id >= snapshot_->nodes.size() || !snapshot_->nodes[id].directory) return;
    current_ = id; largest_ = false;
    updateRows();
}
void ScanModel::up() {
    if (canUp()) openNode(snapshot_->nodes[current_].parent);
}
void ScanModel::showLargest(bool show) {
    if (busy_ || filterBusy_ || actionBusy_ || fileAnalysis_ || !hasResults() || largest_ == show) return;
    largest_ = show;
    updateRows();
}
void ScanModel::setAllocatedMode(bool show) {
    if (busy_ || filterBusy_ || actionBusy_ || !hasResults() || allocated_ == show || (show && !canAllocated())) return;
    allocated_ = show;
    if (fileAnalysis_) { query_.allocated = show; runFileQuery(); return; }
    updateRows();
}
QString ScanModel::filteredSize() const {
    return sizeText(allocated_ ? matched_.allocatedBytes : matched_.logicalBytes);
}
void ScanModel::applyFileFilter(const QString& text, bool searchPath, int category, double minimumMiB, int olderDays, int sort) {
    if (busy_ || filterBusy_ || actionBusy_ || !hasResults() || category < -1 || category >= static_cast<int>(diskman::categoryCount) ||
        !std::isfinite(minimumMiB) || minimumMiB < 0 || minimumMiB > 1099511627775.0 || olderDays < 0 || olderDays > 36500 || sort < 0 || sort > 4) return;
    query_ = {};
    query_.text = (searchPath ? QDir::toNativeSeparators(text.trimmed()) : text.trimmed()).toStdWString(); query_.searchPath = searchPath;
    query_.category = category; query_.minimumBytes = static_cast<std::uint64_t>(minimumMiB * 1048576.0);
    query_.allocated = allocated_; query_.sort = static_cast<diskman::FileSort>(sort);
    if (olderDays) {
        const auto cutoff = QDateTime::currentMSecsSinceEpoch() - static_cast<qint64>(olderDays) * 86400000LL;
        query_.modifiedBefore = static_cast<std::uint64_t>(cutoff + static_cast<qint64>(fileTimeEpoch / 10000)) * 10000;
    }
    runFileQuery();
}
void ScanModel::runFileQuery() {
    filterBusy_ = true; fileAnalysis_ = true; largest_ = false;
    filterStatus_ = QStringLiteral("正在分析扫描结果…");
    beginResetModel(); rows_.clear(); chartRows_.clear(); matched_ = {}; categories_.clear(); treemap_.clear(); endResetModel();
    filterStop_ = std::stop_source{};
    const auto stop = filterStop_.get_token();
    const auto snapshot = snapshot_; const auto query = query_;
    emit changed();
    filterWatcher_.setFuture(QtConcurrent::run([snapshot,query,stop]() -> QueryResult {
        try { return {diskman::queryFiles(*snapshot,query,stop),{}}; }
        catch (const std::exception& ex) { return {{},QString::fromLocal8Bit(ex.what())}; }
        catch (...) { return {{},QStringLiteral("未知异常")}; }
    }));
}
void ScanModel::cancelFileFilter() {
    if (filterBusy_) { filterStop_.request_stop(); filterStatus_ = QStringLiteral("正在取消筛选…"); emit changed(); }
}
void ScanModel::leaveFileAnalysis() {
    if (filterBusy_ || actionBusy_ || !fileAnalysis_) return;
    fileAnalysis_ = false; categories_.clear(); chartRows_.clear(); filterStatus_.clear(); updateRows();
}
diskman::NodeId ScanModel::validEntry(int row,const QString& path) const {
    if (busy_||filterBusy_||actionBusy_||!hasResults()||row<0||row>=rowCount()||path.isEmpty())return diskman::noNode;
    const auto id=rows_[static_cast<std::size_t>(row)];
    return QString::fromStdWString(snapshot_->path(id))==path?id:diskman::noNode;
}
QVariantMap ScanModel::entryDetails(int row,const QString& path) const {
    const auto id=validEntry(row,path);if(id==diskman::noNode)return {};
    const auto& n=snapshot_->nodes[id];const auto name=snapshot_->name(id);
    return {{"name",QString::fromWCharArray(name.data(),static_cast<qsizetype>(name.size()))},{"path",path},
        {"directory",n.directory},{"logicalSize",sizeText(n.bytes)},{"allocatedSize",allocationText(n)},
        {"modified",modifiedText(n.modifiedTicks)},{"category",n.directory?QStringLiteral("文件夹"):categoryName(static_cast<int>(diskman::classifyFile(name)))},
        {"canRecycle",!n.directory&&!n.sharedLink&&n.modifiedTicks!=0}};
}
void ScanModel::copyEntryPath(int row,const QString& path) {
    if(validEntry(row,path)==diskman::noNode)return;
    QGuiApplication::clipboard()->setText(path);actionStatus_=QStringLiteral("已复制完整路径");emit changed();
}
void ScanModel::revealEntry(int row,const QString& path) {
    if(validEntry(row,path)==diskman::noNode)return;
    actionStatus_=diskman::revealFile(path.toStdWString())?QStringLiteral("已定位资源管理器中的项目"):QStringLiteral("无法定位该项目，文件可能已变化或不可访问");emit changed();
}
QVariantMap ScanModel::prepareEntryRecycle(int row,const QString& path) {
    preview_={};const auto id=validEntry(row,path);
    if(id==diskman::noNode)return {{"ready",false},{"message",QStringLiteral("请重新选择文件")}};
    const auto& n=snapshot_->nodes[id];
    if(n.directory||n.sharedLink||!n.modifiedTicks)return {{"ready",false},{"message",QStringLiteral("此项目不支持移入回收站")}};
    try {preview_=diskman::prepareRecycle(snapshot_->root,path.toStdWString(),n.bytes,n.modifiedTicks);}
    catch (...) {return {{"ready",false},{"message",QStringLiteral("无法读取文件安全信息")}};}
    if(!preview_.ready())return {{"ready",false},{"message",recycleError(preview_.error)}};
    return {{"ready",true},{"path",path},{"name",QString::fromStdWString(std::wstring(snapshot_->name(id)))},
        {"logicalSize",sizeText(preview_.bytes)},{"allocatedSize",sizeText(preview_.allocation)},{"modified",modifiedText(preview_.modifiedTicks)}};
}
void ScanModel::cancelEntryRecycle(){preview_={};}
void ScanModel::confirmEntryRecycle(){
    if(busy_||filterBusy_||actionBusy_||!preview_.ready())return;
    auto preview=std::exchange(preview_,{});std::uintptr_t owner=0;
    if(auto* window=QGuiApplication::focusWindow())owner=static_cast<std::uintptr_t>(window->winId());
    actionBusy_=true;actionStatus_=QStringLiteral("正在请求 Windows 移入回收站…");emit changed();
    actionWatcher_.setFuture(QtConcurrent::run([preview,owner]{try{return diskman::recycleFile(preview,owner);}catch(...){return diskman::RecycleResult{diskman::RecycleError::unconfirmed,false,true};}}));
}
void ScanModel::updateCategories() {
    categories_.clear(); std::uint64_t total = 0;
    for (const auto& s : categoryStats_) total += allocated_ ? s.allocatedBytes : s.logicalBytes;
    for (std::size_t i=0; i<categoryStats_.size(); ++i) {
        const auto& s = categoryStats_[i]; const auto bytes = allocated_ ? s.allocatedBytes : s.logicalBytes;
        categories_.append(QVariantMap{{"categoryId",static_cast<int>(i)}, {"name",categoryName(static_cast<int>(i))},
            {"count", number(s.count)}, {"size", sizeText(bytes)}, {"logicalSize",sizeText(s.logicalBytes)},
            {"allocatedSize",sizeText(s.allocatedBytes)}, {"unknown",number(s.unknownAllocation)},
            {"ratio",total ? static_cast<double>(bytes)/static_cast<double>(total) : 0.0}});
    }
}
void ScanModel::updateRows() {
    beginResetModel();
    rows_.clear();
    if (hasResults()) rows_ = largest_ ? (allocated_ ? snapshot_->largestAllocatedFiles : snapshot_->largestFiles)
                                     : snapshot_->sortedChildren(current_, allocated_);
    endResetModel();
    updateTreemap();
    emit changed();
}
void ScanModel::updateTreemap() {
    treemap_.clear();
    if (!hasResults() || largest_ || rows_.empty()) return;
    struct Cell { diskman::NodeId id; double bytes; QString name; int row; };
    std::vector<Cell> cells;
    double other = 0;
    auto addCell = [&](std::size_t row) {
        const auto id = rows_[row];
        const auto bytes = static_cast<double>(snapshot_->size(id, allocated_));
        if (bytes <= 0) return;
        if (cells.size() < 24) {
            const auto name = snapshot_->name(id);
            cells.push_back({id, bytes, QString::fromWCharArray(name.data(), static_cast<qsizetype>(name.size())),static_cast<int>(row)});
        } else other += bytes;
    };
    const auto total = fileAnalysis_ ? (allocated_ ? matched_.allocatedBytes : matched_.logicalBytes) : snapshot_->size(current_,allocated_);
    if (fileAnalysis_) {
        auto remainder=total;
        for(auto row : chartRows_) { addCell(row); remainder -= snapshot_->size(rows_[row],allocated_); }
        other=static_cast<double>(remainder);
    } else for (std::size_t row=0;row<rows_.size();++row) addCell(row);
    if (other > 0) cells.push_back({diskman::noNode, other, QStringLiteral("其他"),-1});
    if (cells.empty()) return;
    const auto directoryTotal = static_cast<double>(total);
    auto details = [&](diskman::NodeId id, double bytes, const QString& name) {
        QVariantMap result{{"nodeId", id}, {"name", name}, {"bytes", bytes},
            {"ratio", directoryTotal > 0 ? bytes / directoryTotal : 0.0},
            {"size", sizeText(static_cast<std::uint64_t>(bytes))},
            {"directory", false}, {"aggregate", id == diskman::noNode}};
        if (id != diskman::noNode) {
            const auto& entry = snapshot_->nodes[id];
            result["directory"] = entry.directory;
            result["path"] = QString::fromStdWString(snapshot_->path(id));
            result["logicalSize"] = sizeText(entry.bytes);
            result["allocatedSize"] = allocationText(entry);
            result["size"] = allocated_ ? allocationText(entry) : sizeText(entry.bytes);
            result["modified"] = modifiedText(entry.modifiedTicks);
        }
        return result;
    };
    // Balanced binary partition: area is proportional to the selected metric.
    std::function<void(std::size_t,std::size_t,double,double,double,double)> layout;
    layout = [&](std::size_t begin, std::size_t end, double x, double y, double w, double h) {
        if (end - begin == 1) {
            const auto& c = cells[begin];
            auto cell = details(c.id, c.bytes, c.name);
            cell["x"] = x; cell["y"] = y; cell["w"] = w; cell["h"] = h;
            cell["colorIndex"] = static_cast<int>(begin % 6);
            cell["row"] = c.row;
            QVariantList children;
            if (c.id != diskman::noNode && snapshot_->nodes[c.id].directory) {
                // Limit each visible branch to its largest eight positive-size children.
                // Partial sorting avoids sorting large directory fan-outs in full.
                std::vector<diskman::NodeId> top;
                double remainder = 0;
                for (auto id = snapshot_->nodes[c.id].firstChild; id != diskman::noNode; id = snapshot_->nodes[id].nextSibling) {
                    const auto bytes = snapshot_->size(id, allocated_);
                    if (!bytes) continue;
                    auto position = std::find_if(top.begin(), top.end(), [&](auto old) { return snapshot_->size(old, allocated_) < bytes; });
                    top.insert(position, id);
                    if (top.size() > 8) {
                        remainder += static_cast<double>(snapshot_->size(top.back(), allocated_));
                        top.pop_back();
                    }
                }
                for (auto id : top) {
                    const auto name = snapshot_->name(id);
                    children.append(details(id, static_cast<double>(snapshot_->size(id, allocated_)),
                        QString::fromWCharArray(name.data(), static_cast<qsizetype>(name.size()))));
                }
                if (remainder > 0) children.append(details(diskman::noNode, remainder, QStringLiteral("\u5176\u4ed6")));
            }
            cell["children"] = children;
            treemap_.append(cell);
            return;
        }
        double total = 0;
        for (auto i = begin; i < end; ++i) total += cells[i].bytes;
        auto split = begin + 1;
        double first = cells[begin].bytes;
        while (split + 1 < end && std::abs(first + cells[split].bytes - total / 2) < std::abs(first - total / 2)) {
            first += cells[split++].bytes;
        }
        const double fraction = first / total;
        // Nominal treemap aspect of 2:1.
        if (w * 2 > h) {
            const auto width = w * fraction;
            layout(begin, split, x, y, width, h);
            layout(split, end, x + width, y, w - width, h);
        } else {
            const auto height = h * fraction;
            layout(begin, split, x, y, w, height);
            layout(split, end, x, y + height, w, h - height);
        }
    };
    layout(0, cells.size(), 0, 0, 1, 1);
}
