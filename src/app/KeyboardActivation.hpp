#pragma once
#include <QObject>

class QQuickWindow;

// Makes keyboard-focused (Tab/Shift+Tab) controls respond to Enter/Return and
// Space. Qt Quick Controls only activate buttons with Space, and ClipCut binds
// Space to Play/pause, so a Tab-focused button otherwise has no activation key.
// Only applies while the control shows keyboard focus (visualFocus), so Space
// keeps playing/pausing after a mouse click leaves focus on a button.
class KeyboardActivation : public QObject {
    Q_OBJECT
public:
    explicit KeyboardActivation(QQuickWindow *window);
protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
private:
    QQuickWindow *m_window;
};
