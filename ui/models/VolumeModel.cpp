#include "VolumeModel.h"
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <exception>

namespace {
QString text(const std::wstring& value) { return QString::fromStdWString(value); }
QString quantity(std::uint64_t bytes, bool available) {
    return available ? text(diskman::formatBytes(bytes)) : QStringLiteral("—");
}
QString kindName(diskman::DriveKind kind) {
    switch (kind) {
    case diskman::DriveKind::fixed: return QStringLiteral("本地磁盘");
    case diskman::DriveKind::removable: return QStringLiteral("可移动磁盘");
    case diskman::DriveKind::optical: return QStringLiteral("光驱");
    case diskman::DriveKind::ramdisk: return QStringLiteral("RAM 磁盘");
    default: return QStringLiteral("未知类型");
    }
}
}
VolumeModel::VolumeModel(QObject* parent) : QAbstractListModel(parent) {
    connect(&watcher_, &QFutureWatcher<Result>::finished, this, [this] {
        auto result = watcher_.result();
        // Keep the last successful snapshot on a refresh failure.
        if (result.error.isEmpty()) {
            beginResetModel();
            volumes_ = std::move(result.volumes);
            endResetModel();
            ++revision_;
            emit volumesChanged();
        }
        error_ = std::move(result.error);
        emit errorChanged();
        busy_ = false;
        emit busyChanged();
    });
}
VolumeModel::~VolumeModel() { watcher_.waitForFinished(); }
int VolumeModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(volumes_.size());
}
QHash<int, QByteArray> VolumeModel::roleNames() const {
    return {{Root,"rootPath"},{Label,"volumeLabel"},{FileSystem,"fileSystem"},
            {Kind,"driveKind"},{Accessible,"available"},{Used,"usedText"},{Total,"totalText"},
            {Free,"freeText"},{Ratio,"usage"},{Status,"volumeStatus"},{VolumeFree,"volumeFreeText"}};
}
QVariant VolumeModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto& v = volumes_[static_cast<std::size_t>(index.row())];
    switch (role) {
    case Root: return text(v.root);
    case Label: return v.label.empty() ? kindName(v.kind) : text(v.label);
    case FileSystem: return v.fileSystem.empty() ? QStringLiteral("未知") : text(v.fileSystem);
    case Kind: return kindName(v.kind);
    case Accessible: return v.accessible;
    case Used: return quantity(v.usedBytes(), v.accessible);
    case Total: return quantity(v.totalBytes, v.accessible);
    case Free: return quantity(v.freeBytes, v.accessible);
    case VolumeFree: return quantity(v.volumeFreeBytes, v.accessible);
    case Ratio: return v.usageRatio();
    case Status: return !v.accessible ? QStringLiteral("无法访问 · Win32 %1").arg(v.errorCode)
        : v.metadataErrorCode ? QStringLiteral("容量可读 · 卷信息不完整") : QStringLiteral("可访问");
    default: return {};
    }
}
QVariantMap VolumeModel::details(const QString& root) const {
    const auto it = std::find_if(volumes_.begin(), volumes_.end(), [&root](const auto& v) {
        return text(v.root) == root;
    });
    if (it == volumes_.end()) return {};
    const auto idx = index(static_cast<int>(std::distance(volumes_.begin(), it)), 0);
    QVariantMap result;
    const auto roles = roleNames();
    for (auto role = roles.cbegin(); role != roles.cend(); ++role)
        result.insert(QString::fromLatin1(role.value()), data(idx, role.key()));
    return result;
}
void VolumeModel::refresh() {
    if (busy_) return;
    busy_ = true;
    emit busyChanged();
    watcher_.setFuture(QtConcurrent::run([]() -> Result {
        try { return {diskman::enumerateLocalVolumes(), {}}; }
        catch (const std::exception& ex) { return {{}, QString::fromLocal8Bit(ex.what())}; }
        catch (...) { return {{}, QStringLiteral("无法获取磁盘信息")}; }
    }));
}
