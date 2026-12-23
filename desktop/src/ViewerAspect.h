#pragma once

#include <QObject>
#include <QPointer>
#include <QWindow>

// Only the video area scales. The title and navigation rows stay fixed.
class ViewerAspect : public QObject {
public:
    ~ViewerAspect() override { clear(); }
    void setFrame(QWindow *window, QSize frame, int rows);
    void clear();
    void toggleZoom();
    bool enabled() const { return m_window && !m_frame.isEmpty(); }

protected:
    bool eventFilter(QObject *, QEvent *) override;

private:
#ifdef Q_OS_WIN
    friend struct ViewerWindowProc;
    bool constrain(quintptr edge, qintptr rect);
    WId m_handle = 0;
#endif
    void adjust(bool center, bool rotated = false);
    void schedule();
    QPointer<QWindow> m_window;
    QSize m_frame;
    int m_rows = 0;
    bool m_pending = false;
    bool m_adjusting = false;
    QRect m_restore;
};
