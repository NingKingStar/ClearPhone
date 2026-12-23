#include "ViewerAspect.h"

#include <QEvent>
#include <QScreen>
#include <QScopedValueRollback>
#include <QTimer>
#include <algorithm>
#ifdef Q_OS_WIN
#include <windows.h>
#include <commctrl.h>

// WM_SIZING is sent synchronously inside the Windows modal resize loop.
struct ViewerWindowProc {
    static LRESULT CALLBACK handle(HWND hwnd, UINT message, WPARAM w, LPARAM l,
                                   UINT_PTR id, DWORD_PTR data)
    {
        auto *aspect = reinterpret_cast<ViewerAspect *>(data);
        if (message == WM_NCDESTROY) {
            RemoveWindowSubclass(hwnd, handle, id);
            aspect->m_handle = 0;
        } else if (aspect->enabled()) {
            if (message == WM_SIZING && aspect->constrain(w, l))
                return TRUE;
            if (message == WM_SYSCOMMAND && (w & 0xfff0) == SC_MAXIMIZE) {
                QTimer::singleShot(0, aspect, &ViewerAspect::toggleZoom);
                return 0;
            }
        }
        return DefSubclassProc(hwnd, message, w, l);
    }
};
#endif

namespace {
QSize videoSize(QSize frame, QSize proposed, QSize minimum, QSize maximum, bool fromWidth)
{
    const double ratio = double(frame.width()) / frame.height();
    const double upper = std::min(maximum.width() / ratio, double(maximum.height()));
    const double lower = std::min(upper, std::max(minimum.width() / ratio, double(minimum.height())));
    const double height = std::clamp(fromWidth ? proposed.width() / ratio : double(proposed.height()),
                                     lower, upper);
    return QSize(qMax(1, qRound(height * ratio)), qMax(1, qRound(height)));
}
}

void ViewerAspect::clear()
{
    if (m_window)
        m_window->removeEventFilter(this);
#ifdef Q_OS_WIN
    if (m_handle)
        RemoveWindowSubclass(reinterpret_cast<HWND>(m_handle), ViewerWindowProc::handle,
                             reinterpret_cast<UINT_PTR>(this));
    m_handle = 0;
#endif
    m_window.clear();
    m_frame = {};
    m_restore = {};
}

void ViewerAspect::setFrame(QWindow *window, QSize frame, int rows)
{
    if (!window || frame.isEmpty()) {
        clear();
        return;
    }
    if (m_window == window && m_frame == frame && rows == m_rows)
        return;
    if (m_window != window) {
        clear();
        m_window = window;
        window->installEventFilter(this);
#ifdef Q_OS_WIN
        m_handle = window->winId();
        SetWindowSubclass(reinterpret_cast<HWND>(m_handle), ViewerWindowProc::handle,
                          reinterpret_cast<UINT_PTR>(this), reinterpret_cast<DWORD_PTR>(this));
#endif
    }
    const bool rotated = !m_frame.isEmpty()
        && (m_frame.width() > m_frame.height()) != (frame.width() > frame.height());
    m_frame = frame;
    m_rows = rows;
    if (rotated)
        m_restore = {};
    adjust(true, rotated);
}

void ViewerAspect::schedule()
{
    if (m_pending || m_adjusting)
        return;
    m_pending = true;
    QTimer::singleShot(0, this, [this] {
        m_pending = false;
        if (enabled())
            adjust(false);
    });
}

bool ViewerAspect::eventFilter(QObject *, QEvent *event)
{
    if (event->type() == QEvent::Resize || event->type() == QEvent::WindowStateChange
        || event->type() == QEvent::Show || event->type() == QEvent::DevicePixelRatioChange
        || event->type() == QEvent::ScreenChangeInternal)
        schedule();
    return false;
}

void ViewerAspect::adjust(bool center, bool rotated)
{
    if (!enabled() || m_adjusting || m_window->windowState() == Qt::WindowMinimized)
        return;
    QScopedValueRollback<bool> guard(m_adjusting, true);
    auto *w = m_window.data();
    if (w->windowState() == Qt::WindowMaximized) {
        w->showNormal();
        m_restore = w->geometry();
        center = true;
    }
    const QRect work = w->screen()->availableGeometry();
    const QMargins margins = w->frameMargins();
    const QSize rows(0, m_rows);
    const QSize maximum = work.marginsRemoved(margins).size() - rows;
    const QSize area = w->size() - rows;
    const bool wide = m_frame.width() > m_frame.height();
    // Keep native drag rounding intact, including fractional screen scales.
    const double error = qAbs(double(area.width()) * m_frame.height()
                              - double(area.height()) * m_frame.width());
    if (!center && m_restore.isNull() && error <= qMax(m_frame.width(), m_frame.height())
        && area.width() <= maximum.width() && area.height() <= maximum.height())
        return;
    QSize requested = m_restore.isNull() ? area : maximum;
    if (rotated)
        requested.transpose();
    const QSize size = videoSize(m_frame, requested, w->minimumSize() - rows, maximum, wide) + rows;
    if (size != w->size())
        w->resize(size);
    if (center || !m_restore.isNull())
        w->setFramePosition(work.center() - QPoint(w->frameGeometry().width() / 2,
                                                   w->frameGeometry().height() / 2));
}

void ViewerAspect::toggleZoom()
{
    if (!enabled())
        return;
    if (m_restore.isValid()) {
        const QRect old = m_restore;
        m_restore = {};
        m_window->setGeometry(old);
    } else {
        m_restore = m_window->geometry();
        adjust(true);
    }
}

#ifdef Q_OS_WIN
bool ViewerAspect::constrain(quintptr edge, qintptr proposed)
{
    const HWND hwnd = reinterpret_cast<HWND>(m_handle);
    RECT outer{}, client{};
    MONITORINFO monitor{sizeof(MONITORINFO)};
    if (!GetWindowRect(hwnd, &outer) || !GetClientRect(hwnd, &client)
        || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
        return false;
    m_restore = {};
    auto &rect = *reinterpret_cast<RECT *>(proposed);
    const auto scale = m_window->devicePixelRatio();
    const int rows = qRound(m_rows * scale);
    const QSize chrome(outer.right - outer.left - client.right,
                       outer.bottom - outer.top - client.bottom + rows);
    const auto &work = monitor.rcWork;
    const QSize available = QSize(work.right - work.left, work.bottom - work.top) - chrome;
    const QSize proposal = QSize(rect.right - rect.left, rect.bottom - rect.top) - chrome;
    const QSize minimum = m_window->minimumSize() * scale - QSize(0, rows);
    const bool corner = edge != WMSZ_LEFT && edge != WMSZ_RIGHT
        && edge != WMSZ_TOP && edge != WMSZ_BOTTOM;
    const bool width = corner ? qAbs(proposal.width() - client.right)
                                 >= qAbs(proposal.height() + rows - client.bottom)
                              : edge == WMSZ_LEFT || edge == WMSZ_RIGHT;
    const QSize size = videoSize(m_frame, proposal, minimum, available, width) + chrome;
    if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT)
        rect.left = rect.right - size.width();
    else
        rect.right = rect.left + size.width();
    if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT)
        rect.top = rect.bottom - size.height();
    else
        rect.bottom = rect.top + size.height();
    return true;
}
#endif
