#include "ui/surfaces/ExplorerFileModel.h"

#include "ui/theme/ThemeManager.h"
#include "ui/widgets/FileIconProvider.h"

#include <QColor>
#include <QDateTime>
#include <QFont>
#include <QMimeData>
#include <QUrl>
#include <set>

namespace fluxcopy::ui {

ExplorerFileModel::ExplorerFileModel(const ThemeManager* theme, QObject* parent)
    : QAbstractTableModel(parent), theme_(theme) {}

void ExplorerFileModel::setEntries(const QString& currentDir, std::vector<device::RemoteFileEntry> entries) {
    beginResetModel();
    currentDir_ = currentDir;
    entries_ = std::move(entries);
    checkedNames_.clear();
    endResetModel();
}

void ExplorerFileModel::setDownloadForDragCallback(
    std::function<QStringList(const std::vector<device::RemoteFileEntry>&)> cb) {
    dragStageCb_ = std::move(cb);
}

const device::RemoteFileEntry* ExplorerFileModel::entryAt(int row) const {
    if (row < 0 || row >= static_cast<int>(entries_.size())) return nullptr;
    return &entries_[static_cast<size_t>(row)];
}

std::vector<device::RemoteFileEntry> ExplorerFileModel::checkedEntries() const {
    std::vector<device::RemoteFileEntry> out;
    for (const auto& e : entries_) {
        if (checkedNames_.contains(QString::fromStdString(e.name))) {
            out.push_back(e);
        }
    }
    return out;
}

void ExplorerFileModel::toggleCheck(int row) {
    if (row < 0 || row >= static_cast<int>(entries_.size())) return;
    const QString name = QString::fromStdString(entries_[static_cast<size_t>(row)].name);
    if (checkedNames_.contains(name)) checkedNames_.remove(name);
    else checkedNames_.insert(name);
    emit dataChanged(index(row, ColCheck), index(row, ColCheck));
}

void ExplorerFileModel::setAllChecked(bool checked) {
    if (entries_.empty()) return;
    checkedNames_.clear();
    if (checked) {
        for (const auto& e : entries_) {
            checkedNames_.insert(QString::fromStdString(e.name));
        }
    }
    emit dataChanged(index(0, ColCheck), index(rowCount() - 1, ColCheck));
}

bool ExplorerFileModel::areAllChecked() const {
    return !entries_.empty() && checkedNames_.size() == static_cast<qsizetype>(entries_.size());
}

int ExplorerFileModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : static_cast<int>(entries_.size());
}

int ExplorerFileModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : ColCount;
}

QVariant ExplorerFileModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() >= static_cast<int>(entries_.size())) return {};
    const auto& e = entries_[static_cast<size_t>(index.row())];
    const QString name = QString::fromStdString(e.name);

    if (role == Qt::UserRole) {
        return e.isDirectory;
    }
    if (role == Qt::UserRole + 1) {
        return static_cast<qint64>(e.sizeBytes);
    }
    if (role == Qt::UserRole + 2) {
        return static_cast<qint64>(e.mtimeMs);
    }

    if (index.column() == ColCheck) {
        if (role == Qt::CheckStateRole) {
            return checkedNames_.contains(name) ? Qt::Checked : Qt::Unchecked;
        }
        return {};
    }

    if (index.column() == ColName) {
        if (role == Qt::DisplayRole) return name;
        if (role == Qt::DecorationRole) return FileIconProvider::iconForEntry(name, e.isDirectory, theme_);
        if (role == Qt::ForegroundRole && checkedNames_.contains(name) && theme_) {
            return QColor(theme_->palette().cyan);
        }
        return {};
    }

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColSize:
            return e.isDirectory ? QStringLiteral("—") : formatSize(e.sizeBytes);
        case ColModified:
            return (e.isDirectory || e.mtimeMs <= 0)
                ? QStringLiteral("—")
                : QDateTime::fromMSecsSinceEpoch(e.mtimeMs).toString(QStringLiteral("dd/MM/yyyy HH:mm"));
        case ColHash:
            return e.isDirectory ? QString() : QStringLiteral("xxHash64");
        default:
            return {};
        }
    }

    if (role == Qt::ForegroundRole && theme_) {
        if (index.column() == ColHash && !e.isDirectory) {
            return QColor(theme_->palette().mint);
        }
        if (index.column() == ColSize || index.column() == ColModified) {
            return QColor(theme_->palette().text3);
        }
    }

    if (role == Qt::FontRole && (index.column() == ColSize || index.column() == ColModified || index.column() == ColHash)) {
        QFont f(QStringLiteral("Cascadia Code"));
        f.setPixelSize(11);
        return f;
    }

    return {};
}

QVariant ExplorerFileModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case ColCheck: return QString();
    case ColName: return QStringLiteral("Nombre");
    case ColSize: return QStringLiteral("Tamaño");
    case ColModified: return QStringLiteral("Modificado");
    case ColHash: return QStringLiteral("Hash");
    default: return {};
    }
}

Qt::ItemFlags ExplorerFileModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) return Qt::NoItemFlags;
    Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    if (index.column() == ColCheck) f |= Qt::ItemIsUserCheckable;
    const auto& e = entries_[static_cast<size_t>(index.row())];
    if (!e.isDirectory) f |= Qt::ItemIsDragEnabled;
    return f;
}

QStringList ExplorerFileModel::mimeTypes() const {
    return {QStringLiteral("text/uri-list")};
}

QMimeData* ExplorerFileModel::mimeData(const QModelIndexList& indexes) const {
    if (!dragStageCb_ || indexes.isEmpty()) return nullptr;
    std::set<int> rows;
    for (const auto& idx : indexes) {
        if (idx.isValid()) rows.insert(idx.row());
    }
    std::vector<device::RemoteFileEntry> files;
    for (int r : rows) {
        if (const auto* e = entryAt(r)) {
            if (!e->isDirectory) files.push_back(*e);
        }
    }
    if (files.empty()) return nullptr;

    const QStringList stagedPaths = dragStageCb_(files);
    if (stagedPaths.isEmpty()) return nullptr;

    QList<QUrl> urls;
    for (const QString& p : stagedPaths) {
        urls.append(QUrl::fromLocalFile(p));
    }
    auto* mime = new QMimeData();
    mime->setUrls(urls);
    return mime;
}

QString ExplorerFileModel::formatSize(int64_t bytes) {
    if (bytes < 1024) return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024LL * 1024) return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    if (bytes < 1024LL * 1024 * 1024) return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(bytes / (1024.0 * 1024.0 * 1024.0), 0, 'f', 2);
}

ExplorerFilterProxy::ExplorerFilterProxy(QObject* parent) : QSortFilterProxyModel(parent) {}

void ExplorerFilterProxy::setSearchQuery(const QString& query) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 10, 0)
    beginFilterChange();
    query_ = query.trimmed();
    endFilterChange(QSortFilterProxyModel::Direction::Rows);
#else
    query_ = query.trimmed();
    invalidateFilter();
#endif
}

bool ExplorerFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const {
    if (query_.isEmpty()) return true;
    const QModelIndex idx = sourceModel()->index(sourceRow, ExplorerFileModel::ColName, sourceParent);
    return idx.data(Qt::DisplayRole).toString().contains(query_, Qt::CaseInsensitive);
}

bool ExplorerFilterProxy::lessThan(const QModelIndex& left, const QModelIndex& right) const {
    const bool leftDir = left.data(Qt::UserRole).toBool();
    const bool rightDir = right.data(Qt::UserRole).toBool();
    if (leftDir != rightDir) return leftDir;

    const int col = left.column();
    if (col == ExplorerFileModel::ColSize) {
        return left.data(Qt::UserRole + 1).toLongLong() < right.data(Qt::UserRole + 1).toLongLong();
    }
    if (col == ExplorerFileModel::ColModified) {
        return left.data(Qt::UserRole + 2).toLongLong() < right.data(Qt::UserRole + 2).toLongLong();
    }
    return QString::localeAwareCompare(
               left.siblingAtColumn(ExplorerFileModel::ColName).data(Qt::DisplayRole).toString(),
               right.siblingAtColumn(ExplorerFileModel::ColName).data(Qt::DisplayRole).toString()) < 0;
}

} // namespace fluxcopy::ui
