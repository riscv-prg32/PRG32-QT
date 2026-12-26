#include "FrameItem.h"
#include "Runtime.h"
#include <QCursor>
#include <QFontDatabase>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPointingDevice>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
namespace {
constexpr qreal GameWidth = 320, GameHeight = 200;
/** Height with the two 20-pixel status bars. */
constexpr qreal GameHeightWithBars = 240;
constexpr Qt::MouseButtons ReportedButtons =
    Qt::LeftButton | Qt::RightButton | Qt::MiddleButton | Qt::BackButton | Qt::ForwardButton;
/** Qt also makes mouse and hover events from touches; those are not a mouse. */
bool fromMouse(const QSinglePointEvent* event) {
    const QInputDevice::DeviceType type = event->pointingDevice()->type();
    return type == QInputDevice::DeviceType::Mouse || type == QInputDevice::DeviceType::TouchPad;
}
} // namespace
FrameItem::FrameItem(QQuickItem* parent) : QQuickPaintedItem(parent) {
    setAcceptHoverEvents(true);
}
void FrameItem::setFrame(const std::vector<uint16_t>& p) {
    QImage im(320, 200, QImage::Format_RGB888);
    for (int y = 0; y < 200; y++) {
        auto* row = im.scanLine(y);
        for (int x = 0; x < 320; x++) {
            uint16_t c = p[y * 320 + x];
            row[x * 3 + 0] = uint8_t(((c >> 11) & 31) * 255 / 31);
            row[x * 3 + 1] = uint8_t(((c >> 5) & 63) * 255 / 63);
            row[x * 3 + 2] = uint8_t((c & 31) * 255 / 31);
        }
    }
    image_ = std::move(im);
    update();
}
void FrameItem::paint(QPainter* p) {
    p->setRenderHint(QPainter::SmoothPixmapTransform, false);
    p->fillRect(boundingRect(), Qt::black);
    if (!image_.isNull()) {
        const QRectF game = gameRect();
        const qreal scale = game.width() / GameWidth;
        if (statusBarsEnabled_) {
            const qreal bandHeight = 20.0 * scale;
            const QRectF dest = game.adjusted(0, -bandHeight, 0, bandHeight);
            p->fillRect(QRectF(dest.left(), dest.top(), dest.width(), bandHeight), Qt::black);
            p->fillRect(QRectF(dest.left(), dest.bottom() - bandHeight, dest.width(), bandHeight), Qt::black);
            QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
            font.setPixelSize(std::max(1, int(8.0 * scale)));
            p->setFont(font);
            p->setPen(QColor(0, 255, 255));
            p->drawText(QRectF(dest.left() + 4.0 * scale, dest.top(), dest.width(), bandHeight),
                        Qt::AlignVCenter | Qt::AlignLeft,
                        QString("FPS:%1").arg(framesPerSecond_));
            p->setPen(QColor(0, 255, 0));
            p->drawText(QRectF(dest.left() + 4.0 * scale,
                               dest.bottom() - bandHeight,
                               dest.width() - 8.0 * scale,
                               bandHeight),
                        Qt::AlignVCenter | Qt::AlignLeft,
                        statusText_.isEmpty() ? QStringLiteral("PRG32") : statusText_);
        }
        p->drawImage(game, image_);
    }
}
QRectF FrameItem::gameRect() const {
    QSizeF size(GameWidth, statusBarsEnabled_ ? GameHeightWithBars : GameHeight);
    size.scale(boundingRect().size(), Qt::KeepAspectRatio);
    const qreal gameHeight = size.width() * GameHeight / GameWidth;
    return {(width() - size.width()) / 2, (height() - gameHeight) / 2, size.width(), gameHeight};
}
void FrameItem::setMouseCaptured(bool captured) {
    if (mouseCaptured_ == captured)
        return;
    mouseCaptured_ = captured;
    setAcceptedMouseButtons(captured ? ReportedButtons : Qt::NoButton);
    if (captured)
        setCursor(Qt::BlankCursor);
    else
        unsetCursor();
}
void FrameItem::trackPointer(QPointF position) {
    const qreal scale = gameRect().width() / GameWidth;
    if (pointerKnown_ && scale > 0) {
        const QPointF moved = (position - pointer_) / scale + movementRest_;
        const QPointF whole(std::trunc(moved.x()), std::trunc(moved.y()));
        movementRest_ = moved - whole;
        if (!whole.isNull())
            emit mouseMoved(int(whole.x()), int(whole.y()), 0);
    }
    pointer_ = position;
    pointerKnown_ = true;
}
void FrameItem::reportButtons(Qt::MouseButtons buttons) {
    int mask = 0;
    if (buttons & Qt::LeftButton)
        mask |= prg32::Runtime::MouseLeft;
    if (buttons & Qt::RightButton)
        mask |= prg32::Runtime::MouseRight;
    if (buttons & Qt::MiddleButton)
        mask |= prg32::Runtime::MouseMiddle;
    if (buttons & Qt::BackButton)
        mask |= prg32::Runtime::MouseBack;
    if (buttons & Qt::ForwardButton)
        mask |= prg32::Runtime::MouseForward;
    emit mouseButtonsChanged(mask);
}
void FrameItem::hoverEnterEvent(QHoverEvent* event) {
    if (!fromMouse(event))
        return;
    // Movement outside the picture does not count.
    pointerKnown_ = false;
    trackPointer(event->position());
}
void FrameItem::hoverMoveEvent(QHoverEvent* event) {
    if (fromMouse(event))
        trackPointer(event->position());
}
void FrameItem::hoverLeaveEvent(QHoverEvent*) {
    if (!pointerKnown_)
        return;
    pointerKnown_ = false;
    movementRest_ = {};
    // The side it left by is the nearest one to where it was last seen.
    const QRectF game = gameRect();
    const qreal left = pointer_.x() - game.left(), right = game.right() - pointer_.x();
    const qreal top = pointer_.y() - game.top(), bottom = game.bottom() - pointer_.y();
    const qreal nearest = std::min({left, right, top, bottom});
    if (nearest == left)
        emit mouseMoved(-LeaveCounts, 0, 0);
    else if (nearest == right)
        emit mouseMoved(LeaveCounts, 0, 0);
    else if (nearest == top)
        emit mouseMoved(0, -LeaveCounts, 0);
    else
        emit mouseMoved(0, LeaveCounts, 0);
}
void FrameItem::mousePressEvent(QMouseEvent* event) {
    if (!mouseCaptured_ || !fromMouse(event)) {
        event->ignore();
        return;
    }
    trackPointer(event->position());
    reportButtons(event->buttons());
}
void FrameItem::mouseMoveEvent(QMouseEvent* event) {
    trackPointer(event->position());
}
void FrameItem::mouseReleaseEvent(QMouseEvent* event) {
    trackPointer(event->position());
    reportButtons(event->buttons());
}
void FrameItem::mouseDoubleClickEvent(QMouseEvent* event) {
    // Qt sends the second press of a double click as this event too.
    mousePressEvent(event);
}
void FrameItem::mouseUngrabEvent() {
    reportButtons(Qt::NoButton);
}
void FrameItem::wheelEvent(QWheelEvent* event) {
    if (!mouseCaptured_) {
        event->ignore();
        return;
    }
    // Qt counts an eighth of a degree; most wheels turn 15 degrees a notch. Touchpads send small parts.
    wheelRest_ += event->angleDelta().y();
    const int notches = wheelRest_ / QWheelEvent::DefaultDeltasPerStep;
    wheelRest_ %= QWheelEvent::DefaultDeltasPerStep;
    if (notches != 0)
        emit mouseMoved(0, 0, notches);
}
void FrameItem::setStatusBarsEnabled(bool enabled) {
    if (statusBarsEnabled_ == enabled)
        return;
    statusBarsEnabled_ = enabled;
    update();
    emit statusBarsEnabledChanged();
}
void FrameItem::setStatusText(const QString& text) {
    if (statusText_ == text)
        return;
    statusText_ = text;
    update();
    emit statusTextChanged();
}
void FrameItem::setFramesPerSecond(int framesPerSecond) {
    if (framesPerSecond_ == framesPerSecond)
        return;
    framesPerSecond_ = framesPerSecond;
    update();
    emit framesPerSecondChanged();
}
