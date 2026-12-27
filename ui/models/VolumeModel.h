#pragma once
#include "core/VolumeInfo.h"
#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QVariantMap>

class VolumeModel final : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(int count READ count NOTIFY volumesChanged)
    Q_PROPERTY(int revision READ revision NOTIFY volumesChanged)
public:
    explicit VolumeModel(QObject* parent = nullptr);
    ~VolumeModel() override;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return rowCount(); }
    bool busy() const noexcept { return busy_; }
    QString error() const { return error_; }
    int revision() const noexcept { return revision_; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap details(const QString& root) const;
signals:
    void busyChanged();
    void errorChanged();
    void volumesChanged();
private:
    struct Result { std::vector<diskman::VolumeInfo> volumes; QString error; };
    enum Role { Root = Qt::UserRole + 1, Label, FileSystem, Kind, Accessible, Used,
                Total, Free, Ratio, Status, VolumeFree };
    std::vector<diskman::VolumeInfo> volumes_;
    QFutureWatcher<Result> watcher_;
    QString error_;
    bool busy_ = false;
    int revision_ = 0;
};

