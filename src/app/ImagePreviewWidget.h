#pragma once

#include <QImage>
#include <QWidget>
#include <QVector>

class QAction;
class QGraphicsView;
class QGraphicsPixmapItem;
class QLabel;
class QSpinBox;

class ImagePreviewWidget final : public QWidget {
public:
    explicit ImagePreviewWidget(const QImage& image, QWidget* parent = nullptr);
    explicit ImagePreviewWidget(const QVector<QImage>& images, QWidget* parent = nullptr, bool fontSamples = false);

private:
    void applyScale(qreal scale, bool fit);
    void fitImage();
    void setFrame(int index);

    QGraphicsView* view_ = nullptr;
    QSpinBox* zoom_ = nullptr;
    QGraphicsPixmapItem* pixels_ = nullptr;
    QLabel* dimensions_ = nullptr;
    QVector<QImage> images_;
    QAction* fitAction_ = nullptr;
    QAction* actualAction_ = nullptr;
    QSize imageSize_;
    bool fit_ = true;
};
