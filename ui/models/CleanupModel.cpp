#include "CleanupModel.h"
#include "core/VolumeInfo.h"
#include <QDateTime>
#include <QSettings>
#include <QVariantMap>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>

namespace {
QString text(const std::wstring& s) { return QString::fromStdWString(s); }
QString bytes(std::uint64_t n) { return text(diskman::formatBytes(n)); }
}
CleanupModel::CleanupModel(std::vector<diskman::CleanupRule> rules, QObject* parent) : QAbstractListModel(parent),
    rules_(std::move(rules)), selected_(rules_.size(), false) {
    QSettings settings;
    history_ = settings.value("cleanup/history").toStringList();
    if (history_.size() > 10) history_ = history_.mid(0, 10);
    if (rules_.empty()) status_ = QStringLiteral("无法定位当前用户的本地应用数据目录");
    timer_.setInterval(150);
    connect(&timer_, &QTimer::timeout, this, &CleanupModel::changed);
    connect(&scanWatcher_, &QFutureWatcher<ScanResult>::finished, this, [this] {
        auto result = scanWatcher_.result();
        timer_.stop(); busy_ = false;
        plan_ = std::move(result.plan);
        ready_ = plan_ && !plan_->cancelled && plan_->groups.size() == rules_.size();
        if (!result.error.isEmpty()) status_ = QStringLiteral("扫描失败：") + result.error;
        else if (!ready_) status_ = QStringLiteral("扫描已取消，请重新扫描");
        else {
            const bool limited = std::any_of(plan_->groups.begin(), plan_->groups.end(), [](const auto& g) { return g.limited; });
            status_ = limited ? QStringLiteral("扫描完成（部分范围达到扫描上限）· 请先预览") :
                               QStringLiteral("扫描完成 · 请先预览再勾选需要清理的分类");
        }
        std::fill(selected_.begin(), selected_.end(), false);
        previewIndex_ = 0;
        if (plan_) for (std::size_t i = 0; i < plan_->groups.size(); ++i)
            if (!plan_->groups[i].files.empty()) { previewIndex_ = static_cast<int>(i); break; }
        refreshRows(); refreshPreview();
    });
    connect(&execWatcher_, &QFutureWatcher<ExecResult>::finished, this, [this] {
        auto result = execWatcher_.result();
        timer_.stop(); busy_ = false; executing_ = false; ready_ = false;
        const auto& report = result.report;
        if (!result.error.isEmpty()) status_ = QStringLiteral("清理异常，请重新扫描：") + result.error;
        else status_ = QStringLiteral("%1 · 删除请求成功 %2 项 / 跳过 %3 项 / 未处理 %4 项 · 对应分配 %5")
            .arg(report.cancelled ? QStringLiteral("已停止") : QStringLiteral("清理结束"))
            .arg(report.removed).arg(report.skipped).arg(report.selected - report.removed - report.skipped)
            .arg(bytes(report.removedAllocation));
        reportNotes_.clear();
        for (const auto& note : report.notes) reportNotes_.append(text(note));
        history_.prepend(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") + "  " + status_);
        if (history_.size() > 10) history_.removeLast();
        QSettings settings;
        settings.setValue("cleanup/history", history_);
        // The approved plan is single-use; a fresh scan is required before any further deletion.
        plan_.reset();
        std::fill(selected_.begin(), selected_.end(), false);
        refreshRows(); refreshPreview();
    });
}
CleanupModel::~CleanupModel() {
    stop_.request_stop();
    scanWatcher_.waitForFinished(); execWatcher_.waitForFinished();
}
int CleanupModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(rules_.size());
}
QHash<int,QByteArray> CleanupModel::roleNames() const {
    return {{Title,"ruleTitle"},{Description,"ruleDescription"},{Path,"rulePath"},{Risk,"riskText"},
        {Count,"fileCount"},{Bytes,"estimatedBytes"},{Selected,"checked"},{Selectable,"canSelect"},{State,"ruleState"}};
}
QVariant CleanupModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()) return {};
    const auto i = static_cast<std::size_t>(index.row());
    const auto& rule = rules_[i];
    const auto* group = plan_ && i < plan_->groups.size() ? &plan_->groups[i] : nullptr;
    switch (role) {
    case Title: return text(rule.name);
    case Description: return text(rule.description);
    case Path: return text(rule.root);
    case Risk: return rule.risk == diskman::CleanupRisk::cautious ? QStringLiteral("谨慎清理") : QStringLiteral("应用缓存");
    case Count: return group ? QString::number(group->files.size()) + QStringLiteral(" 项") : QStringLiteral("—");
    case Bytes: return group && group->available ? bytes(group->allocatedBytes) : QStringLiteral("—");
    case Selected: return selected_[i];
    case Selectable: return ready_ && !busy_ && group && group->available && !group->files.empty();
    case State:
        if (!group) return busy_ ? QStringLiteral("扫描中") : QStringLiteral("未扫描");
        if (!group->available) return QStringLiteral("目录不存在或不可访问");
        return QStringLiteral("%1 跳过 · %2 错误%3").arg(group->skipped).arg(group->errors)
            .arg(group->limited ? QStringLiteral(" · 已达上限") : QString());
    default: return {};
    }
}
int CleanupModel::selectedCount() const {
    if (!plan_) return 0;
    int count = 0;
    for (std::size_t i = 0; i < plan_->groups.size(); ++i)
        if (selected_[i]) count += static_cast<int>(plan_->groups[i].files.size());
    return count;
}
QString CleanupModel::selectedBytes() const {
    std::uint64_t n = 0;
    if (plan_) for (std::size_t i = 0; i < plan_->groups.size(); ++i)
        if (selected_[i]) n += plan_->groups[i].allocatedBytes;
    return bytes(n);
}
QString CleanupModel::totalText() const {
    if (executing_ && progress_) return QStringLiteral("已检查 %1 / %2 项").arg(progress_->processed.load()).arg(selectedCount());
    if (busy_ && progress_) return QStringLiteral("已检查 %1 项 · 候选 %2 项 · %3")
        .arg(progress_->inspected.load()).arg(progress_->candidates.load()).arg(bytes(progress_->allocatedBytes.load()));
    if (!plan_) return QStringLiteral("仅扫描当前用户的固定规则目录");
    std::uint64_t count = 0, total = 0;
    for (const auto& group : plan_->groups) { count += group.files.size(); total += group.allocatedBytes; }
    return QStringLiteral("候选 %1 项 · 文件分配合计 %2").arg(count).arg(bytes(total));
}
QString CleanupModel::confirmationText() const {
    QStringList categories;
    if (plan_) for (std::size_t i = 0; i < plan_->groups.size(); ++i)
        if (selected_[i]) categories.append(text(plan_->groups[i].rule.name) +
            QStringLiteral("（%1 项）").arg(plan_->groups[i].files.size()));
    return QStringLiteral("永久删除以下分类在本次扫描清单中的 %1 个文件（分配空间 %2）。不进入回收站，无法撤销。\n\n%3\n\n"
        "建议先关闭相关应用。已变化、正在使用或不符合规则的文件会被跳过；实际释放空间可能不同。")
        .arg(selectedCount()).arg(selectedBytes(), categories.join("\n"));
}
QString CleanupModel::previewTitle() const {
    return previewIndex_ >= 0 && previewIndex_ < rowCount() ? text(rules_[static_cast<std::size_t>(previewIndex_)].name) : QString();
}
QString CleanupModel::previewRoot() const {
    return previewIndex_ >= 0 && previewIndex_ < rowCount() ? text(rules_[static_cast<std::size_t>(previewIndex_)].root) : QString();
}
void CleanupModel::refreshRows() {
    if (rowCount()) emit dataChanged(index(0), index(rowCount()-1));
    emit changed();
}
void CleanupModel::refreshPreview() {
    preview_.clear();
    if (plan_ && previewIndex_ >= 0 && static_cast<std::size_t>(previewIndex_) < plan_->groups.size()) {
        for (const auto& file : plan_->groups[static_cast<std::size_t>(previewIndex_)].files)
            preview_.append(QVariantMap{{"path", text(file.relativePath)}, {"size", bytes(file.allocatedBytes)},
                {"logical", bytes(file.logicalBytes)}});
    }
    emit previewChanged();
}
void CleanupModel::scan() {
    if (busy_ || rules_.empty()) return;
    plan_.reset(); reportNotes_.clear(); std::fill(selected_.begin(), selected_.end(), false);
    stop_ = {}; progress_ = std::make_shared<diskman::CleanupProgress>();
    const auto progress = progress_;
    const auto rules = rules_;
    const auto token = stop_.get_token();
    busy_ = true; ready_ = false; executing_ = false;
    status_ = QStringLiteral("正在只读扫描固定规则目录…");
    refreshRows(); refreshPreview(); timer_.start();
    scanWatcher_.setFuture(QtConcurrent::run([rules,token,progress]() -> ScanResult {
        try { return {std::make_shared<diskman::CleanupPlan>(diskman::scanCleanup(rules,token,*progress)), {}}; }
        catch(const std::exception& error) { return {{},QString::fromLocal8Bit(error.what())}; }
        catch(...) { return {{},QStringLiteral("未知错误")}; }
    }));
}
void CleanupModel::cancel() {
    if (!busy_) return;
    stop_.request_stop();
    status_ = QStringLiteral("正在停止…");
    emit changed();
}
void CleanupModel::setSelected(int row, bool selected) {
    if (!ready_ || busy_ || row < 0 || row >= rowCount() || !plan_) return;
    const auto i = static_cast<std::size_t>(row);
    if (plan_->groups[i].files.empty() || !plan_->groups[i].available) return;
    selected_[i] = selected;
    emit dataChanged(index(row),index(row),{Selected}); emit changed();
}
void CleanupModel::selectPreview(int row) {
    if (row < 0 || row >= rowCount() || row == previewIndex_) return;
    previewIndex_ = row; refreshPreview();
}
void CleanupModel::executeSelected() {
    if (busy_ || !ready_ || !plan_ || !selectedCount()) return;
    const auto plan = plan_;
    const auto selected = selected_;
    stop_ = {}; progress_ = std::make_shared<diskman::CleanupProgress>();
    const auto progress = progress_;
    const auto token = stop_.get_token();
    busy_ = true; executing_ = true; ready_ = false;
    status_ = QStringLiteral("正在重新校验并清理已确认的文件…");
    refreshRows(); timer_.start();
    execWatcher_.setFuture(QtConcurrent::run([plan,selected,token,progress]() -> ExecResult {
        try { return {diskman::executeCleanup(*plan,selected,token,*progress), {}}; }
        catch(const std::exception& error) { return {{},QString::fromLocal8Bit(error.what())}; }
        catch(...) { return {{},QStringLiteral("未知错误")}; }
    }));
}
