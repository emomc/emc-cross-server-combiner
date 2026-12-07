#include "core_library.h"
#include "resources.h"

#include <commctrl.h>
#include <objbase.h>

#include <algorithm>
#include <cstdlib>
#include <string>
#include <utility>

namespace {

constexpr wchar_t AppTitle[] = L"EMC 一次性跨服组合器";
constexpr wchar_t MainClass[] = L"EMC.ServerCores.Main";
constexpr wchar_t ListClass[] = L"EMC.ServerCores.List";

constexpr COLORREF Background = RGB(245, 247, 252);
constexpr COLORREF White = RGB(255, 255, 255);
constexpr COLORREF Ink = RGB(25, 33, 56);
constexpr COLORREF Muted = RGB(83, 94, 118);
constexpr COLORREF Border = RGB(219, 225, 239);
constexpr COLORREF Tint = RGB(237, 235, 255);
constexpr COLORREF Accent = RGB(76, 57, 207);
constexpr COLORREF AccentPressed = RGB(59, 43, 166);

struct App {
    HINSTANCE instance;
    UINT dpi = 96;
    HWND addButton = nullptr;
    HWND list = nullptr;
    HFONT titleFont = nullptr;
    HFONT headingFont = nullptr;
    HFONT bodyFont = nullptr;
    HFONT smallFont = nullptr;
    int wheelDelta = 0;
    CorePaths paths;

    int Px(int value) const { return MulDiv(value, static_cast<int>(dpi), 96); }

    HFONT MakeFont(int height, int weight) const {
        return CreateFontW(-Px(height), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH,
            L"Microsoft YaHei UI");
    }

    void CreateFonts() {
        titleFont = MakeFont(28, FW_BOLD);
        headingFont = MakeFont(16, FW_BOLD);
        bodyFont = MakeFont(15, FW_NORMAL);
        smallFont = MakeFont(13, FW_NORMAL);
    }

    ~App() {
        DeleteObject(titleFont);
        DeleteObject(headingFont);
        DeleteObject(bodyFont);
        DeleteObject(smallFont);
    }
};

struct AddDialog {
    App& app;
    CorePaths pending;
};

void Fill(HDC dc, const RECT& rect, COLORREF color) {
    const HBRUSH brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void RoundedRect(HDC dc, const App& app, const RECT& rect, int radius, COLORREF background,
    COLORREF outline) {
    const HBRUSH brush = CreateSolidBrush(background);
    const HPEN pen = CreatePen(PS_SOLID, 1, outline);
    const HGDIOBJ oldBrush = SelectObject(dc, brush);
    const HGDIOBJ oldPen = SelectObject(dc, pen);
    const int diameter = app.Px(radius * 2);
    RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, diameter, diameter);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(pen);
    DeleteObject(brush);
}

void Text(HDC dc, HFONT font, COLORREF color, const wchar_t* value, RECT rect, UINT alignment) {
    const HGDIOBJ oldFont = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, value, -1, &rect,
        alignment | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(dc, oldFont);
}

void DrawCoreIcon(HDC dc, const App& app, int x, int y, int size) {
    const RECT tile{x, y, x + size, y + size};
    RoundedRect(dc, app, tile, 10, Tint, Tint);

    const int centerX = x + size / 2;
    const int centerY = y + size / 2;
    for (int top : {-8, 2}) {
        const RECT rack{centerX - app.Px(10), centerY + app.Px(top), centerX + app.Px(11),
            centerY + app.Px(top + 7)};
        RoundedRect(dc, app, rack, 2, Tint, Accent);
        const RECT light{rack.left + app.Px(4), rack.top + app.Px(3),
            rack.left + app.Px(6), rack.top + app.Px(5)};
        Fill(dc, light, Accent);
    }
}

template <typename Paint>
void PaintWindow(HWND window, Paint draw) {
    PAINTSTRUCT paint{};
    const HDC target = BeginPaint(window, &paint);
    RECT client{};
    GetClientRect(window, &client);

    const HDC buffer = CreateCompatibleDC(target);
    const HBITMAP bitmap = CreateCompatibleBitmap(target, client.right, client.bottom);
    if (buffer && bitmap) {
        const HGDIOBJ oldBitmap = SelectObject(buffer, bitmap);
        draw(buffer, client);
        const RECT& dirty = paint.rcPaint;
        BitBlt(target, dirty.left, dirty.top, dirty.right - dirty.left, dirty.bottom - dirty.top,
            buffer, dirty.left, dirty.top, SRCCOPY);
        SelectObject(buffer, oldBitmap);
    } else {
        draw(target, client);
    }
    if (bitmap) DeleteObject(bitmap);
    if (buffer) DeleteDC(buffer);
    EndPaint(window, &paint);
}

const wchar_t* FileName(const std::wstring& path) {
    const auto separator = path.find_last_of(L"\\/");
    return separator == std::wstring::npos ? path.c_str() : path.c_str() + separator + 1;
}

void PaintList(HWND window, const App& app) {
    const int scroll = GetScrollPos(window, SB_VERT);
    PaintWindow(window, [&](HDC dc, const RECT& client) {
        Fill(dc, client, Background);
        const int left = app.Px(38);
        const int right = client.right - app.Px(38);
        if (right <= left) return;

        if (app.paths.empty()) {
            const int top = app.Px(5);
            const int height = std::min(app.Px(268), static_cast<int>(client.bottom) - 2 * top);
            const RECT panel{left, top, right, top + height};
            RoundedRect(dc, app, panel, 13, White, Border);
            const int iconSize = app.Px(52);
            const int centerY = top + height / 2;
            DrawCoreIcon(dc, app, (left + right - iconSize) / 2, centerY - app.Px(66), iconSize);
            Text(dc, app.headingFont, Ink, L"还没有添加服务器核心",
                {left, centerY - app.Px(3), right, centerY + app.Px(25)}, DT_CENTER);
            Text(dc, app.smallFont, Muted, L"点击右上角的加号，选择一个或多个 .jar 文件。",
                {left + app.Px(8), centerY + app.Px(27), right - app.Px(8), centerY + app.Px(50)},
                DT_CENTER);
            return;
        }

        const int step = app.Px(82);
        const auto first = static_cast<std::size_t>(scroll / step);
        for (std::size_t index = first; index < app.paths.size(); ++index) {
            const int top = app.Px(5) + static_cast<int>(index) * step - scroll;
            if (top >= client.bottom) break;
            const RECT card{left, top, right, top + app.Px(70)};
            RoundedRect(dc, app, card, 11, White, Border);
            DrawCoreIcon(dc, app, left + app.Px(15), top + app.Px(14), app.Px(42));

            const int textLeft = left + app.Px(70);
            const int textRight = right - app.Px(14);
            const auto& path = app.paths[index];
            Text(dc, app.headingFont, Ink, FileName(path),
                {textLeft, top + app.Px(10), textRight, top + app.Px(37)}, DT_LEFT);
            Text(dc, app.smallFont, Muted, path.c_str(),
                {textLeft, top + app.Px(38), textRight, top + app.Px(58)}, DT_LEFT);
        }
    });
}

void UpdateScroll(HWND window, const App& app) {
    RECT client{};
    GetClientRect(window, &client);
    const int height = app.paths.empty() ? 0 :
        static_cast<int>(app.paths.size()) * app.Px(82);
    SCROLLINFO info{sizeof(info), SIF_RANGE | SIF_PAGE, 0, std::max(0, height - 1),
        static_cast<UINT>(client.bottom), 0, 0};
    SetScrollInfo(window, SB_VERT, &info, TRUE);
    InvalidateRect(window, nullptr, FALSE);
}

void ScrollList(HWND window, int position) {
    SCROLLINFO info{sizeof(info), SIF_POS, 0, 0, 0, position, 0};
    const int previous = GetScrollPos(window, SB_VERT);
    if (SetScrollInfo(window, SB_VERT, &info, TRUE) != previous) {
        InvalidateRect(window, nullptr, FALSE);
    }
}

LRESULT CALLBACK ListProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto& create = *reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create.lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!app) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
        case WM_PAINT:
            PaintList(window, *app);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            UpdateScroll(window, *app);
            return 0;
        case WM_VSCROLL: {
            SCROLLINFO info{sizeof(info), SIF_ALL, 0, 0, 0, 0, 0};
            GetScrollInfo(window, SB_VERT, &info);
            int position = info.nPos;
            switch (LOWORD(wParam)) {
                case SB_TOP: position = info.nMin; break;
                case SB_BOTTOM: position = info.nMax; break;
                case SB_LINEUP: position -= app->Px(30); break;
                case SB_LINEDOWN: position += app->Px(30); break;
                case SB_PAGEUP: position -= static_cast<int>(info.nPage); break;
                case SB_PAGEDOWN: position += static_cast<int>(info.nPage); break;
                case SB_THUMBTRACK: position = info.nTrackPos; break;
                default: return 0;
            }
            ScrollList(window, position);
            return 0;
        }
        case WM_MOUSEWHEEL: {
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            app->wheelDelta += GET_WHEEL_DELTA_WPARAM(wParam);
            const int steps = app->wheelDelta / WHEEL_DELTA;
            app->wheelDelta %= WHEEL_DELTA;
            if (lines == WHEEL_PAGESCROLL) {
                for (int index = 0; index < std::abs(steps); ++index) {
                    SendMessageW(window, WM_VSCROLL, steps > 0 ? SB_PAGEUP : SB_PAGEDOWN, 0);
                }
            } else {
                const int distance = app->Px(24) * static_cast<int>(lines) * steps;
                ScrollList(window, GetScrollPos(window, SB_VERT) - distance);
            }
            return 0;
        }
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void PaintMain(HWND window, const App& app) {
    PaintWindow(window, [&](HDC dc, const RECT& client) {
        const int left = app.Px(38);
        Fill(dc, client, Background);
        Fill(dc, {0, 0, client.right, app.Px(113)}, White);
        Fill(dc, {0, app.Px(112), client.right, app.Px(113)}, Border);
        Text(dc, app.titleFont, Ink, AppTitle,
            {left, app.Px(25), client.right - app.Px(190), app.Px(63)}, DT_LEFT);
        Text(dc, app.bodyFont, Muted, L"管理本机的 Minecraft 服务器核心",
            {left, app.Px(69), client.right - app.Px(190), app.Px(91)}, DT_LEFT);

        Text(dc, app.headingFont, Ink, L"服务器核心",
            {left, app.Px(133), left + app.Px(90), app.Px(164)}, DT_LEFT);
        const std::wstring count = std::to_wstring(app.paths.size()) + L" 个";
        const int countLeft = left + app.Px(98);
        const int countWidth = app.Px(32 + static_cast<int>(count.size()) * 6);
        const RECT badge{countLeft, app.Px(137), countLeft + countWidth, app.Px(161)};
        RoundedRect(dc, app, badge, 12, Tint, Tint);
        Text(dc, app.smallFont, Accent, count.c_str(), badge, DT_CENTER);
    });
}

void PaintAddButton(const App& app, const DRAWITEMSTRUCT& item) {
    Fill(item.hDC, item.rcItem, White);
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const COLORREF color = pressed ? AccentPressed : Accent;
    RoundedRect(item.hDC, app, item.rcItem, 8, color, color);

    const int x = item.rcItem.left + app.Px(22);
    const int y = (item.rcItem.top + item.rcItem.bottom) / 2;
    Fill(item.hDC, {x - app.Px(6), y - app.Px(1), x + app.Px(6), y + app.Px(1)}, White);
    Fill(item.hDC, {x - app.Px(1), y - app.Px(6), x + app.Px(1), y + app.Px(6)}, White);
    Text(item.hDC, app.bodyFont, White, L"添加核心",
        {item.rcItem.left + app.Px(37), item.rcItem.top, item.rcItem.right - app.Px(10),
            item.rcItem.bottom}, DT_LEFT);
    if ((item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT)) == ODS_FOCUS) {
        RECT focus = item.rcItem;
        InflateRect(&focus, -app.Px(5), -app.Px(5));
        DrawFocusRect(item.hDC, &focus);
    }
}

void UpdatePending(HWND window, const AddDialog& dialog, std::size_t skipped) {
    const HWND list = GetDlgItem(window, ID_PENDING_CORES);
    const HDC dc = GetDC(list);
    const auto font = reinterpret_cast<HFONT>(SendMessageW(list, WM_GETFONT, 0, 0));
    const HGDIOBJ oldFont = SelectObject(dc, font);
    int extent = 0;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    for (const auto& path : dialog.pending) {
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(path.c_str()));
        SIZE size{};
        GetTextExtentPoint32W(dc, path.c_str(), static_cast<int>(path.size()), &size);
        extent = std::max(extent, static_cast<int>(size.cx));
    }
    SelectObject(dc, oldFont);
    ReleaseDC(list, dc);
    SendMessageW(list, LB_SETHORIZONTALEXTENT, extent + dialog.app.Px(12), 0);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list, nullptr, TRUE);

    std::wstring status = dialog.pending.empty() ? L"尚未选择文件" :
        L"已选择 " + std::to_wstring(dialog.pending.size()) + L" 个核心";
    if (skipped > 0) status += L"，已跳过 " + std::to_wstring(skipped) + L" 个重复文件";
    SetDlgItemTextW(window, ID_ADD_STATUS, status.c_str());
    EnableWindow(GetDlgItem(window, IDOK), !dialog.pending.empty());
}

INT_PTR CALLBACK AddDialogProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_INITDIALOG) {
        SetWindowLongPtrW(window, DWLP_USER, lParam);
        EnableWindow(GetDlgItem(window, IDOK), FALSE);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;

    auto& dialog = *reinterpret_cast<AddDialog*>(GetWindowLongPtrW(window, DWLP_USER));
    switch (LOWORD(wParam)) {
        case ID_BROWSE: {
            CorePaths selected;
            const HRESULT result = PickCoreFiles(window, selected);
            if (result == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return TRUE;
            if (FAILED(result)) {
                SetDlgItemTextW(window, ID_ADD_STATUS, L"读取文件失败，请选择有效的 .jar 文件。");
                return TRUE;
            }

            std::size_t skipped = 0;
            for (auto& path : selected) {
                if (ContainsCore(dialog.app.paths, path) || ContainsCore(dialog.pending, path)) {
                    ++skipped;
                } else {
                    dialog.pending.push_back(std::move(path));
                }
            }
            UpdatePending(window, dialog, skipped);
            return TRUE;
        }
        case IDOK: {
            if (dialog.pending.empty()) return TRUE;
            CorePaths updatedPaths;
            if (AddCorePaths(dialog.pending, updatedPaths) != ERROR_SUCCESS) {
                SetDlgItemTextW(window, ID_ADD_STATUS, L"保存失败，请重试。");
                return TRUE;
            }
            dialog.app.paths = std::move(updatedPaths);
            EndDialog(window, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(window, IDCANCEL);
            return TRUE;
    }
    return FALSE;
}

LRESULT CALLBACK MainProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_NCCREATE) {
        const auto& create = *reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create.lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!app) return DefWindowProcW(window, message, wParam, lParam);

    switch (message) {
        case WM_CREATE:
            app->addButton = CreateWindowExW(0, L"BUTTON", L"添加核心",
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                0, 0, 0, 0, window, reinterpret_cast<HMENU>(ID_OPEN_ADD), app->instance, nullptr);
            app->list = CreateWindowExW(0, ListClass, L"服务器核心列表",
                WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0, 0, 0, window, nullptr, app->instance, app);
            return app->addButton && app->list ? 0 : -1;
        case WM_SIZE: {
            if (wParam == SIZE_MINIMIZED) return 0;
            RECT client{};
            GetClientRect(window, &client);
            MoveWindow(app->addButton, client.right - app->Px(166), app->Px(35),
                app->Px(128), app->Px(42), TRUE);
            const int listTop = app->Px(174);
            MoveWindow(app->list, 0, listTop, client.right,
                std::max(0, static_cast<int>(client.bottom) - listTop - app->Px(20)), TRUE);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto& info = *reinterpret_cast<MINMAXINFO*>(lParam);
            info.ptMinTrackSize = {app->Px(520), app->Px(440)};
            return 0;
        }
        case WM_SETFOCUS:
            SetFocus(app->addButton);
            return 0;
        case WM_PAINT:
            PaintMain(window, *app);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DRAWITEM:
            if (wParam == ID_OPEN_ADD) {
                PaintAddButton(*app, *reinterpret_cast<const DRAWITEMSTRUCT*>(lParam));
                return TRUE;
            }
            break;
        case WM_MOUSEWHEEL:
            return SendMessageW(app->list, message, wParam, lParam);
        case WM_COMMAND:
            if (LOWORD(wParam) == ID_OPEN_ADD && HIWORD(wParam) == BN_CLICKED) {
                AddDialog dialog{*app, {}};
                const INT_PTR result = DialogBoxParamW(app->instance, MAKEINTRESOURCEW(ID_ADD_DIALOG),
                    window, AddDialogProc, reinterpret_cast<LPARAM>(&dialog));
                if (result == IDOK) {
                    UpdateScroll(app->list, *app);
                    InvalidateRect(window, nullptr, FALSE);
                } else if (result == -1) {
                    MessageBoxW(window, L"无法打开添加窗口。", AppTitle, MB_OK | MB_ICONERROR);
                }
                return 0;
            }
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

int Run(HINSTANCE instance, int showCommand) {
    App app{instance};
    const HDC screen = GetDC(nullptr);
    app.dpi = static_cast<UINT>(GetDeviceCaps(screen, LOGPIXELSX));
    ReleaseDC(nullptr, screen);
    app.CreateFonts();
    const LSTATUS loadResult = LoadCorePaths(app.paths);

    WNDCLASSEXW mainClass{};
    mainClass.cbSize = sizeof(mainClass);
    mainClass.style = CS_HREDRAW | CS_VREDRAW;
    mainClass.lpfnWndProc = MainProc;
    mainClass.hInstance = instance;
    mainClass.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    mainClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    mainClass.lpszClassName = MainClass;
    if (!RegisterClassExW(&mainClass)) return 1;

    WNDCLASSEXW listClass = mainClass;
    listClass.lpfnWndProc = ListProc;
    listClass.hIcon = nullptr;
    listClass.lpszClassName = ListClass;
    if (!RegisterClassExW(&listClass)) return 1;

    constexpr DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    const HWND window = CreateWindowExW(0, MainClass, AppTitle, style,
        CW_USEDEFAULT, CW_USEDEFAULT, app.Px(840), app.Px(580), nullptr, nullptr, instance, &app);
    if (!window) return 1;

    ShowWindow(window, showCommand);
    UpdateWindow(window);
    if (loadResult != ERROR_SUCCESS) {
        MessageBoxW(window, L"无法读取已保存的服务器核心。", AppTitle, MB_OK | MB_ICONWARNING);
    }

    MSG message{};
    BOOL running = FALSE;
    while ((running = GetMessageW(&message, nullptr, 0, 0)) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return running == -1 ? 1 : static_cast<int>(message.wParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand) {
    const HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(result)) {
        MessageBoxW(nullptr, L"无法初始化 Windows 文件选择器。", AppTitle, MB_OK | MB_ICONERROR);
        return 1;
    }

    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&controls);
    const int exitCode = Run(instance, showCommand);
    CoUninitialize();
    return exitCode;
}
