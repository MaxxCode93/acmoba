#include "ui/widgets/FileIconProvider.h"

#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"

#include <QFileInfo>
#include <QPainter>
#include <QPixmap>

namespace fluxcopy::ui {

namespace {

enum class FileCategory { Folder, Image, Video, Audio, Doc };

FileCategory classifyFile(const QString& fileName, bool isDir) {
    if (isDir) return FileCategory::Folder;
    const QString ext = QFileInfo(fileName).suffix().toLower();
    if (ext == QLatin1String("jpg") || ext == QLatin1String("jpeg") || ext == QLatin1String("png") ||
        ext == QLatin1String("webp") || ext == QLatin1String("heic") || ext == QLatin1String("gif") ||
        ext == QLatin1String("dng") || ext == QLatin1String("raw")) {
        return FileCategory::Image;
    }
    if (ext == QLatin1String("mp4") || ext == QLatin1String("mkv") || ext == QLatin1String("mov") ||
        ext == QLatin1String("avi") || ext == QLatin1String("webm") || ext == QLatin1String("3gp")) {
        return FileCategory::Video;
    }
    if (ext == QLatin1String("mp3") || ext == QLatin1String("flac") || ext == QLatin1String("wav") ||
        ext == QLatin1String("m4a") || ext == QLatin1String("ogg") || ext == QLatin1String("opus")) {
        return FileCategory::Audio;
    }
    return FileCategory::Doc;
}

} // namespace

QIcon FileIconProvider::iconForEntry(const QString& fileName, bool isDirectory, const ThemeManager* theme) {
    const auto pal = theme ? theme->palette() : darkPalette();
    const FileCategory cat = classifyFile(fileName, isDirectory);

    QString iconName = QStringLiteral("doc");
    QColor stroke(pal.text2);
    switch (cat) {
    case FileCategory::Folder:
        iconName = QStringLiteral("folder");
        stroke = QColor(pal.mint);
        break;
    case FileCategory::Image:
        iconName = QStringLiteral("image");
        stroke = QColor(pal.cyan);
        break;
    case FileCategory::Video:
        iconName = QStringLiteral("video");
        stroke = QColor(QStringLiteral("#C77DFF"));
        break;
    case FileCategory::Audio:
        iconName = QStringLiteral("audio");
        stroke = QColor(pal.warn);
        break;
    case FileCategory::Doc:
        iconName = QStringLiteral("doc");
        stroke = QColor(pal.text2);
        break;
    }

    QPixmap out(28, 28);
    out.fill(Qt::transparent);
    QPainter p(&out);
    p.setRenderHint(QPainter::Antialiasing);

    QColor bg = stroke;
    bg.setAlpha(pal.isDark ? 30 : 24);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(QRectF(0, 0, 28, 28), 7, 7);

    const QPixmap inner = SvgIcons::pixmap(iconName, stroke, 15);
    p.drawPixmap(6, 6, inner);
    return QIcon(out);
}

} // namespace fluxcopy::ui
