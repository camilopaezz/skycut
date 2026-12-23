#include "CameraCutBridge.h"
#include "SettingsPaint.h"
#include "resource.h"
#include <cwchar>
#include <initializer_list>
#include <commctrl.h>

static HWND settings;
static Cfg initial;
static HWND tooltip;

HWND CutSettingsWindow(void) { return settings; }

struct Toggle { int id; int Cfg::*field; };
static const Toggle toggles[] = {
    {IDC_OUTLINE, &Cfg::cutOutlineEn}, {IDC_ORDER, &Cfg::cutOrderEn},
    {IDC_OFFSET_ON, &Cfg::offsetEn}, {IDC_CLOSE_ON, &Cfg::closeEn},
    {IDC_DASH_ON, &Cfg::dashedEn}
};
struct Distance { int id, enabledBy; double Cfg::*field; };
static const Distance distances[] = {
    {IDC_OFFSET_MM, IDC_OFFSET_ON, &Cfg::offsetMm},
    {IDC_CLOSE_MM, IDC_CLOSE_ON, &Cfg::closeMm},
    {IDC_DASH_MM, IDC_DASH_ON, &Cfg::lineLen},
    {IDC_GAP_MM, IDC_DASH_ON, &Cfg::lineSpace}
};

// Each option is one checkbox control drawn as a settings row with a switch.
// Extras are features of this bridge that the original CameraCut does not have.
struct Row { int id; const wchar_t *icon, *detail; bool extra; };
static const Row rows[] = {
    {IDC_OUTLINE, L"\uE8C6", NULL, false}, // The detail depends on the state.
    {IDC_OFFSET_ON, L"\uE7AD", L"Distance from tip to pivot", false},
    {IDC_CLOSE_ON, L"\uE71B", L"Overlap at the start point", false},
    {IDC_ORDER, L"\uE8CB", L"Inner shapes first, then alternating rows", true},
    {IDC_DASH_ON, L"\uE76F", L"Alternate cuts with uncut gaps", false}
};

// Layout in 96-dpi pixels.
enum { WIDTH = 460, MARGIN = 16, HERO = 88, ROW = 56, SUBROW = 48, FOOTER = 62,
       FIELD_W = 100, FIELD_H = 30, SWITCH_W = 40, SWITCH_H = 20, TEXT_X = 52 };
static RECT cards[4]; // Outline, blade, cut path, language
static int footerTop;

static int FrameOf(int edit) { return edit - IDC_OFFSET_MM + IDC_OFFSET_FRAME; }
static bool Checked(HWND dlg, int id) { return IsDlgButtonChecked(dlg, id) == BST_CHECKED; }

static void Place(HWND dlg, int id, int x, int y, int w, int h)
{
    SetWindowPos(GetDlgItem(dlg, id), NULL, Px(x), Px(y), Px(w), Px(h),
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
}

static void PlaceField(HWND dlg, int id, int x, int y)
{
    Place(dlg, FrameOf(id), x, y, FIELD_W, FIELD_H);
    Place(dlg, id, x + 8, y + 6, FIELD_W - 42, 18);
}

static RECT Card(int y, int h)
{
    RECT r = {Px(MARGIN), Px(y), Px(WIDTH - MARGIN), Px(y + h)};
    return r;
}

// The dash lengths take up space only while dashed cut is on.
static void Layout(HWND dlg)
{
    const int inner = MARGIN + 2, width = WIDTH - 2 * inner;
    const int field = WIDTH - MARGIN - 16 - SWITCH_W - 16 - FIELD_W;
    const bool dashed = Checked(dlg, IDC_DASH_ON);
    int y = 14;

    cards[0] = Card(y, HERO);
    Place(dlg, IDC_OUTLINE, inner, y + 2, width, HERO - 4);
    y += HERO + 14;

    Place(dlg, IDC_BLADE_TITLE, inner, y, width, 20);
    y += 26;
    cards[1] = Card(y, 2 * ROW + 1);
    Place(dlg, IDC_OFFSET_ON, inner, y + 2, width, ROW - 3);
    PlaceField(dlg, IDC_OFFSET_MM, field, y + 13);
    Place(dlg, IDC_CLOSE_ON, inner, y + ROW + 2, width, ROW - 3);
    PlaceField(dlg, IDC_CLOSE_MM, field, y + ROW + 13);
    y += 2 * ROW + 15;

    Place(dlg, IDC_PATH_TITLE, inner, y, width, 20);
    y += 26;
    cards[2] = Card(y, 2 * ROW + 1 + (dashed ? SUBROW : 0));
    Place(dlg, IDC_ORDER, inner, y + 2, width, ROW - 3);
    Place(dlg, IDC_DASH_ON, inner, y + ROW + 2, width, ROW - 3);
    y += 2 * ROW + 1;
    for (int id : {IDC_DASH_LABEL, IDC_DASH_MM, IDC_GAP_LABEL, IDC_GAP_MM})
        ShowWindow(GetDlgItem(dlg, id), dashed ? SW_SHOWNA : SW_HIDE);
    for (int id : {IDC_DASH_MM, IDC_GAP_MM})
        ShowWindow(GetDlgItem(dlg, FrameOf(id)), dashed ? SW_SHOWNA : SW_HIDE);
    Place(dlg, IDC_DASH_LABEL, inner + TEXT_X, y + 15, 40, 18);
    PlaceField(dlg, IDC_DASH_MM, inner + TEXT_X + 40, y + 9);
    Place(dlg, IDC_GAP_LABEL, WIDTH - MARGIN - 16 - FIELD_W - 40, y + 15, 36, 18);
    PlaceField(dlg, IDC_GAP_MM, WIDTH - MARGIN - 16 - FIELD_W, y + 9);
    y += (dashed ? SUBROW : 0) + 14;

    cards[3] = Card(y, ROW);
    Place(dlg, IDC_LANGUAGE_LABEL, inner + TEXT_X, y + 9, 180, 18);
    Place(dlg, IDC_LANGUAGE_NOTE, inner + TEXT_X, y + 28, 180, 17);
    Place(dlg, IDC_LANGUAGE, WIDTH - MARGIN - 16 - 140, y + 14, 140, 200);
    y += ROW + 16;

    footerTop = Px(y);
    Place(dlg, IDC_ERROR, inner, y + 14, 226, 34);
    Place(dlg, IDCANCEL, WIDTH - MARGIN - 188, y + 16, 90, 30);
    Place(dlg, IDOK, WIDTH - MARGIN - 90, y + 16, 90, 30);

    // Resize in place, but keep the buttons on screen.
    RECT window, frame = {0, 0, Px(WIDTH), Px(y + FOOTER)};
    AdjustWindowRectEx(&frame, GetWindowLongW(dlg, GWL_STYLE), FALSE,
                       GetWindowLongW(dlg, GWL_EXSTYLE));
    GetWindowRect(dlg, &window);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfoW(MonitorFromWindow(dlg, MONITOR_DEFAULTTONEAREST), &monitor);
    int height = frame.bottom - frame.top, top = window.top;
    if (top + height > monitor.rcWork.bottom) top = monitor.rcWork.bottom - height;
    if (top < monitor.rcWork.top) top = monitor.rcWork.top;
    SetWindowPos(dlg, NULL, window.left, top, frame.right - frame.left, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    RedrawWindow(dlg, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

static void PaintBackground(HWND dlg, HDC dc)
{
    RECT client;
    GetClientRect(dlg, &client);
    DrawFill(dc, client, palette.window);
    bool outline = Checked(dlg, IDC_OUTLINE);
    for (int i = 0; i < 4; ++i)
        DrawRounded(dc, cards[i], Px(6), palette.card,
                    i == 0 && outline ? palette.accent : palette.line);
    for (int i = 1; i < 3; ++i)
        for (int y = Px(ROW); cards[i].top + y < cards[i].bottom - Px(8); y += Px(ROW)) {
            RECT line = {cards[i].left + 1, cards[i].top + y,
                         cards[i].right - 1, cards[i].top + y + 1};
            DrawFill(dc, line, palette.line);
        }
    RECT globe = cards[3];
    globe.left += Px(2);
    globe.right = globe.left + Px(TEXT_X);
    DrawLabel(dc, globe, L"\uE774", fonts.icon, palette.text, DT_CENTER);
    RECT footer = {0, footerTop, client.right, client.bottom};
    DrawFill(dc, footer, palette.footer);
    footer.bottom = footerTop + 1;
    DrawFill(dc, footer, palette.line);
}

static void PaintRow(const NMCUSTOMDRAW *draw, const Row &row)
{
    HWND control = draw->hdr.hwndFrom;
    HDC dc = draw->hdc;
    RECT r;
    GetClientRect(control, &r);
    const bool hero = row.id == IDC_OUTLINE;
    const bool on = SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const UINT ui = (UINT)SendMessageW(control, WM_QUERYUISTATE, 0, 0);
    const COLORREF back = draw->uItemState & CDIS_HOT ? palette.hover : palette.card;
    DrawFill(dc, r, palette.card);
    DrawRounded(dc, r, Px(4), back, back);

    RECT icon = {0, 0, Px(hero ? 72 : TEXT_X), r.bottom};
    if (hero) {
        int size = Px(40), x = Px(16), y = (r.bottom - size) / 2;
        RECT disc = {x, y, x + size, y + size};
        COLORREF fill = on ? palette.accent : palette.window;
        DrawRounded(dc, disc, (size - 1) / 2, fill, on ? fill : palette.line);
        DrawLabel(dc, disc, row.icon, fonts.icon, on ? palette.onAccent : palette.subtle, DT_CENTER);
    } else {
        DrawLabel(dc, icon, row.icon, fonts.icon, palette.text, DT_CENTER);
    }

    wchar_t name[64];
    GetWindowTextW(control, name, 64);
    const int middle = r.bottom / 2;
    RECT title = {icon.right, middle - Px(hero ? 25 : 19), r.right, middle + Px(hero ? 1 : 1)};
    RECT detail = {icon.right, middle + Px(hero ? 3 : 1), r.right, middle + Px(hero ? 21 : 18)};
    DrawLabel(dc, title, name, hero ? fonts.hero : fonts.body, palette.text,
              ui & UISF_HIDEACCEL ? DT_HIDEPREFIX : 0);
    if (row.extra) {
        RECT text = {}, badge = title;
        HGDIOBJ old = SelectObject(dc, fonts.body);
        DrawTextW(dc, name, -1, &text, DT_CALCRECT | DT_SINGLELINE);
        SelectObject(dc, old);
        badge.left += text.right + Px(8);
        badge.right = badge.left + Px(42);
        badge.top += Px(2);
        badge.bottom = badge.top + Px(17);
        DrawRounded(dc, badge, Px(8), back, palette.accent);
        DrawLabel(dc, badge, L"Extra", fonts.badge, palette.accent, DT_CENTER);
    }
    DrawLabel(dc, detail, !hero ? row.detail :
              on ? L"Cuts around the print using camera marks" :
                   L"Plain cut, without camera marks",
              fonts.detail, palette.subtle);

    RECT knob;
    knob.right = r.right - Px(14);
    knob.left = knob.right - Px(SWITCH_W);
    knob.top = (r.bottom - Px(SWITCH_H)) / 2;
    knob.bottom = knob.top + Px(SWITCH_H);
    DrawSwitch(dc, knob, on, back);
    if (hero) {
        RECT state = {knob.left - Px(50), knob.top, knob.left - Px(10), knob.bottom};
        DrawLabel(dc, state, on ? L"On" : L"Off", fonts.body, palette.text, DT_RIGHT);
    }
    if ((draw->uItemState & CDIS_FOCUS) && !(ui & UISF_HIDEFOCUS)) {
        InflateRect(&r, -1, -1);
        SetTextColor(dc, palette.text);
        SetBkColor(dc, back);
        DrawFocusRect(dc, &r);
    }
}

static void PaintButton(const NMCUSTOMDRAW *draw, bool primary)
{
    HWND control = draw->hdr.hwndFrom;
    HDC dc = draw->hdc;
    RECT r;
    GetClientRect(control, &r);
    const UINT ui = (UINT)SendMessageW(control, WM_QUERYUISTATE, 0, 0);
    const bool active = (draw->uItemState & (CDIS_HOT | CDIS_SELECTED)) != 0;
    COLORREF fill = primary ? palette.accent : active ? palette.hover : palette.field;
    if (primary && active && !palette.contrast) { // Blend toward the footer, like Windows does.
        int keep = draw->uItemState & CDIS_SELECTED ? 80 : 90;
        fill = RGB((GetRValue(fill) * keep + GetRValue(palette.footer) * (100 - keep)) / 100,
                   (GetGValue(fill) * keep + GetGValue(palette.footer) * (100 - keep)) / 100,
                   (GetBValue(fill) * keep + GetBValue(palette.footer) * (100 - keep)) / 100);
    }
    DrawFill(dc, r, palette.footer);
    DrawRounded(dc, r, Px(4), fill, primary ? fill : palette.line);
    wchar_t name[32];
    GetWindowTextW(control, name, 32);
    COLORREF text = primary ? palette.onAccent : palette.text;
    DrawLabel(dc, r, name, fonts.body, text, DT_CENTER);
    if ((draw->uItemState & CDIS_FOCUS) && !(ui & UISF_HIDEFOCUS)) {
        InflateRect(&r, -Px(3), -Px(3));
        SetTextColor(dc, text);
        SetBkColor(dc, fill);
        DrawFocusRect(dc, &r);
    }
}

static void PaintField(HWND dlg, const DRAWITEMSTRUCT *item)
{
    HWND edit = GetDlgItem(dlg, (int)item->CtlID - IDC_OFFSET_FRAME + IDC_OFFSET_MM);
    const bool on = IsWindowEnabled(edit) != FALSE, focused = GetFocus() == edit;
    RECT r = item->rcItem;
    DrawFill(item->hDC, r, palette.card);
    DrawRounded(item->hDC, r, Px(4), on ? palette.field : palette.fieldOff, palette.line);
    if (on) {
        RECT line = {r.left + Px(3), r.bottom - (focused ? 2 : 1), r.right - Px(3), r.bottom};
        DrawFill(item->hDC, line, focused ? palette.accent : palette.fieldLine);
    }
    r.right -= Px(8);
    DrawLabel(item->hDC, r, L"mm", fonts.body, on ? palette.subtle : palette.fieldLine, DT_RIGHT);
}

static void ApplyTheme(HWND dlg)
{
    PaletteLoad();
    ThemeWindow(dlg);
    ThemeControl(GetDlgItem(dlg, IDC_LANGUAGE), L"DarkMode_CFD");
    if (tooltip) ThemeControl(tooltip, L"DarkMode_Explorer");
    RedrawWindow(dlg, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

static void AddHelp(HWND dlg)
{
    static const struct { int id; const wchar_t *text; } tips[] = {
        {IDC_OUTLINE, L"Cut around printed artwork using camera registration. On supported CorelDRAW exports, the outer rectangular frame becomes alignment marks. Turn this off for a plain cut."},
        {IDC_ORDER, L"Cut inner shapes before their outlines. Alternate direction across rows to reduce travel between cuts. Extra: added by Skycut, not part of the original CameraCut."},
        {IDC_OFFSET_ON, L"Compensate for the distance between the blade tip and its pivot so the blade can follow corners."},
        {IDC_OFFSET_MM, L"Enter the offset specified for your blade in millimeters. Too little can round corners. Too much can leave small hooks."},
        {IDC_CLOSE_ON, L"Extend the end of a closed cut past its starting point to help prevent an uncut gap."},
        {IDC_CLOSE_MM, L"Set how far the blade overlaps the start of a closed path, in millimeters."},
        {IDC_DASH_ON, L"Alternate cuts with uncut gaps along the path. Turn this off for a continuous cut."},
        {IDC_DASH_MM, L"Length of each cut segment in millimeters. Enable Dashed cut to edit this value."},
        {IDC_GAP_MM, L"Length of the uncut space between segments in millimeters. Enable Dashed cut to edit this value."},
        {IDC_LANGUAGE, L"Language of the vendor cutting software. An open Camera Cutter window may need to be reopened."},
        {IDOK, L"Save these settings for future exports and close this window."},
        {IDCANCEL, L"Close without saving your changes."}
    };
    HWND popup = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
        WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, CW_USEDEFAULT, CW_USEDEFAULT,
        CW_USEDEFAULT, CW_USEDEFAULT, dlg, NULL, GetModuleHandleW(NULL), NULL);
    if (!popup) {
        Logf(L"Settings tooltip creation failed: %lu", GetLastError());
        return;
    }
    SendMessageW(popup, TTM_SETMAXTIPWIDTH, 0, Px(320));
    SendMessageW(popup, TTM_SETDELAYTIME, TTDT_INITIAL, 400);
    SendMessageW(popup, TTM_SETDELAYTIME, TTDT_AUTOPOP, 12000);
    for (const auto &tip : tips) {
        HWND control = GetDlgItem(dlg, tip.id);
        TOOLINFOW tool = {};
        tool.cbSize = sizeof(tool);
        tool.hwnd = dlg;
        tool.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
        tool.uId = (UINT_PTR)control;
        tool.lpszText = const_cast<wchar_t *>(tip.text);
        SendMessageW(popup, TTM_ADDTOOLW, 0, (LPARAM)&tool);

        // The frame around an edit also receives the mouse while the edit is disabled.
        if (tip.id >= IDC_OFFSET_MM && tip.id <= IDC_GAP_MM) {
            tool.uId = (UINT_PTR)GetDlgItem(dlg, FrameOf(tip.id));
            SendMessageW(popup, TTM_ADDTOOLW, 0, (LPARAM)&tool);
        }
    }
    tooltip = popup;
}

static void UpdateFields(HWND dlg)
{
    for (const auto &d : distances) {
        EnableWindow(GetDlgItem(dlg, d.id), Checked(dlg, d.enabledBy));
        InvalidateRect(GetDlgItem(dlg, FrameOf(d.id)), NULL, FALSE);
    }
    SetDlgItemTextW(dlg, IDC_ERROR, L"");
}

// The engine stores hundredths of a millimetre. Accept both decimal separators.
static bool ReadDistance(HWND dlg, int id, double &value)
{
    wchar_t text[32];
    GetDlgItemTextW(dlg, id, text, 32);
    int digits = 0, fraction = -1;
    for (wchar_t *s = text; *s; ++s) {
        if (*s == L'.' || *s == L',') {
            if (fraction >= 0) return false;
            fraction = 0;
            *s = L'.';
        } else if (*s >= L'0' && *s <= L'9') {
            ++digits;
            if (fraction >= 0 && ++fraction > 2) return false;
        } else return false;
    }
    if (!digits) return false;
    value = wcstod(text, NULL);
    return true;
}

static bool Apply(HWND dlg)
{
    Cfg next = initial;
    next.chinese = SendDlgItemMessageW(dlg, IDC_LANGUAGE, CB_GETCURSEL, 0, 0) == 1;
    for (const auto &t : toggles)
        next.*t.field = IsDlgButtonChecked(dlg, t.id) == BST_CHECKED;
    for (const auto &d : distances) {
        if (!IsDlgButtonChecked(dlg, d.enabledBy)) continue;
        if (!ReadDistance(dlg, d.id, next.*d.field) ||
            (d.enabledBy == IDC_DASH_ON && next.*d.field <= 0)) {
            SetDlgItemTextW(dlg, IDC_ERROR, d.enabledBy == IDC_DASH_ON ?
                L"Use a positive length with up to two decimal places." :
                L"Use zero or more with up to two decimal places.");
            SetFocus(GetDlgItem(dlg, d.id));
            SendDlgItemMessageW(dlg, d.id, EM_SETSEL, 0, -1);
            return false;
        }
    }
    if (!SaveCutSettings(&initial, &next)) {
        SetDlgItemTextW(dlg, IDC_ERROR, L"Could not save settings. Check file permissions.");
        return false;
    }
    bool engineChanged = initial.chinese != next.chinese;
    for (const auto &t : toggles)
        if (t.id != IDC_ORDER) // Bridge-only setting.
            engineChanged = engineChanged || initial.*t.field != next.*t.field;
    for (const auto &d : distances)
        engineChanged = engineChanged || initial.*d.field != next.*d.field;
    DestroyWindow(dlg);
    if (engineChanged) CoreReloadSettings();
    return true;
}

static INT_PTR CALLBACK SettingsProc(HWND dlg, UINT msg, WPARAM w, LPARAM l)
{
    switch (msg) {
    case WM_INITDIALOG: {
        PaintInit();
        for (int big = 0; big < 2; ++big) {
            HANDLE icon = LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON,
                                     GetSystemMetrics(big ? SM_CXICON : SM_CXSMICON),
                                     GetSystemMetrics(big ? SM_CYICON : SM_CYSMICON), LR_SHARED);
            SendMessageW(dlg, WM_SETICON, big ? ICON_BIG : ICON_SMALL, (LPARAM)icon);
        }
        for (HWND child = GetWindow(dlg, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            SendMessageW(child, WM_SETFONT, (WPARAM)fonts.body, FALSE);
        for (int id : {IDC_BLADE_TITLE, IDC_PATH_TITLE})
            SendDlgItemMessageW(dlg, id, WM_SETFONT, (WPARAM)fonts.title, FALSE);
        for (int id : {IDC_LANGUAGE_NOTE, IDC_ERROR})
            SendDlgItemMessageW(dlg, id, WM_SETFONT, (WPARAM)fonts.detail, FALSE);
        for (const auto &t : toggles)
            CheckDlgButton(dlg, t.id, initial.*t.field ? BST_CHECKED : BST_UNCHECKED);
        for (const auto &d : distances) {
            wchar_t number[32];
            swprintf(number, 32, L"%.2f", initial.*d.field);
            SetDlgItemTextW(dlg, d.id, number);
            SendDlgItemMessageW(dlg, d.id, EM_SETLIMITTEXT, 12, 0);
        }
        HWND language = GetDlgItem(dlg, IDC_LANGUAGE);
        SendMessageW(language, CB_ADDSTRING, 0, (LPARAM)L"English");
        SendMessageW(language, CB_ADDSTRING, 0, (LPARAM)L"\u4e2d\u6587");
        SendMessageW(language, CB_SETCURSEL, initial.chinese ? 1 : 0, 0);
        SendMessageW(language, CB_SETITEMHEIGHT, (WPARAM)-1, Px(22));
        UpdateFields(dlg);
        AddHelp(dlg);
        ApplyTheme(dlg);
        Layout(dlg);
        SendMessageW(dlg, DM_REPOSITION, 0, 0);
        return TRUE; // Focus the first control: cut outline.
    }
    case WM_ERASEBKGND:
        SetWindowLongPtrW(dlg, DWLP_MSGRESULT, 1);
        return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        PaintBackground(dlg, BeginPaint(dlg, &paint));
        EndPaint(dlg, &paint);
        return TRUE;
    }
    case WM_DRAWITEM:
        PaintField(dlg, (const DRAWITEMSTRUCT *)l);
        return TRUE;
    case WM_NOTIFY: {
        const NMCUSTOMDRAW *draw = (const NMCUSTOMDRAW *)l;
        if (draw->hdr.code != NM_CUSTOMDRAW) break;
        const int id = (int)draw->hdr.idFrom;
        const Row *row = NULL;
        for (const auto &candidate : rows)
            if (candidate.id == id) row = &candidate;
        if (!row && id != IDOK && id != IDCANCEL) break;
        // Skipping the earlier erase stage would also skip this one.
        if (draw->dwDrawStage != CDDS_PREPAINT) break;
        if (row) PaintRow(draw, *row);
        else PaintButton(draw, id == IDOK);
        SetWindowLongPtrW(dlg, DWLP_MSGRESULT, CDRF_SKIPDEFAULT);
        return TRUE;
    }
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        ApplyTheme(dlg);
        break;
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        const int id = GetDlgCtrlID((HWND)l);
        const bool edit = id >= IDC_OFFSET_MM && id <= IDC_GAP_MM;
        const bool section = id == IDC_BLADE_TITLE || id == IDC_PATH_TITLE;
        const COLORREF back = msg == WM_CTLCOLORLISTBOX ? palette.field :
            edit ? (IsWindowEnabled((HWND)l) ? palette.field : palette.fieldOff) :
            id == IDC_ERROR ? palette.footer :
            section || msg == WM_CTLCOLORDLG ? palette.window : palette.card;
        HDC dc = (HDC)w;
        SetDCBrushColor(dc, back);
        SetBkColor(dc, back);
        SetTextColor(dc, id == IDC_ERROR ? palette.error :
                         id == IDC_LANGUAGE_NOTE ? palette.subtle : palette.text);
        return (INT_PTR)GetStockObject(DC_BRUSH);
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            Apply(dlg); // Closes the window on success.
        } else if (LOWORD(w) == IDCANCEL) {
            DestroyWindow(dlg);
        } else if (LOWORD(w) >= IDC_OFFSET_FRAME && LOWORD(w) <= IDC_GAP_FRAME) {
            HWND edit = GetDlgItem(dlg, LOWORD(w) - IDC_OFFSET_FRAME + IDC_OFFSET_MM);
            if (HIWORD(w) == STN_CLICKED && IsWindowEnabled(edit)) SetFocus(edit);
        } else if (LOWORD(w) >= IDC_OFFSET_MM && LOWORD(w) <= IDC_GAP_MM) {
            if (HIWORD(w) == EN_SETFOCUS || HIWORD(w) == EN_KILLFOCUS)
                InvalidateRect(GetDlgItem(dlg, FrameOf(LOWORD(w))), NULL, FALSE);
        } else if (HIWORD(w) == BN_CLICKED) {
            UpdateFields(dlg);
            if (LOWORD(w) == IDC_DASH_ON) Layout(dlg);
            if (LOWORD(w) == IDC_OUTLINE) InvalidateRect(dlg, &cards[0], FALSE);
        }
        return TRUE;
    case WM_CLOSE:
        DestroyWindow(dlg);
        return TRUE;
    case WM_NCDESTROY:
        PaintDone();
        tooltip = NULL;
        settings = NULL;
        break;
    }
    return FALSE;
}

// CorelDRAW is the active program when it asks for this window, so Windows refuses a
// plain SetForegroundWindow and the window opens behind it. Joining the active
// thread's input for a moment lets the window come forward.
static void BringForward(HWND window)
{
    // The first show can also inherit the "minimized" request the bridge starts with.
    ShowWindow(window, SW_RESTORE);
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
    HWND active = GetForegroundWindow();
    if (active != window) {
        DWORD self = GetCurrentThreadId();
        DWORD other = active ? GetWindowThreadProcessId(active, NULL) : 0;
        if (other && other != self && !IsHungAppWindow(active) &&
            AttachThreadInput(self, other, TRUE)) {
            SetForegroundWindow(window);
            AttachThreadInput(self, other, FALSE);
        }
        if (GetForegroundWindow() != window)
            Logf(L"Settings window could not be activated; raising it only");
    }
    // Activation does not always raise the window. Passing through topmost does,
    // even when activation was refused.
    const UINT flags = SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE;
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, flags);
    SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, flags);
}

bool ShowCutSettings(void)
{
    if (!settings) {
        if (!CfgLoad(&initial)) return false;
        settings = CreateDialogW(GetModuleHandleW(NULL), MAKEINTRESOURCE(IDD_CUT_SETTINGS),
                                 NULL, SettingsProc);
        if (!settings) return false;
    }
    BringForward(settings);
    return true;
}
