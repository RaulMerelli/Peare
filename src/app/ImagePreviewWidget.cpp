#include "ImagePreviewWidget.h"
#include "GuiIcons.h"

#include <QAction>
#include <QBrush>
#include <QColor>
#include <QFontMetrics>
#include <QComboBox>
#include <QGraphicsPixmapItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLabel>
#include <QKeySequence>
#include <QList>
#include <QListWidget>
#include <QPair>
#include <QPainter>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabWidget>
#include <QToolButton>
#include <QTransform>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <functional>

namespace {
class FontSamplesOverview final : public QWidget {
public:
    FontSamplesOverview(const QVector<QImage>& images, QWidget* parent) : QWidget(parent), images_(images) {
        setObjectName(QStringLiteral("fontSamplesOverview"));
        setProperty("sampleCount", images.size());
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::white);
        QFont labelFont = font();
        labelFont.setBold(true);
        painter.setFont(labelFont);
        const int labelHeight = QFontMetrics(labelFont).height() + 4;
        int maximumWidth = 1;
        int totalHeight = 0;
        for (const auto& image : images_) {
            maximumWidth = qMax(maximumWidth, image.width());
            totalHeight += image.height();
        }
        const int availableHeight = qMax(1, height() - 16 - images_.size() * (labelHeight + 8));
        const qreal scale = qMin(qreal(1.0), qMin(qMax(1, width() - 16) / qreal(maximumWidth),
                                                 availableHeight / qreal(qMax(1, totalHeight))));
        painter.setRenderHint(QPainter::SmoothPixmapTransform, scale < 1.0);
        qreal y = 8;
        QVariantList bounds;
        for (int i = 0; i < images_.size(); ++i) {
            painter.setPen(Qt::black);
            painter.drawText(QRectF(8, y, width() - 16, labelHeight), Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("%1x").arg(i + 1));
            y += labelHeight;
            const QRectF target(8, y, images_[i].width() * scale, images_[i].height() * scale);
            painter.drawImage(target, images_[i]);
            bounds.append(target);
            y += target.height() + 8;
        }
        setProperty("sampleRects", bounds);
    }

private:
    QVector<QImage> images_;
};

class ImageView final : public QGraphicsView {
public:
    explicit ImageView(QWidget* parent) : QGraphicsView(parent) {}
    std::function<void()> resized;
    std::function<void(qreal)> zoomRequested;

protected:
    void resizeEvent(QResizeEvent* event) override {
        QGraphicsView::resizeEvent(event);
        if (resized) resized();
    }
    void wheelEvent(QWheelEvent* event) override {
        if (event->modifiers() & Qt::ControlModifier) {
            const int delta = event->angleDelta().y() ? event->angleDelta().y() : event->pixelDelta().y();
            if (zoomRequested && delta) zoomRequested(delta > 0 ? 1.25 : 0.8);
            event->accept();
        } else QGraphicsView::wheelEvent(event);
    }
};
}

ImagePreviewWidget::ImagePreviewWidget(const QImage& image, QWidget* parent)
    : ImagePreviewWidget(QVector<QImage>{image}, parent)
{
}

ImagePreviewWidget::ImagePreviewWidget(const QVector<QImage>& images, QWidget* parent, bool fontSamples)
    : QWidget(parent), images_(images)
{
    setObjectName(QStringLiteral("imagePreviewWidget"));
    setMinimumHeight(160);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);
    int selected = 0;
    for (int i = 1; i < images_.size(); ++i) {
        if (quint64(images_[i].width()) * images_[i].height() >
            quint64(images_[selected].width()) * images_[selected].height()) selected = i;
    }
    const QImage image = images_.isEmpty() ? QImage() : images_.at(selected);
    imageSize_ = image.size();
    QComboBox* frames = nullptr;
    if (images_.size() > 1) {
        frames = new QComboBox(this);
        frames->setObjectName(QStringLiteral("imageFrameSelector"));
        for (int i = 0; i < images_.size(); ++i) {
            const auto& frame = images_.at(i);
            frames->addItem(QStringLiteral("%1 / %2  -  %3 x %4 px")
                .arg(i + 1).arg(images_.size()).arg(frame.width()).arg(frame.height()), frame.size());
        }
        frames->setCurrentIndex(selected);
        frames->setToolTip(QStringLiteral("Image or layer"));
        layout->addWidget(frames);
    }
    auto* tools = new QWidget(this);
    auto* controls = new QHBoxLayout(tools);
    controls->setContentsMargins(0, 0, 0, 0);
    controls->setSpacing(2);
    dimensions_ = new QLabel(QStringLiteral("%1 x %2 px").arg(image.width()).arg(image.height()), tools);
    dimensions_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    controls->addWidget(dimensions_);
    controls->addStretch(1);
    auto button = [&](const QString& name, const QString& title, pearegui::GuiIcon icon) {
        auto* action = new QAction(pearegui::guiIcon(icon), title, this);
        action->setObjectName(name);
        auto* tool = new QToolButton(tools);
        tool->setDefaultAction(action);
        tool->setAutoRaise(true);
        tool->setIconSize(QSize(22, 22));
        tool->setFixedSize(28, 28);
        controls->addWidget(tool);
        return action;
    };
    auto* minus = button(QStringLiteral("imageZoomOut"), QStringLiteral("Zoom out (Ctrl+-)"), pearegui::GuiIcon::ZoomOut);
    auto* plus = button(QStringLiteral("imageZoomIn"), QStringLiteral("Zoom in (Ctrl++)"), pearegui::GuiIcon::ZoomIn);
    zoom_ = new QSpinBox(tools);
    zoom_->setObjectName(QStringLiteral("imageZoomPercent"));
    zoom_->setRange(1, 1600);
    zoom_->setSuffix(QStringLiteral("%"));
    zoom_->setKeyboardTracking(false);
    zoom_->setFixedWidth(78);
    zoom_->setToolTip(QStringLiteral("Image zoom"));
    controls->addWidget(zoom_);
    fitAction_ = button(QStringLiteral("imageFit"), QStringLiteral("Fit image (Ctrl+0)"), pearegui::GuiIcon::Fit);
    actualAction_ = button(QStringLiteral("imageActualSize"), QStringLiteral("Actual size (Ctrl+1)"), pearegui::GuiIcon::ActualSize);
    fitAction_->setCheckable(true);
    actualAction_->setCheckable(true);
    layout->addWidget(tools);
    auto* view = new ImageView(this);
    view_ = view;
    view_->setObjectName(QStringLiteral("imagePreviewView"));
    view_->setFrameShape(QFrame::NoFrame);
    view_->setDragMode(QGraphicsView::ScrollHandDrag);
    view_->setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    view_->setResizeAnchor(QGraphicsView::AnchorViewCenter);
    auto* scene = new QGraphicsScene(view_);
    pixels_ = scene->addPixmap(QPixmap::fromImage(image));
    scene->setSceneRect(QRectF(QPointF(0, 0), QSizeF(image.size())));
    view_->setScene(scene);
    view_->setProperty("frameIndex", selected);
    QPixmap checker(16, 16);
    checker.fill(QColor(QStringLiteral("#ffffff")));
    {
        QPainter painter(&checker);
        painter.fillRect(0, 0, 8, 8, QColor(QStringLiteral("#e8ecec")));
        painter.fillRect(8, 8, 8, 8, QColor(QStringLiteral("#e8ecec")));
    }
    view_->setBackgroundBrush(QBrush(checker));
    if (images_.size() > 1) {
        auto* tabs = new QTabWidget(this);
        tabs->setObjectName(QStringLiteral("imageViewTabs"));
        tabs->setDocumentMode(true);
        tabs->addTab(view_, fontSamples ? QStringLiteral("Single size") : QStringLiteral("Image"));
        if (fontSamples) {
            tabs->addTab(new FontSamplesOverview(images_, tabs), QStringLiteral("All sizes"));
            connect(tabs, &QTabWidget::currentChanged, this, [frames, tools](int index) {
                if (frames) frames->setVisible(index == 0);
                tools->setVisible(index == 0);
            });
            tabs->setCurrentIndex(1);
        } else {
            auto* overview = new QListWidget(tabs);
            overview->setObjectName(QStringLiteral("imageOverview"));
            overview->setViewMode(QListView::IconMode);
            overview->setResizeMode(QListView::Adjust);
            overview->setMovement(QListView::Static);
            overview->setWrapping(true);
            overview->setWordWrap(true);
            overview->setTextElideMode(Qt::ElideNone);
            overview->setIconSize(QSize(144, 144));
            overview->setGridSize(QSize(180, 214));
            overview->setSpacing(4);
            for (int i = 0; i < images_.size(); ++i) {
                const auto& original = images_.at(i);
                const auto thumbnail = original.scaled(144, 144, Qt::KeepAspectRatio,
                    original.width() <= 64 ? Qt::FastTransformation : Qt::SmoothTransformation);
                auto* item = new QListWidgetItem(QIcon(QPixmap::fromImage(thumbnail)),
                    QStringLiteral("%1 / %2\n%3 x %4 px").arg(i + 1).arg(images_.size())
                        .arg(original.width()).arg(original.height()), overview);
                item->setToolTip(QStringLiteral("Inspect image %1").arg(i + 1));
            }
            tabs->addTab(overview, QStringLiteral("All images (%1)").arg(images_.size()));
            connect(overview, &QListWidget::itemActivated, this, [this, overview, tabs, frames](QListWidgetItem* item) {
                if (frames) frames->setCurrentIndex(overview->row(item));
                tabs->setCurrentIndex(0);
            });
        }
        layout->addWidget(tabs, 1);
    } else layout->addWidget(view_, 1);
    view->resized = [this] { if (fit_) fitImage(); };
    view->zoomRequested = [this](qreal factor) { applyScale(view_->transform().m11() * factor, false); };
    connect(plus, &QAction::triggered, this, [this] { applyScale(view_->transform().m11() * 1.25, false); });
    connect(minus, &QAction::triggered, this, [this] { applyScale(view_->transform().m11() * 0.8, false); });
    connect(fitAction_, &QAction::triggered, this, [this] { fitImage(); });
    connect(actualAction_, &QAction::triggered, this, [this] { applyScale(1.0, false); });
    connect(zoom_, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this,
            [this](int percent) { applyScale(percent / 100.0, false); });
    if (frames) connect(frames, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
                        this, [this](int index) { setFrame(index); });
    const QList<QPair<QAction*, QString>> shortcuts = {{plus, QStringLiteral("Ctrl++")},
        {minus, QStringLiteral("Ctrl+-")}, {fitAction_, QStringLiteral("Ctrl+0")},
        {actualAction_, QStringLiteral("Ctrl+1")}};
    for (const auto& entry : shortcuts) {
        entry.first->setShortcut(QKeySequence(entry.second));
        entry.first->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        addAction(entry.first);
    }
    fitImage();
}

void ImagePreviewWidget::setFrame(int index)
{
    if (index < 0 || index >= images_.size()) return;
    const QImage& image = images_.at(index);
    imageSize_ = image.size();
    pixels_->setPixmap(QPixmap::fromImage(image));
    view_->scene()->setSceneRect(QRectF(QPointF(0, 0), QSizeF(imageSize_)));
    view_->setProperty("frameIndex", index);
    dimensions_->setText(QStringLiteral("%1 x %2 px").arg(image.width()).arg(image.height()));
    if (fit_) fitImage(); else applyScale(view_->transform().m11(), false);
}

void ImagePreviewWidget::applyScale(qreal scale, bool fit)
{
    if (imageSize_.isEmpty()) return;
    fit_ = fit;
    scale = qBound(fit ? qreal(0.000000001) : qreal(0.01), scale, qreal(16.0));
    view_->setHorizontalScrollBarPolicy(fit ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    view_->setVerticalScrollBarPolicy(fit ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
    view_->setRenderHint(QPainter::SmoothPixmapTransform, scale < 1.0);
    view_->setTransform(QTransform::fromScale(scale, scale));
    view_->setProperty("imageScale", scale);
    view_->setProperty("fitMode", fit);
    QSignalBlocker blocker(zoom_);
    zoom_->setValue(qRound(scale * 100.0));
    fitAction_->setChecked(fit);
    actualAction_->setChecked(!fit && qFuzzyCompare(scale, qreal(1.0)));
}

void ImagePreviewWidget::fitImage()
{
    if (imageSize_.isEmpty()) return;
    const qreal horizontal = qMax(1, view_->viewport()->width() - 8) / qreal(imageSize_.width());
    const qreal vertical = qMax(1, view_->viewport()->height() - 8) / qreal(imageSize_.height());
    applyScale(qMin(qreal(1.0), qMin(horizontal, vertical)), true);
}
