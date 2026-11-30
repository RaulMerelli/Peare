#pragma once

#include <QIcon>
#include <QString>

namespace pearegui {

enum class GuiIcon {
    OpenFile, OpenFolder, CreateArchive, AddFiles, Extract,
    TestArchive, Preview, Delete, Back, Forward,
    Up, Tree, FolderClosed, FolderOpen, File,
    ZoomIn, ZoomOut, Fit, ActualSize, Refresh, Find
};

QIcon guiIcon(GuiIcon icon);
QIcon fileTypeIcon(const QString& fileName);

}
