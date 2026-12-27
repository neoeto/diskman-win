#pragma once
#include "core/Cleanup.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QTimer>
#include <QVariantList>
#include <QStringList>
#include <memory>

class CleanupModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool executing READ executing NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(int selectedCount READ selectedCount NOTIFY changed)
    Q_PROPERTY(QString selectedBytes READ selectedBytes NOTIFY changed)
    Q_PROPERTY(QString totalText READ totalText NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(int previewIndex READ previewIndex NOTIFY previewChanged)
    Q_PROPERTY(QVariantList preview READ preview NOTIFY previewChanged)
    Q_PROPERTY(QString previewTitle READ previewTitle NOTIFY previewChanged)
    Q_PROPERTY(QString previewRoot READ previewRoot NOTIFY previewChanged)
    Q_PROPERTY(QStringList reportNotes READ reportNotes NOTIFY changed)
    Q_PROPERTY(QStringList history READ history NOTIFY changed)
    Q_PROPERTY(QString confirmationText READ confirmationText NOTIFY changed)
public:
    explicit CleanupModel(std::vector<diskman::CleanupRule> rules = diskman::defaultCleanupRules(), QObject* parent = nullptr);
    ~CleanupModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int,QByteArray> roleNames() const override;
    bool busy() const { return busy_; }
    bool executing() const { return executing_; }
    bool ready() const { return ready_; }
    int selectedCount() const;
    QString selectedBytes() const;
    QString totalText() const;
    QString status() const { return status_; }
    int previewIndex() const { return previewIndex_; }
    QVariantList preview() const { return preview_; }
    QString previewTitle() const;
    QString previewRoot() const;
    QStringList reportNotes() const { return reportNotes_; }
    QStringList history() const { return history_; }
    QString confirmationText() const;
    Q_INVOKABLE void scan();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void setSelected(int row, bool selected);
    Q_INVOKABLE void selectPreview(int row);
    Q_INVOKABLE void executeSelected();
signals:
    void changed();
    void previewChanged();
private:
    using Plan = std::shared_ptr<diskman::CleanupPlan>;
    struct ScanResult { Plan plan; QString error; };
    struct ExecResult { diskman::CleanupReport report; QString error; };
    enum Role { Title=Qt::UserRole+1, Description, Path, Risk, Count, Bytes, Selected, Selectable, State };
    void refreshRows();
    void refreshPreview();
    std::vector<diskman::CleanupRule> rules_;
    Plan plan_;
    std::vector<bool> selected_;
    std::shared_ptr<diskman::CleanupProgress> progress_;
    std::stop_source stop_;
    QFutureWatcher<ScanResult> scanWatcher_;
    QFutureWatcher<ExecResult> execWatcher_;
    QTimer timer_;
    QVariantList preview_;
    QStringList reportNotes_, history_;
    QString status_ = QStringLiteral("尚未扫描，所有分类默认不勾选");
    int previewIndex_ = 0;
    bool busy_ = false, ready_ = false, executing_ = false;
};
