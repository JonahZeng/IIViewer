// Windows 平台独有的原生窗口逻辑：无边框窗口、DWM 阴影/边框、Win11 贴靠布局、
// 以及处理 WM_NCHITTEST / WM_NCCALCSIZE 等原生消息。
// 其他平台由本文件末尾的空实现兜底，调用点无需条件编译。

#include "IIViewer.h"
#include "TitleBar.h"

#ifdef Q_OS_WINDOWS

#include <QMenuBar>
#include <QStyle>
#include <QWindow>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <dwmapi.h>
#include <windows.h>
#include <windowsx.h>

namespace
{
#ifdef DWMWA_BORDER_COLOR
constexpr DWORD kDwmwaBorderColor = DWMWA_BORDER_COLOR;
#else
constexpr DWORD kDwmwaBorderColor = 34;
#endif

#ifdef DWMWA_COLOR_NONE
constexpr COLORREF kDwmwaColorNone = DWMWA_COLOR_NONE;
#else
constexpr COLORREF kDwmwaColorNone = 0xFFFFFFFEU;
#endif

HWND hwndFromWinId(WId id)
{
    return reinterpret_cast<HWND>(id); // NOLINT(performance-no-int-to-ptr)
}

template <typename T>
T *lparamToPtr(LPARAM lp)
{
    return reinterpret_cast<T *>(lp); // NOLINT(performance-no-int-to-ptr)
}

bool isWindows11OrGreater()
{
    static int result = -1;
    if (result >= 0)
    {
        return result == 1;
    }
    result = 0;
    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll != nullptr)
    {
        using RtlGetVersionPtr = NTSTATUS (WINAPI *)(PRTL_OSVERSIONINFOW);
        auto RtlGetVersion = reinterpret_cast<RtlGetVersionPtr>(GetProcAddress(ntdll, "RtlGetVersion"));
        if (RtlGetVersion != nullptr)
        {
            RTL_OSVERSIONINFOW ver = {};
            ver.dwOSVersionInfoSize = sizeof(ver);
            if (RtlGetVersion(&ver) == 0)
            {
                if (ver.dwMajorVersion == 10 && ver.dwMinorVersion == 0 && ver.dwBuildNumber >= 22000)
                {
                    result = 1;
                }
            }
        }
    }
    return result == 1;
}

int frameBorderWidth(HWND hwnd)
{
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

int frameBorderHeight(HWND hwnd)
{
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

void updateNativeShadow(HWND hwnd, bool maximized)
{
    BOOL compositionEnabled = FALSE;
    if (FAILED(DwmIsCompositionEnabled(&compositionEnabled)) || compositionEnabled == FALSE)
    {
        return;
    }

    COLORREF borderColor = kDwmwaColorNone;
    if (isWindows11OrGreater())
    {
        DWORD colorizationColor = 0;
        BOOL opaqueBlend = FALSE;
        if (SUCCEEDED(DwmGetColorizationColor(&colorizationColor, &opaqueBlend)))
        {
            borderColor = (opaqueBlend != FALSE) ? colorizationColor : (colorizationColor & 0x00FFFFFFU);
        }
    }
    DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &borderColor, sizeof(borderColor));

    MARGINS margins = {0, 0, 0, 0};
    if (!maximized && isWindows11OrGreater())
    {
        margins.cyTopHeight = 1;
    }
    DwmExtendFrameIntoClientArea(hwnd, &margins);
}

bool isCaptionButtonHitTest(const WPARAM wParam)
{
    return wParam == HTMAXBUTTON || wParam == HTMINBUTTON || wParam == HTCLOSE;
}

QPushButton *captionButtonFromHitTest(const WPARAM wParam, TitleBar *titleBar)
{
    if (titleBar == nullptr)
    {
        return nullptr;
    }
    switch (wParam)
    {
    case HTMAXBUTTON: return titleBar->getMaximizeButton();
    case HTMINBUTTON: return titleBar->getMinimizeButton();
    case HTCLOSE:     return titleBar->getCloseButton();
    default:          return nullptr;
    }
}

void setNcButtonHover(QPushButton *btn, bool hover)
{
    if (btn == nullptr)
    {
        return;
    }
    btn->setProperty("ncHover", hover);
    btn->style()->unpolish(btn);
    btn->style()->polish(btn);
    btn->update();
}

void updateNcHoveredButton(QPushButton *&ncHoveredButton, QPushButton *targetBtn)
{
    if (targetBtn == ncHoveredButton)
    {
        return;
    }
    if (ncHoveredButton != nullptr)
    {
        setNcButtonHover(ncHoveredButton, false);
    }
    if (targetBtn != nullptr)
    {
        setNcButtonHover(targetBtn, true);
    }
    ncHoveredButton = targetBtn;
}

int captionHitTestForWidget(const QWidget *hitWidget)
{
    if (hitWidget == nullptr)
    {
        return 0;
    }
    const QString objectName = hitWidget->objectName();
    if (objectName == QLatin1String("titleBarMaximizeButton"))
    {
        return HTMAXBUTTON;
    }
    if (objectName == QLatin1String("titleBarMinimizeButton"))
    {
        return HTMINBUTTON;
    }
    if (objectName == QLatin1String("titleBarCloseButton"))
    {
        return HTCLOSE;
    }
    return 0;
}

int resizeBorderHitTest(HWND hwnd, LONG xPos, LONG yPos)
{
    RECT windowRect{};
    GetWindowRect(hwnd, &windowRect);
    const int resizeBorderWidth = frameBorderWidth(hwnd);
    const int resizeBorderHeight = frameBorderHeight(hwnd);

    const bool onLeft = xPos >= windowRect.left && xPos < windowRect.left + resizeBorderWidth;
    const bool onRight = xPos < windowRect.right && xPos >= windowRect.right - resizeBorderWidth;
    const bool onTop = yPos >= windowRect.top && yPos < windowRect.top + resizeBorderHeight;
    const bool onBottom = yPos < windowRect.bottom && yPos >= windowRect.bottom - resizeBorderHeight;

    if (onTop && onLeft)     { return HTTOPLEFT; }
    if (onTop && onRight)    { return HTTOPRIGHT; }
    if (onBottom && onLeft)  { return HTBOTTOMLEFT; }
    if (onBottom && onRight) { return HTBOTTOMRIGHT; }
    if (onLeft)              { return HTLEFT; }
    if (onRight)             { return HTRIGHT; }
    if (onTop)               { return HTTOP; }
    if (onBottom)            { return HTBOTTOM; }
    return 0;
}

#if QT_VERSION_MAJOR < 6
using NativeResultType = long;
#else
using NativeResultType = qintptr;
#endif

bool handleNcHitTest(const MSG *msg, TitleBar *titleBar, bool maximized, NativeResultType *result)
{
    const LONG xPos = GET_X_LPARAM(msg->lParam);
    const LONG yPos = GET_Y_LPARAM(msg->lParam);
#if QT_VERSION_MAJOR >= 6
    const UINT dpi = GetDpiForWindow(msg->hwnd);
    const qreal dpr = dpi / 96.0;
    const QPoint globalPos(qRound(xPos / dpr), qRound(yPos / dpr));
#else
    const QPoint globalPos(xPos, yPos);
#endif
    const QPoint titleBarPos = titleBar != nullptr ? titleBar->mapFromGlobal(globalPos) : QPoint();
    const bool inTitleBar = titleBar != nullptr && titleBar->rect().contains(titleBarPos);
    QWidget *hitWidget = inTitleBar ? titleBar->childAt(titleBarPos) : nullptr;

    if (const int htCaptionBtn = captionHitTestForWidget(hitWidget); htCaptionBtn != 0)
    {
        *result = htCaptionBtn;
        return true;
    }

    if (!maximized)
    {
        if (const int htBorder = resizeBorderHitTest(msg->hwnd, xPos, yPos); htBorder != 0)
        {
            *result = htBorder;
            return true;
        }
    }

    if (inTitleBar)
    {
        const bool hitInteractiveWidget = hitWidget != nullptr &&
            (qobject_cast<QPushButton *>(hitWidget) != nullptr ||
             qobject_cast<QMenuBar *>(hitWidget) != nullptr);
        if (!hitInteractiveWidget)
        {
            *result = HTCAPTION;
            return true;
        }
    }
    return false;
}

bool handleNcCalcSize(const MSG *msg, NativeResultType *result)
{
    if (msg->wParam == 0)
    {
        return false;
    }
    static bool firstNcCalc = true;
    if (firstNcCalc)
    {
        firstNcCalc = false;
        *result = 0;
        return false;
    }
    auto *params = lparamToPtr<NCCALCSIZE_PARAMS>(msg->lParam);
    const int borderWidth = frameBorderWidth(msg->hwnd);
    const int borderHeight = frameBorderHeight(msg->hwnd);
    const bool maximized = IsZoomed(msg->hwnd) != FALSE;
    const bool keepVisualFrame = maximized || isWindows11OrGreater();
    int topInset = 0;
    if (maximized)
    {
        topInset = borderHeight;
    }
    else if (keepVisualFrame)
    {
        topInset = 1;
    }
    params->rgrc[0].left += keepVisualFrame ? borderWidth : 0;
    params->rgrc[0].top += topInset;
    params->rgrc[0].right -= keepVisualFrame ? borderWidth : 0;
    params->rgrc[0].bottom -= keepVisualFrame ? borderHeight : 0;
    *result = 0;
    return true;
}

bool handleGetMinMaxInfo(const MSG *msg, NativeResultType *result)
{
    auto *minMaxInfo = lparamToPtr<MINMAXINFO>(msg->lParam);
    HMONITOR monitor = MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST);
    if (monitor == nullptr)
    {
        return false;
    }
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(MONITORINFO);
    GetMonitorInfo(monitor, &monitorInfo);
    const RECT workArea = monitorInfo.rcWork;
    const RECT monitorArea = monitorInfo.rcMonitor;
    const int borderWidth = frameBorderWidth(msg->hwnd);
    const int borderHeight = frameBorderHeight(msg->hwnd);

    minMaxInfo->ptMaxPosition.x = workArea.left - monitorArea.left - borderWidth;
    minMaxInfo->ptMaxPosition.y = workArea.top - monitorArea.top - borderHeight;
    minMaxInfo->ptMaxSize.x = workArea.right - workArea.left + (borderWidth * 2);
    minMaxInfo->ptMaxSize.y = workArea.bottom - workArea.top + (borderHeight * 2);
    minMaxInfo->ptMaxTrackSize = minMaxInfo->ptMaxSize;
    *result = 0;
    return true;
}
bool handleCaptionButtonUp(const MSG *msg, NativeResultType *result)
{
    if (!isCaptionButtonHitTest(msg->wParam))
    {
        return false;
    }
    WPARAM sc = 0;
    if (msg->wParam == HTMAXBUTTON)
    {
        sc = (IsZoomed(msg->hwnd) != FALSE) ? SC_RESTORE : SC_MAXIMIZE;
    }
    else if (msg->wParam == HTMINBUTTON)
    {
        sc = SC_MINIMIZE;
    }
    else if (msg->wParam == HTCLOSE)
    {
        sc = SC_CLOSE;
    }
    if (sc != 0)
    {
        SendMessage(msg->hwnd, WM_SYSCOMMAND, sc, 0);
    }
    *result = 0;
    return true;
}
} // namespace

void IIViewer::applyNativeWindowFlags()
{
    setWindowFlags(Qt::Window | Qt::WindowTitleHint | Qt::WindowSystemMenuHint | Qt::CustomizeWindowHint | Qt::WindowMinimizeButtonHint | Qt::WindowMaximizeButtonHint | Qt::WindowCloseButtonHint);
}

void IIViewer::applyNativeSnapLayout()
{
    winId();
    if (isWindows11OrGreater())
    {
        HWND hwnd = hwndFromWinId(winId());
        constexpr int DWMWA_WINDOW_TREATMENT_POLICY = 20;
        int snapValue = 2;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_TREATMENT_POLICY, &snapValue, sizeof(snapValue));
    }
}

void IIViewer::refreshNativeShadow()
{
    updateNativeShadow(hwndFromWinId(winId()), isMaximized());
}

void IIViewer::initNativeFrame()
{
    static bool nativeFrameInitialized = false;
    if (!nativeFrameInitialized)
    {
        nativeFrameInitialized = true;
        HWND hwnd = hwndFromWinId(winId());
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
    updateNativeShadow(hwndFromWinId(winId()), isMaximized());
}

#if QT_VERSION_MAJOR < 6
bool IIViewer::nativeEvent(const QByteArray &eventType, void *message, long *result)
#else
bool IIViewer::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
#endif
{
    Q_UNUSED(eventType);
    const auto *msg = static_cast<MSG *>(message);
    if (msg == nullptr)
    {
        return false;
    }

    switch (msg->message)
    {
    case WM_NCHITTEST:
        if (handleNcHitTest(msg, ui.titleBar, isMaximized(), result))
        {
            return true;
        }
        break;
    case WM_NCMOUSEMOVE:
        updateNcHoveredButton(ncHoveredButton, captionButtonFromHitTest(msg->wParam, ui.titleBar));
        *result = 0;
        return true;
    case WM_NCMOUSEHOVER:
        *result = 0;
        return true;
    case WM_NCMOUSELEAVE:
        updateNcHoveredButton(ncHoveredButton, nullptr);
        *result = 0;
        return true;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (isCaptionButtonHitTest(msg->wParam))
        {
            *result = 0;
            return true;
        }
        break;
    case WM_NCLBUTTONUP:
        if (handleCaptionButtonUp(msg, result))
        {
            return true;
        }
        break;
    case WM_MOUSEMOVE:
        updateNcHoveredButton(ncHoveredButton, nullptr);
        break;
    case WM_NCCALCSIZE:
        if (handleNcCalcSize(msg, result))
        {
            return true;
        }
        break;
    case WM_GETMINMAXINFO:
        if (handleGetMinMaxInfo(msg, result))
        {
            return true;
        }
        break;
    case WM_DPICHANGED:
        applyDpiScale(window()->windowHandle() != nullptr ? window()->windowHandle()->screen() : nullptr);
        break;
    case WM_WINDOWPOSCHANGED:
        if (const auto *windowPos = lparamToPtr<WINDOWPOS>(msg->lParam);
            windowPos != nullptr && (windowPos->flags & SWP_FRAMECHANGED) != 0)
        {
            updateNativeShadow(msg->hwnd, IsZoomed(msg->hwnd) == TRUE);
        }
        break;
    default:
        break;
    }

    return QMainWindow::nativeEvent(eventType, message, result);
}

#else

// 非 Windows 平台没有原生边框处理，保持空实现，调用点无需条件编译
void IIViewer::applyNativeWindowFlags() {}
void IIViewer::applyNativeSnapLayout() {}
void IIViewer::refreshNativeShadow() {}
void IIViewer::initNativeFrame() {}

#endif // Q_OS_WINDOWS
