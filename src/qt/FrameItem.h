#pragma once
#include <QImage>
#include <QQuickPaintedItem>
#include <cstdint>
#include <vector>
/**
 * The game picture, and the mouse over it. A cartridge reads movement, not a position (prg32_read_mouse(),
 * ABI #180), so the item reports how far the pointer moved in game pixels. The two pointers can drift apart;
 * leaving the picture therefore pushes the cartridge's pointer to that side, where both meet again.
 */
class FrameItem : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(bool statusBarsEnabled READ statusBarsEnabled WRITE setStatusBarsEnabled NOTIFY
                   statusBarsEnabledChanged)
    Q_PROPERTY(QString statusText READ statusText WRITE setStatusText NOTIFY statusTextChanged)
    Q_PROPERTY(
        int framesPerSecond READ framesPerSecond WRITE setFramesPerSecond NOTIFY framesPerSecondChanged)
  public:
    /** Counts sent when the pointer leaves the picture: enough to cross it at a slow pointer speed. */
    static constexpr int LeaveCounts = 1000;
    explicit FrameItem(QQuickItem* parent = nullptr);
    void paint(QPainter* painter) override;
    void setFrame(const std::vector<uint16_t>& pixels);
    bool statusBarsEnabled() const {
        return statusBarsEnabled_;
    }
    QString statusText() const {
        return statusText_;
    }
    int framesPerSecond() const {
        return framesPerSecond_;
    }
    void setStatusBarsEnabled(bool enabled);
    void setStatusText(const QString& text);
    void setFramesPerSecond(int framesPerSecond);
    /** Give the running cartridge the pointer: hide the host's over the picture and take clicks. */
    void setMouseCaptured(bool captured);
    bool mouseCaptured() const {
        return mouseCaptured_;
    }
  signals:
    /** Movement in game pixels (+x right, +y down) and wheel notches (+ away from the user). */
    void mouseMoved(int dx, int dy, int wheel);
    /** The mouse buttons down now, as the PRG32_MOUSE_* bits. */
    void mouseButtonsChanged(int buttons);
    void statusBarsEnabledChanged();
    void statusTextChanged();
    void framesPerSecondChanged();

  protected:
    void hoverEnterEvent(QHoverEvent* event) override;
    void hoverMoveEvent(QHoverEvent* event) override;
    void hoverLeaveEvent(QHoverEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent* event) override;

  private:
    /** Where the 320x200 game picture is drawn, without the status bars. */
    QRectF gameRect() const;
    void trackPointer(QPointF position);
    void reportButtons(Qt::MouseButtons buttons);
    QImage image_;
    bool mouseCaptured_ = false, pointerKnown_ = false;
    QPointF pointer_;
    /** Movement and wheel turns still too small for a whole count. */
    QPointF movementRest_;
    int wheelRest_ = 0;
    bool statusBarsEnabled_ = false;
    QString statusText_ = "PRG32";
    int framesPerSecond_ = 0;
};
