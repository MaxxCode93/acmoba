#include "ui/theme/SvgIcons.h"

#include <QPainter>
#include <QSvgRenderer>

namespace fluxcopy::ui {

namespace {

QString svgBodyFor(const QString& name) {
    if (name == QStringLiteral("phone")) {
        return QStringLiteral("<rect x='6' y='2' width='12' height='20' rx='2.5'/><path d='M10 18h4'/>");
    }
    if (name == QStringLiteral("folder")) {
        return QStringLiteral("<path d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7z'/>");
    }
    if (name == QStringLiteral("clipboard")) {
        return QStringLiteral("<rect x='8' y='3' width='8' height='4' rx='1'/><path d='M16 5h2a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V7a2 2 0 0 1 2-2h2'/>");
    }
    if (name == QStringLiteral("settings")) {
        return QStringLiteral("<circle cx='12' cy='12' r='3'/><path d='M19.4 15a1.7 1.7 0 0 0 .3 1.9l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.9-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.9.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.9 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.9l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.9.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.9-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.9V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z'/>");
    }
    if (name == QStringLiteral("refresh")) {
        return QStringLiteral("<path d='M21 12a9 9 0 1 1-3-6.7M21 4v5h-5'/>");
    }
    if (name == QStringLiteral("new_folder")) {
        return QStringLiteral("<path d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v9a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V7z'/><path d='M12 11v6M9 14h6'/>");
    }
    if (name == QStringLiteral("upload")) {
        return QStringLiteral("<path d='M12 19V5M5 12l7-7 7 7'/><path d='M5 21h14'/>");
    }
    if (name == QStringLiteral("download")) {
        return QStringLiteral("<path d='M12 3v13M7 11l5 5 5-5M5 21h14'/>");
    }
    if (name == QStringLiteral("back")) {
        return QStringLiteral("<path d='M15 18l-6-6 6-6'/>");
    }
    if (name == QStringLiteral("forward")) {
        return QStringLiteral("<path d='M9 18l6-6-6-6'/>");
    }
    if (name == QStringLiteral("up")) {
        return QStringLiteral("<path d='M12 19V5M5 12l7-7 7 7'/>");
    }
    if (name == QStringLiteral("search")) {
        return QStringLiteral("<circle cx='11' cy='11' r='7'/><path d='M21 21l-4.3-4.3'/>");
    }
    if (name == QStringLiteral("list")) {
        return QStringLiteral("<path d='M8 6h13M8 12h13M8 18h13M3 6h.01M3 12h.01M3 18h.01'/>");
    }
    if (name == QStringLiteral("grid")) {
        return QStringLiteral("<rect x='3' y='3' width='7' height='7'/><rect x='14' y='3' width='7' height='7'/><rect x='3' y='14' width='7' height='7'/><rect x='14' y='14' width='7' height='7'/>");
    }
    if (name == QStringLiteral("sync")) {
        return QStringLiteral("<path d='M21 12a9 9 0 0 1-9 9M3 12a9 9 0 0 1 9-9'/><path d='M21 3v6h-6M3 21v-6h6'/>");
    }
    if (name == QStringLiteral("battery")) {
        return QStringLiteral("<rect x='2' y='7' width='18' height='10' rx='2'/><path d='M22 11v2'/>");
    }
    if (name == QStringLiteral("temp")) {
        return QStringLiteral("<path d='M14 14.76V5a2 2 0 0 0-4 0v9.76a4 4 0 1 0 4 0z'/>");
    }
    if (name == QStringLiteral("storage")) {
        return QStringLiteral("<rect x='2' y='4' width='20' height='16' rx='2'/><path d='M2 10h20'/>");
    }
    if (name == QStringLiteral("image")) {
        return QStringLiteral("<rect x='3' y='3' width='18' height='18' rx='2'/><circle cx='8.5' cy='8.5' r='1.5'/><path d='M21 15l-5-5L5 21'/>");
    }
    if (name == QStringLiteral("video")) {
        return QStringLiteral("<rect x='2' y='6' width='14' height='12' rx='2'/><path d='M22 8l-6 4 6 4V8z'/>");
    }
    if (name == QStringLiteral("audio")) {
        return QStringLiteral("<path d='M9 18V5l12-2v13'/><circle cx='6' cy='18' r='3'/><circle cx='18' cy='16' r='3'/>");
    }
    if (name == QStringLiteral("doc")) {
        return QStringLiteral("<path d='M14 2H6a2 2 0 0 0-2 2v16a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2V8z'/><path d='M14 2v6h6M8 13h8M8 17h5'/>");
    }
    if (name == QStringLiteral("pause")) {
        return QStringLiteral("<rect x='6' y='4' width='4' height='16'/><rect x='14' y='4' width='4' height='16'/>");
    }
    if (name == QStringLiteral("play")) {
        return QStringLiteral("<polygon points='6,4 20,12 6,20'/>");
    }
    if (name == QStringLiteral("close")) {
        return QStringLiteral("<path d='M6 6l12 12M18 6L6 18'/>");
    }
    if (name == QStringLiteral("min")) {
        return QStringLiteral("<path d='M5 12h14'/>");
    }
    if (name == QStringLiteral("max")) {
        return QStringLiteral("<rect x='5' y='5' width='14' height='14' rx='1'/>");
    }
    if (name == QStringLiteral("exit")) {
        return QStringLiteral("<path d='M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4M16 17l5-5-5-5M21 12H9'/>");
    }
    if (name == QStringLiteral("bolt")) {
        return QStringLiteral("<path d='M13 2L3 14h9l-1 8 10-12h-9l1-8z'/>");
    }
    if (name == QStringLiteral("warn")) {
        return QStringLiteral("<path d='M12 9v4M12 17h.01'/><path d='M10.3 3.9L1.8 18a2 2 0 0 0 1.7 3h17a2 2 0 0 0 1.7-3L13.7 3.9a2 2 0 0 0-3.4 0z'/>");
    }
    if (name == QStringLiteral("check")) {
        return QStringLiteral("<path d='M20 6L9 17l-5-5'/>");
    }
    if (name == QStringLiteral("arrow_right")) {
        return QStringLiteral("<path d='M5 12h14M13 6l6 6-6 6'/>");
    }
    if (name == QStringLiteral("chevron_down")) {
        return QStringLiteral("<path d='M6 9l6 6 6-6'/>");
    }
    if (name == QStringLiteral("chevron_up")) {
        return QStringLiteral("<path d='M18 15l-6-6-6 6'/>");
    }
    return QStringLiteral("<circle cx='12' cy='12' r='8'/>");
}

} // namespace

QPixmap SvgIcons::pixmap(const QString& name, const QColor& strokeColor, int sizePx) {
    const QString svg = QStringLiteral(
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' "
        "fill='none' stroke='%1' stroke-width='1.8' stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
                            .arg(strokeColor.name(QColor::HexRgb), svgBodyFor(name));
    QSvgRenderer renderer(svg.toUtf8());
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    renderer.render(&p);
    return pm;
}

QIcon SvgIcons::icon(const QString& name, const QColor& strokeColor, int sizePx) {
    return QIcon(pixmap(name, strokeColor, sizePx));
}

QPixmap SvgIcons::renderResource(const QString& resourcePath, int sizePx) {
    QSvgRenderer renderer(resourcePath);
    QPixmap pm(sizePx, sizePx);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    renderer.render(&p);
    return pm;
}

} // namespace fluxcopy::ui
