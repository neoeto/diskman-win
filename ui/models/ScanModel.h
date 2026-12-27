#pragma once
#include "core/DirectoryScanner.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <memory>

class ScanModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool hasResults READ hasResults NOTIFY changed)
    Q_PROPERTY(bool canUp READ canUp NOTIFY changed)
    Q_PROPERTY(bool largest READ largest NOTIFY changed)
    Q_PROPERTY(bool allocatedMode READ allocatedMode NOTIFY changed)
    Q_PROPERTY(bool canAllocated READ canAllocated NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString rootPath READ rootPath NOTIFY changed)
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY changed)
    Q_PROPERTY(QString bytesText READ bytesText NOTIFY changed)
    Q_PROPERTY(QString allocatedText READ allocatedText NOTIFY changed)
    Q_PROPERTY(QString allocationSummary READ allocationSummary NOTIFY changed)
    Q_PROPERTY(QString filesText READ filesText NOTIFY changed)
    Q_PROPERTY(QString directoriesText READ directoriesText NOTIFY changed)
    Q_PROPERTY(QString issuesText READ issuesText NOTIFY changed)
    Q_PROPERTY(QStringList issueDetails READ issueDetails NOTIFY changed)
    Q_PROPERTY(QString elapsedText READ elapsedText NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(QVariantList treemap READ treemap NOTIFY changed)
public:
    explicit ScanModel(QObject* parent = nullptr);
    ~ScanModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int count() const { return rowCount(); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool busy() const { return busy_; }
    bool hasResults() const { return snapshot_ && !snapshot_->nodes.empty(); }
    bool canUp() const { return hasResults() && !largest_ && current_ != 0; }
    bool largest() const { return largest_; }
    bool allocatedMode() const { return allocated_; }
    bool canAllocated() const { return hasResults() && snapshot_->metadataDirectories > 0 &&
        (snapshot_->files == 0 || snapshot_->nodes[0].unknownAllocation < snapshot_->files); }
    QString status() const { return status_; }
    QString rootPath() const { return root_; }
    QString currentPath() const;
    QString bytesText() const;
    QString allocatedText() const;
    QString allocationSummary() const;
    QString filesText() const;
    QString directoriesText() const;
    QString issuesText() const;
    QStringList issueDetails() const;
    QString elapsedText() const;
    QVariantList treemap() const { return treemap_; }
    Q_INVOKABLE void startScan(const QString& path);
    Q_INVOKABLE void startFolder(const QUrl& url);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openNode(quint32 id);
    Q_INVOKABLE void up();
    Q_INVOKABLE void showLargest(bool show);
    Q_INVOKABLE void setAllocatedMode(bool show);
signals:
    void changed();
private:
    using Snapshot = std::shared_ptr<diskman::ScanSnapshot>;
    struct Result { Snapshot snapshot; QString error; };
    enum Role { Node = Qt::UserRole + 1, Name, Directory, Size, Ratio, Path, Note };
    void updateRows();
    void updateTreemap();
    QFutureWatcher<Result> watcher_;
    QTimer timer_;
    std::shared_ptr<diskman::ScanProgress> progress_;
    std::stop_source stop_;
    Snapshot snapshot_;
    std::vector<diskman::NodeId> rows_;
    QVariantList treemap_;
    diskman::NodeId current_ = 0;
    QString root_, status_ = QStringLiteral("请选择磁盘或目录");
    bool busy_ = false, largest_ = false, allocated_ = false;
    qint64 started_ = 0;
};
