// The mouse over the game picture (src/qt/FrameItem.*): game-pixel movement, buttons, the wheel, touches that
// are not a mouse, and the push to the side the pointer leaves by, for prg32_read_mouse() (ABI #180).
// CI builds tests as Release, which defines NDEBUG; keep the checks active in every configuration.
#undef NDEBUG
#include "FrameItem.h"
#include "Runtime.h"
#include <QCursor>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QMouseEvent>
#include <QPointingDevice>
#include <QWheelEvent>
#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>

namespace {
// Not local to main(): a lambda's default argument may not use a local constant.
constexpr auto Mouse = QInputDevice::DeviceType::Mouse;
constexpr auto Touch = QInputDevice::DeviceType::TouchScreen;
struct Movement {
    int dx, dy, wheel;
    bool operator==(const Movement&) const = default;
};
const QPointingDevice& device(QInputDevice::DeviceType type) {
    using Pointer = QPointingDevice::PointerType;
    static const QPointingDevice mouse(QStringLiteral("test mouse"),
                                       1,
                                       QInputDevice::DeviceType::Mouse,
                                       Pointer::Cursor,
                                       QInputDevice::Capability::Position,
                                       1,
                                       5);
    static const QPointingDevice touch(QStringLiteral("test touch screen"),
                                       2,
                                       QInputDevice::DeviceType::TouchScreen,
                                       Pointer::Finger,
                                       QInputDevice::Capability::Position,
                                       1,
                                       0);
    return type == QInputDevice::DeviceType::Mouse ? mouse : touch;
}
} // namespace

int main(int argc, char** argv) {
    QGuiApplication application(argc, argv);
    FrameItem item;
    // Twice the game's size with black bars above and below: the picture starts at y = 100.
    item.setSize(QSizeF(640, 600));
    std::vector<Movement> moves;
    std::vector<int> buttons;
    QObject::connect(&item, &FrameItem::mouseMoved, &item, [&moves](int dx, int dy, int wheel) {
        moves.push_back({dx, dy, wheel});
    });
    QObject::connect(
        &item, &FrameItem::mouseButtonsChanged, &item, [&buttons](int mask) { buttons.push_back(mask); });
    const auto hover = [&item](QEvent::Type type, QPointF position, QInputDevice::DeviceType from) {
        QHoverEvent event(type, position, position, position, Qt::NoModifier, &device(from));
        QCoreApplication::sendEvent(&item, &event);
    };
    const auto click = [&item](QEvent::Type type,
                               QPointF position,
                               Qt::MouseButtons held,
                               QInputDevice::DeviceType from = Mouse) {
        QMouseEvent event(type, position, position, Qt::LeftButton, held, Qt::NoModifier, &device(from));
        QCoreApplication::sendEvent(&item, &event);
        return event.isAccepted();
    };
    const auto wheel = [&item](int eighths) {
        QWheelEvent event({}, {}, {}, {0, eighths}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&item, &event);
        return event.isAccepted();
    };

    // 1. Entering sets the start; movement is in game pixels, and halves are not lost.
    hover(QEvent::HoverEnter, {100, 200}, Mouse);
    assert(moves.empty());
    hover(QEvent::HoverMove, {110, 196}, Mouse);
    assert(moves == std::vector<Movement>({{5, -2, 0}}));
    moves.clear();
    hover(QEvent::HoverMove, {111, 196}, Mouse);
    assert(moves.empty());
    hover(QEvent::HoverMove, {112, 196}, Mouse);
    assert(moves == std::vector<Movement>({{1, 0, 0}}));
    moves.clear();

    // 2. A finger is not a mouse.
    hover(QEvent::HoverMove, {300, 300}, Touch);
    assert(moves.empty());

    // 3. Clicks and the wheel stay with the page until a cartridge reads the mouse.
    assert(!click(QEvent::MouseButtonPress, {112, 196}, Qt::LeftButton) && !wheel(120));
    assert(buttons.empty() && moves.empty() && item.cursor().shape() == Qt::ArrowCursor);
    item.setMouseCaptured(true);
    assert(item.cursor().shape() == Qt::BlankCursor);
    assert(!click(QEvent::MouseButtonPress, {112, 196}, Qt::LeftButton, Touch) && buttons.empty());
    assert(click(QEvent::MouseButtonPress, {112, 196}, Qt::LeftButton));
    click(QEvent::MouseMove, {120, 196}, Qt::LeftButton);
    click(QEvent::MouseButtonRelease, {120, 196}, Qt::NoButton);
    click(QEvent::MouseButtonDblClick, {120, 196}, Qt::RightButton | Qt::ForwardButton);
    click(QEvent::MouseButtonRelease, {120, 196}, Qt::NoButton);
    using prg32::Runtime;
    assert(buttons ==
           std::vector<int>({Runtime::MouseLeft, 0, Runtime::MouseRight | Runtime::MouseForward, 0}));
    assert(moves == std::vector<Movement>({{4, 0, 0}}));
    moves.clear();

    // 4. The wheel counts notches, also from a touchpad's small parts.
    assert(wheel(240) && wheel(-120) && wheel(-60) && wheel(-60));
    assert(moves == std::vector<Movement>({{0, 0, 2}, {0, 0, -1}, {0, 0, -1}}));
    moves.clear();

    // 5. Leaving pushes the cartridge's pointer to that side; coming back elsewhere moves nothing.
    const std::vector<std::pair<QPointF, Movement>> sides = {{{3, 300}, {-FrameItem::LeaveCounts, 0, 0}},
                                                             {{637, 300}, {FrameItem::LeaveCounts, 0, 0}},
                                                             {{300, 104}, {0, -FrameItem::LeaveCounts, 0}},
                                                             {{300, 496}, {0, FrameItem::LeaveCounts, 0}}};
    for (const auto& [last, push] : sides) {
        hover(QEvent::HoverEnter, last, Mouse);
        moves.clear();
        hover(QEvent::HoverLeave, {-1, -1}, Mouse);
        assert(moves == std::vector<Movement>({push}));
    }
    moves.clear();
    hover(QEvent::HoverEnter, {400, 300}, Mouse);
    assert(moves.empty());
    item.setMouseCaptured(false);
    assert(item.cursor().shape() == Qt::ArrowCursor);
    std::puts("PRG32-QT mouse input checks passed");
}
