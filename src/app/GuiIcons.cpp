#include "GuiIcons.h"
#include "FileTypeCategories.h"

#include <QFileInfo>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPixmap>

namespace pearegui {

QIcon guiIcon(GuiIcon icon)
{
    static const QImage atlas(QStringLiteral(":/ui/icons.png"));
    static const QJsonObject layout = [] {
        QFile file(QStringLiteral(":/ui/icons.json"));
        if (!file.open(QIODevice::ReadOnly)) return QJsonObject();
        return QJsonDocument::fromJson(file.readAll()).object();
    }();
    static QHash<int, QIcon> icons;
    const int index = static_cast<int>(icon);
    const auto cached = icons.constFind(index);
    if (cached != icons.constEnd()) return cached.value();
    const QJsonArray frames = layout.value(QStringLiteral("frames")).toArray();
    if (index < 0 || index >= frames.size()) return {};
    QImage source = atlas;
    QJsonArray frame;
    if (frames.at(index).isObject()) {
        const QJsonObject asset = frames.at(index).toObject();
        if (!source.load(asset.value(QStringLiteral("file")).toString())) return {};
        if (source.width() != asset.value(QStringLiteral("width")).toInt() ||
            source.height() != asset.value(QStringLiteral("height")).toInt()) return {};
        frame = asset.value(QStringLiteral("rect")).toArray();
    } else {
        if (atlas.isNull() || atlas.width() != layout.value(QStringLiteral("width")).toInt() ||
            atlas.height() != layout.value(QStringLiteral("height")).toInt()) return {};
        frame = frames.at(index).toArray();
    }
    if (frame.size() != 4) return {};
    const QRect bounds(frame.at(0).toInt(), frame.at(1).toInt(), frame.at(2).toInt(), frame.at(3).toInt());
    if (bounds.isEmpty() || !source.rect().contains(bounds)) return {};
    const QImage image = source.copy(bounds);
    const QIcon result(QPixmap::fromImage(image));
    icons.insert(index, result);
    return result;
}

QIcon fileTypeIcon(const QString& fileName)
{
    static QHash<QString, QIcon> icons;
    const QString extension = QFileInfo(fileName).suffix().toLower();
    const auto cached = icons.constFind(extension);
    if (cached != icons.constEnd()) return cached.value();
    for (const auto& category : fileTypeCategories) {
        if (QString::fromLatin1(category.extensions).split(QLatin1Char(';'), Qt::SkipEmptyParts).contains(extension)) {
            const QIcon icon(QStringLiteral(":/filetypes/") + QString::fromLatin1(category.icon));
            icons.insert(extension, icon);
            return icon;
        }
    }
    const QIcon icon = guiIcon(GuiIcon::File);
    icons.insert(extension, icon);
    return icon;
}

}
