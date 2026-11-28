#include "app/KeyboardActivation.hpp"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QQuickItem>
#include <QQuickWindow>

namespace {

enum class Kind { None, Button, ComboBox };

// The control classes are private Qt API, so identify them by class name.
Kind keyboardControl(QQuickItem *item)
{
    if (!item || !item->isEnabled() || !item->property("visualFocus").toBool()) return Kind::None;
    if (item->inherits("QQuickComboBox")) return Kind::ComboBox;
    if (item->inherits("QQuickAbstractButton")) return Kind::Button;
    return Kind::None;
}

bool isActivationKey(int key) { return key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space; }

bool hasModifiers(const QKeyEvent *event)
{
    return event->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
}

} // namespace

KeyboardActivation::KeyboardActivation(QQuickWindow *window) : QObject(window), m_window(window)
{
    // ShortcutOverride goes to the focused item and KeyPress to the window, so
    // watch at application level and match either target for this window.
    QCoreApplication::instance()->installEventFilter(this);
}

bool KeyboardActivation::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyPress) return false;
    auto *item = m_window->activeFocusItem();
    if (watched != (event->type() == QEvent::KeyPress ? static_cast<QObject *>(m_window) : item)) return false;
    auto *key = static_cast<QKeyEvent *>(event);
    if (!isActivationKey(key->key()) || hasModifiers(key)) return false;
    const auto kind = keyboardControl(item);
    if (kind == Kind::None) return false;

    if (event->type() == QEvent::ShortcutOverride) {
        // Claim the key so the Space play shortcut does not take it from the control.
        event->accept();
        return true;
    }
    if (key->key() == Qt::Key_Space) return false; // Qt's own Space handling now receives it.
    if (kind == Kind::ComboBox) {
        // An open popup handles Enter itself (accepting the highlighted entry).
        auto *popup = item->property("popup").value<QObject *>();
        if (!popup || popup->property("visible").toBool()) return false;
        QMetaObject::invokeMethod(popup, "open");
        return true;
    }
    if (key->isAutoRepeat()) return true;
    QMetaObject::invokeMethod(item, "click");
    return true;
}
