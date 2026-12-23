#if defined(_WIN32)

#include "GuiWindow.hpp"

#include <windows.h>

#include <string>

namespace backage::gui {
namespace {

constexpr wchar_t kWindowClass[] = L"BackageClientGuiWindow";
constexpr wchar_t kWindowTitle[] = L"Backage Client GUI";

std::wstring g_details;

std::wstring Widen(std::string_view text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(
        CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) {
        return {};
    }

    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                        result.data(), length);
    return result;
}

void PaintWindow(HWND window) {
    PAINTSTRUCT paint{};
    HDC device = BeginPaint(window, &paint);
    if (device == nullptr) {
        return;
    }

    RECT client{};
    GetClientRect(window, &client);

    const HBRUSH background = CreateSolidBrush(RGB(15, 23, 42));
    FillRect(device, &client, background);
    DeleteObject(background);

    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, RGB(241, 245, 249));

    const HFONT title_font = CreateFontW(
        -36, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const HFONT subtitle_font = CreateFontW(
        -15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
    const HFONT body_font = CreateFontW(
        -18, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        DEFAULT_PITCH | FF_SWISS, L"Segoe UI");

    const HGDIOBJ old_font = SelectObject(device, title_font);
    RECT title_rect{40, 30, client.right - 40, 85};
    DrawTextW(device, L"BACKAGE", -1, &title_rect,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    SelectObject(device, subtitle_font);
    SetTextColor(device, RGB(56, 189, 248));
    RECT subtitle_rect{43, 86, client.right - 40, 112};
    DrawTextW(device, L"CLIENT GUI  /  C++26", -1, &subtitle_rect,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);

    RECT accent{42, 122, 162, 126};
    const HBRUSH accent_brush = CreateSolidBrush(RGB(56, 189, 248));
    FillRect(device, &accent, accent_brush);
    DeleteObject(accent_brush);

    RECT card{40, 160, client.right - 40, client.bottom - 40};
    const HBRUSH card_brush = CreateSolidBrush(RGB(30, 41, 59));
    FillRect(device, &card, card_brush);
    DeleteObject(card_brush);

    const HBRUSH border_brush = CreateSolidBrush(RGB(51, 65, 85));
    FrameRect(device, &card, border_brush);
    DeleteObject(border_brush);

    SelectObject(device, body_font);
    SetTextColor(device, RGB(203, 213, 225));

    RECT details_rect{card.left + 28, card.top + 26, card.right - 28,
                      card.bottom - 24};
    DrawTextW(device, g_details.c_str(), static_cast<int>(g_details.size()),
              &details_rect,
              DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);

    SelectObject(device, old_font);
    DeleteObject(title_font);
    DeleteObject(subtitle_font);
    DeleteObject(body_font);

    EndPaint(window, &paint);
}

LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wparam,
                            LPARAM lparam) {
    switch (message) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            PaintWindow(window);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(window, message, wparam, lparam);
    }
}

}  // namespace

int RunWindow(void* instance_raw, int show_command, std::string_view details) {
    auto* instance = static_cast<HINSTANCE>(instance_raw);
    (void)SetProcessDPIAware();

    g_details = Widen(details);

    WNDCLASSEXW window_class{};
    window_class.cbSize = sizeof(window_class);
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = WindowProc;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    window_class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    window_class.lpszClassName = kWindowClass;
    window_class.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);

    if (RegisterClassExW(&window_class) == 0) {
        return 1;
    }

    RECT window_rect{0, 0, 900, 560};
    AdjustWindowRectEx(&window_rect, WS_OVERLAPPEDWINDOW, FALSE, 0);
    const int width = window_rect.right - window_rect.left;
    const int height = window_rect.bottom - window_rect.top;

    RECT work_area{};
    (void)SystemParametersInfoW(SPI_GETWORKAREA, 0, &work_area, 0);
    const int x =
        work_area.left + ((work_area.right - work_area.left) - width) / 2;
    const int y =
        work_area.top + ((work_area.bottom - work_area.top) - height) / 2;

    const HWND window = CreateWindowExW(
        0, kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW, x, y, width,
        height, nullptr, nullptr, instance, nullptr);
    if (window == nullptr) {
        UnregisterClassW(kWindowClass, instance);
        return 1;
    }

    ShowWindow(window, show_command);
    UpdateWindow(window);

    MSG message{};
    while (true) {
        const BOOL result = GetMessageW(&message, nullptr, 0, 0);
        if (result == 0) {
            break;
        }
        if (result == -1) {
            UnregisterClassW(kWindowClass, instance);
            return 1;
        }
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }

    UnregisterClassW(kWindowClass, instance);
    return static_cast<int>(message.wParam);
}

}  // namespace backage::gui

#endif
