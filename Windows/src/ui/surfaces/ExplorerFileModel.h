#pragma once

#include "core/device/DeviceModels.h"

#include <QAbstractTableModel>
#include <QSet>
#include <QSortFilterProxyModel>
#include <QString>
#include <functional>
#include <vector>

namespace fluxcopy::ui {

class ThemeManager;

class ExplorerFileModel : public QAbstractTableModel {
    Q_OBJECT
public:
    enum Column {
        ColCheck = 0,
        ColName = 1,
        ColSize = 2,
        ColModified = 3,
        ColHash = 4,
        ColCount = 5
    };

    explicit ExplorerFileModel(const ThemeManager* theme, QObject* parent = nullptr);

    void setEntries(const QString& currentDir, std::vector<device::RemoteFileEntry> entries);
    void setDownloadForDragCallback(std::function<QStringList(const std::vector<device::RemoteFileEntry>&)> cb);

    const device::RemoteFileEntry* entryAt(int row) const;
    std::vector<device::RemoteFileEntry> checkedEntries() const;
    void toggleCheck(int row);
    void setAllChecked(bool checked);
    bool areAllChecked() const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

    static QString formatSize(int64_t bytes);

private:
    const ThemeManager* theme_{nullptr};
    QString currentDir_;
    std::vector<device::RemoteFileEntry> entries_;
    QSet<QString> checkedNames_;
    std::function<QStringList(const std::vector<device::RemoteFileEntry>&)> dragStageCb_;
};

class ExplorerFilterProxy : public QSortFilterProxyModel {
    Q_OBJECT
public:
    explicit ExplorerFilterProxy(QObject* parent = nullptr);
    void setSearchQuery(const QString& query);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override;
    bool lessThan(const QModelIndex& left, const QModelIndex& right) const override;

private:
    QString query_;
};

} // namespace fluxcopy::ui
