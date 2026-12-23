#pragma once

#include "CameraCutBridge.h"

/* Colors and drawing for the settings window. Follows Windows light/dark mode,
 * the user's accent color and high contrast themes. */
struct Palette {
    bool dark, contrast;
    COLORREF window, card, hover, line, text, subtle;
    COLORREF field, fieldOff, fieldLine, footer, accent, onAccent, error;
};
extern Palette palette;

struct Fonts { HFONT body, detail, title, hero, icon, badge; };
extern Fonts fonts;

void PaintInit(void);         /* GDI+ and fonts; safe to call again */
void PaintDone(void);         /* Releases the fonts */
void PaletteLoad(void);
void ThemeWindow(HWND dlg);   /* Title bar */
void ThemeControl(HWND control, const wchar_t *darkClass);

int Px(int logical);          /* 96-dpi pixels to device pixels */
void DrawFill(HDC dc, const RECT &r, COLORREF color);
void DrawRounded(HDC dc, const RECT &r, int radius, COLORREF fill, COLORREF border);
void DrawSwitch(HDC dc, const RECT &r, bool on, COLORREF behind);
void DrawLabel(HDC dc, RECT r, const wchar_t *text, HFONT font, COLORREF color,
               UINT format = DT_LEFT);
