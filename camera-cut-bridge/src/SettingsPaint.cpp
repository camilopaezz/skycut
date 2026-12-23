#include "SettingsPaint.h"
#include <objidl.h>
#include <algorithm>
#include <initializer_list>
namespace Gdiplus { using std::min; using std::max; } // NOMINMAX hides the macros GDI+ needs.
#include <gdiplus.h>
#include <dwmapi.h>
#include <uxtheme.h>

Palette palette;
Fonts fonts;

int Px(int logical)
{
    static int dpi;
    if (!dpi) {
        HDC dc = GetDC(NULL);
        dpi = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(NULL, dc);
    }
    return MulDiv(logical, dpi, 96);
}

static HFONT MakeFont(int size, int weight, const wchar_t *face)
{
    return CreateFontW(-Px(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, face);
}

static int CALLBACK FoundFont(const LOGFONTW *, const TEXTMETRICW *, DWORD, LPARAM found)
{
    *(bool *)found = true;
    return 0;
}

void PaintInit(void)
{
    static ULONG_PTR token;
    if (!token) {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&token, &input, NULL);
    }
    if (fonts.body) return;
    bool fluent = false; // Windows 11. Windows 10 has the same glyphs in MDL2 Assets.
    HDC dc = GetDC(NULL);
    EnumFontFamiliesW(dc, L"Segoe Fluent Icons", FoundFont, (LPARAM)&fluent);
    ReleaseDC(NULL, dc);
    fonts.body = MakeFont(13, FW_NORMAL, L"Segoe UI");
    fonts.detail = MakeFont(12, FW_NORMAL, L"Segoe UI");
    fonts.badge = MakeFont(11, FW_SEMIBOLD, L"Segoe UI");
    fonts.title = MakeFont(13, FW_SEMIBOLD, L"Segoe UI");
    fonts.hero = MakeFont(18, FW_SEMIBOLD, L"Segoe UI");
    fonts.icon = MakeFont(18, FW_NORMAL, fluent ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets");
}

void PaintDone(void)
{
    for (HFONT font : {fonts.body, fonts.detail, fonts.title, fonts.hero, fonts.icon, fonts.badge})
        DeleteObject(font);
    fonts = Fonts();
}

static DWORD BuildNumber(void)
{
    typedef LONG (WINAPI *GetVersionFn)(OSVERSIONINFOW *);
    OSVERSIONINFOW v = {};
    v.dwOSVersionInfoSize = sizeof(v);
    GetVersionFn get = (GetVersionFn)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                                            "RtlGetVersion");
    return get && get(&v) == 0 ? v.dwBuildNumber : 0;
}

void PaletteLoad(void)
{
    HIGHCONTRASTW hc = {};
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
        (hc.dwFlags & HCF_HIGHCONTRASTON)) {
        COLORREF bg = GetSysColor(COLOR_WINDOW), text = GetSysColor(COLOR_WINDOWTEXT);
        palette = {false, true, bg, bg, bg, text, text, text, bg, bg, text, bg,
                   GetSysColor(COLOR_HIGHLIGHT), GetSysColor(COLOR_HIGHLIGHTTEXT), text};
        return;
    }
    DWORD light = 1, size = sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size);
    if (light)
        palette = {false, false, RGB(243,243,243), RGB(255,255,255), RGB(248,248,248),
                   RGB(226,226,226), RGB(26,26,26), RGB(95,95,95), RGB(255,255,255),
                   RGB(247,247,247), RGB(134,134,134), RGB(233,233,233),
                   RGB(0,95,184), RGB(255,255,255), RGB(196,43,28)};
    else
        palette = {true, false, RGB(32,32,32), RGB(43,43,43), RGB(50,50,50),
                   RGB(58,58,58), RGB(255,255,255), RGB(168,168,168), RGB(53,53,53),
                   RGB(46,46,46), RGB(138,138,138), RGB(26,26,26),
                   RGB(76,194,255), RGB(0,0,0), RGB(255,153,164)};

    // Eight RGBX shades, light to dark. Windows uses the second in dark mode and
    // the fifth in light mode.
    BYTE shades[32];
    size = sizeof(shades);
    if (RegGetValueW(HKEY_CURRENT_USER,
                     L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                     L"AccentPalette", RRF_RT_REG_BINARY, NULL, shades, &size) == ERROR_SUCCESS &&
        size == sizeof(shades)) {
        const BYTE *s = shades + (light ? 4 : 1) * 4;
        palette.accent = RGB(s[0], s[1], s[2]);
    }
}

void ThemeWindow(HWND dlg)
{
    // Attributes unknown to older Windows versions are ignored.
    BOOL dark = palette.dark;
    DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark)); // DWMWA_USE_IMMERSIVE_DARK_MODE
    COLORREF caption = palette.contrast ? 0xFFFFFFFF : palette.window;
    DwmSetWindowAttribute(dlg, 35, &caption, sizeof(caption)); // DWMWA_CAPTION_COLOR
}

void ThemeControl(HWND control, const wchar_t *darkClass)
{
    // Dark common controls have no public API. These uxtheme ordinals are stable
    // from Windows 10 1903; without them the control just stays light.
    static const DWORD build = BuildNumber();
    if (build >= 18362) {
        typedef int (WINAPI *AppModeFn)(int);
        typedef BOOL (WINAPI *AllowDarkFn)(HWND, BOOL);
        HMODULE ux = GetModuleHandleW(L"uxtheme.dll");
        AppModeFn mode = (AppModeFn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(135));
        AllowDarkFn allow = (AllowDarkFn)(void *)GetProcAddress(ux, MAKEINTRESOURCEA(133));
        if (mode && allow) {
            mode(1); // Allow dark controls.
            allow(control, palette.dark);
        }
    }
    SetWindowTheme(control, palette.dark ? darkClass : NULL, NULL);
}

void DrawFill(HDC dc, const RECT &r, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static Gdiplus::Color Solid(COLORREF c)
{
    return Gdiplus::Color(GetRValue(c), GetGValue(c), GetBValue(c));
}

void DrawRounded(HDC dc, const RECT &r, int radius, COLORREF fill, COLORREF border)
{
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    float d = radius * 2.f, left = (float)r.left, top = (float)r.top;
    float right = r.right - 1.f, bottom = r.bottom - 1.f;
    Gdiplus::GraphicsPath path;
    path.AddArc(left, top, d, d, 180, 90);
    path.AddArc(right - d, top, d, d, 270, 90);
    path.AddArc(right - d, bottom - d, d, d, 0, 90);
    path.AddArc(left, bottom - d, d, d, 90, 90);
    path.CloseFigure();
    Gdiplus::SolidBrush brush(Solid(fill));
    Gdiplus::Pen pen(Solid(border));
    g.FillPath(&brush, &path);
    g.DrawPath(&pen, &path);
}

void DrawSwitch(HDC dc, const RECT &r, bool on, COLORREF behind)
{
    int height = r.bottom - r.top, knob = height * 3 / 5, gap = (height - knob) / 2;
    DrawRounded(dc, r, (height - 1) / 2, on ? palette.accent : behind,
                on ? palette.accent : palette.fieldLine);
    Gdiplus::Graphics g(dc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    Gdiplus::SolidBrush brush(Solid(on ? palette.onAccent : palette.subtle));
    float x = float(on ? r.right - gap - knob : r.left + gap);
    g.FillEllipse(&brush, x - .5f, r.top + gap - .5f, (float)knob, (float)knob);
}

void DrawLabel(HDC dc, RECT r, const wchar_t *text, HFONT font, COLORREF color, UINT format)
{
    HGDIOBJ old = SelectObject(dc, font);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, -1, &r, format | DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, old);
}
