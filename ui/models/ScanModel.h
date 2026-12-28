#pragma once
#include "core/DirectoryScanner.h"
#include "core/FileAnalysis.h"
#include "core/FileActions.h"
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
    Q_PROPERTY(bool fileAnalysis READ fileAnalysis NOTIFY changed)
    Q_PROPERTY(bool filterBusy READ filterBusy NOTIFY changed)
    Q_PROPERTY(QString filterStatus READ filterStatus NOTIFY changed)
    Q_PROPERTY(QVariantList categories READ categories NOTIFY changed)
    Q_PROPERTY(QString filteredSize READ filteredSize NOTIFY changed)
    Q_PROPERTY(int activeCategory READ activeCategory NOTIFY changed)
    Q_PROPERTY(bool actionBusy READ actionBusy NOTIFY changed)
    Q_PROPERTY(QString actionStatus READ actionStatus NOTIFY changed)
    Q_PROPERTY(bool mftMode READ mftMode WRITE setMftMode NOTIFY changed)
    Q_PROPERTY(QString engineSummary READ engineSummary NOTIFY changed)
public:
    explicit ScanModel(QObject* parent = nullptr);
    ~ScanModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int count() const { return rowCount(); }
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    bool busy() const { return busy_; }
    bool hasResults() const { return snapshot_ && !snapshot_->nodes.empty(); }
    bool canUp() const { return hasResults() && !largest_ && !fileAnalysis_ && current_ != 0; }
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
    bool fileAnalysis() const { return fileAnalysis_; }
    bool filterBusy() const { return filterBusy_; }
    QString filterStatus() const { return filterStatus_; }
    QVariantList categories() const { return categories_; }
    QString filteredSize() const;
    int activeCategory() const { return query_.category; }
    bool actionBusy() const { return actionBusy_; }
    QString actionStatus() const { return actionStatus_; }
    bool mftMode() const { return mftMode_; }
    void setMftMode(bool value);
    QString engineSummary() const;
    Q_INVOKABLE void startScan(const QString& path);
    Q_INVOKABLE QString localFolderPath(const QUrl& url) const;
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void openNode(quint32 id);
    Q_INVOKABLE void up();
    Q_INVOKABLE void showLargest(bool show);
    Q_INVOKABLE void setAllocatedMode(bool show);
    Q_INVOKABLE void applyFileFilter(const QString& text, bool searchPath, int category, double minimumMiB, int olderDays, int sort);
    Q_INVOKABLE void leaveFileAnalysis();
    Q_INVOKABLE void cancelFileFilter();
    Q_INVOKABLE QVariantMap entryDetails(int row, const QString& path) const;
    Q_INVOKABLE void copyEntryPath(int row, const QString& path);
    Q_INVOKABLE void revealEntry(int row, const QString& path);
    Q_INVOKABLE QVariantMap prepareEntryRecycle(int row, const QString& path);
    Q_INVOKABLE void cancelEntryRecycle();
    Q_INVOKABLE void confirmEntryRecycle();
signals:
    void changed();
private:
    using Snapshot = std::shared_ptr<diskman::ScanSnapshot>;
    struct Result { Snapshot snapshot; QString error; };
    enum Role { Node = Qt::UserRole + 1, Name, Directory, Size, Ratio, Path, Note, Modified, Category };
    void updateRows();
    void updateTreemap();
    void runFileQuery();
    void updateCategories();
    diskman::NodeId validEntry(int row, const QString& expectedPath) const;
    QFutureWatcher<diskman::RecycleResult> actionWatcher_;
    diskman::RecyclePreview preview_;
    bool actionBusy_ = false;
    QString actionStatus_;
    bool mftMode_ = false;
    QFutureWatcher<Result> watcher_;
    struct QueryResult { diskman::FileQueryResult result; QString error; };
    QFutureWatcher<QueryResult> filterWatcher_;
    std::stop_source filterStop_;
    diskman::FileQuery query_;
    diskman::FileCategoryStats matched_;
    std::array<diskman::FileCategoryStats, diskman::categoryCount> categoryStats_{};
    QVariantList categories_;
    std::vector<std::size_t> chartRows_;
    QString filterStatus_;
    bool fileAnalysis_ = false, filterBusy_ = false;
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
