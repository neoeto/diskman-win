#include "ScanModel.h"
#include "core/VolumeInfo.h"
#include <QDateTime>
#include <QDir>
#include <QLocale>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <functional>
#include <numeric>

namespace {
QString number(std::uint64_t n) { return QLocale().toString(static_cast<qulonglong>(n)); }
QString sizeText(std::uint64_t n) { return QString::fromStdWString(diskman::formatBytes(n)); }
QString allocationText(const diskman::ScanNode& n) {
    if (n.sharedLink) return QStringLiteral("共用");
    if (n.unknownAllocation) return n.allocatedBytes ? QStringLiteral("≥ ") + sizeText(n.allocatedBytes) : QStringLiteral("未知");
    return sizeText(n.allocatedBytes);
}
}

ScanModel::ScanModel(QObject* parent) : QAbstractListModel(parent) {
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
    watcher_.waitForFinished();
}
int ScanModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rows_.size());
}
QHash<int, QByteArray> ScanModel::roleNames() const {
    return {{Node,"nodeId"},{Name,"entryName"},{Directory,"isDirectory"},{Size,"entrySize"},
            {Ratio,"entryRatio"},{Path,"entryPath"},{Note,"entryNote"}};
}
QVariant ScanModel::data(const QModelIndex& index, int role) const {
    if (!hasResults() || !index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto id = rows_[static_cast<std::size_t>(index.row())];
    const auto& node = snapshot_->nodes[id];
    const auto name = snapshot_->name(id);
    const auto total = snapshot_->size(largest_ ? 0 : current_, allocated_);
    switch (role) {
    case Node: return id;
    case Name: return QString::fromWCharArray(name.data(), static_cast<qsizetype>(name.size()));
    case Directory: return node.directory;
    case Size: return allocated_ ? allocationText(node) : sizeText(node.bytes);
    case Ratio: return total ? static_cast<double>(snapshot_->size(id, allocated_)) / static_cast<double>(total) : 0.0;
    case Path: return QString::fromStdWString(snapshot_->path(id));
    case Note:
        if (node.sharedLink) return QStringLiteral("硬链接：此文件的分配空间已计入其他路径");
        if (node.unknownAllocation) return QStringLiteral("%1 个文件分配空间未知").arg(number(node.unknownAllocation));
        return QStringLiteral("已知分配空间：%1").arg(sizeText(node.allocatedBytes));
    default: return {};
    }
}
QString ScanModel::currentPath() const {
    return hasResults() ? QString::fromStdWString(snapshot_->path(largest_ ? 0 : current_)) : root_;
}
QString ScanModel::bytesText() const {
    if (busy_ && progress_) return sizeText(progress_->bytes.load());
    return hasResults() ? sizeText(snapshot_->nodes[0].bytes) : QStringLiteral("—");
}
QString ScanModel::allocatedText() const {
    if (busy_) return QStringLiteral("统计中");
    return hasResults() ? allocationText(snapshot_->nodes[0]) : QStringLiteral("—");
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
void ScanModel::startFolder(const QUrl& url) {
    if (url.isLocalFile()) startScan(QDir::toNativeSeparators(url.toLocalFile()));
}
void ScanModel::startScan(const QString& path) {
    if (busy_) return;
    if (path.trimmed().isEmpty()) { status_ = QStringLiteral("请输入目录"); emit changed(); return; }
    root_ = QDir::toNativeSeparators(path.trimmed());
    beginResetModel();
    rows_.clear(); snapshot_.reset(); treemap_.clear();
    current_ = 0; largest_ = false; allocated_ = false;
    endResetModel();
    stop_ = std::stop_source{};
    progress_ = std::make_shared<diskman::ScanProgress>();
    const auto token = stop_.get_token();
    const auto progress = progress_;
    const auto root = root_.toStdWString();
    started_ = QDateTime::currentMSecsSinceEpoch();
    busy_ = true;
    status_ = QStringLiteral("正在扫描文件元数据…");
    timer_.start();
    emit changed();
    watcher_.setFuture(QtConcurrent::run([root, token, progress]() -> Result {
        try { return {std::make_shared<diskman::ScanSnapshot>(diskman::scanDirectory(root, token, *progress)), {}}; }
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
    if (!hasResults() || busy_ || id >= snapshot_->nodes.size() || !snapshot_->nodes[id].directory) return;
    current_ = id; largest_ = false;
    updateRows();
}
void ScanModel::up() {
    if (canUp()) openNode(snapshot_->nodes[current_].parent);
}
void ScanModel::showLargest(bool show) {
    if (busy_ || !hasResults() || largest_ == show) return;
    largest_ = show;
    updateRows();
}
void ScanModel::setAllocatedMode(bool show) {
    if (busy_ || !hasResults() || allocated_ == show || (show && !canAllocated())) return;
    allocated_ = show;
    updateRows();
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
    struct Cell { diskman::NodeId id; double bytes; QString name; };
    std::vector<Cell> cells;
    double other = 0;
    for (const auto id : rows_) {
        const auto bytes = static_cast<double>(snapshot_->size(id, allocated_));
        if (bytes <= 0) continue;
        if (cells.size() < 24) {
            const auto name = snapshot_->name(id);
            cells.push_back({id, bytes, QString::fromWCharArray(name.data(), static_cast<qsizetype>(name.size()))});
        } else other += bytes;
    }
    if (other > 0) cells.push_back({diskman::noNode, other, QStringLiteral("其他")});
    if (cells.empty()) return;
    const auto directoryTotal = static_cast<double>(snapshot_->size(current_, allocated_));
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
            cell["row"] = c.id == diskman::noNode ? -1 : static_cast<int>(std::find(rows_.begin(), rows_.end(), c.id) - rows_.begin());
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
