#include "CameraCutBridge.h"
#include "resource.h"
#include <dwmapi.h>
#include <uxtheme.h>
#include <cwchar>
#include <commctrl.h>

static HWND settings;
static Cfg initial;
static HFONT heading;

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

static void AddHelp(HWND dlg)
{
    static const struct { int id; const wchar_t *text; } tips[] = {
        {IDC_OUTLINE, L"Cut around printed artwork using camera registration. On supported CorelDRAW exports, the outer rectangular frame becomes alignment marks. Turn this off for a plain cut."},
        {IDC_ORDER, L"Cut inner shapes before their outlines. Alternate direction across rows to reduce travel between cuts."},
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
    RECT width = {0, 0, 185, 0};
    MapDialogRect(dlg, &width);
    SendMessageW(popup, TTM_SETMAXTIPWIDTH, 0, width.right);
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

        // Disabled edits and static labels pass mouse events to the dialog.
        if (tip.id >= IDC_OFFSET_MM && tip.id <= IDC_GAP_MM) {
            tool.uFlags = TTF_SUBCLASS;
            tool.uId = tip.id;
            GetWindowRect(control, &tool.rect);
            MapWindowPoints(NULL, dlg, (POINT *)&tool.rect, 2);
            int label = tip.id == IDC_DASH_MM ? IDC_DASH_LABEL :
                        tip.id == IDC_GAP_MM ? IDC_GAP_LABEL : 0;
            if (label) {
                RECT r;
                GetWindowRect(GetDlgItem(dlg, label), &r);
                MapWindowPoints(NULL, dlg, (POINT *)&r, 2);
                tool.rect.left = r.left;
            }
            SendMessageW(popup, TTM_ADDTOOLW, 0, (LPARAM)&tool);
        }
    }
}

static void UpdateFields(HWND dlg)
{
    for (const auto &d : distances)
        EnableWindow(GetDlgItem(dlg, d.id), IsDlgButtonChecked(dlg, d.enabledBy));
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
        BOOL dark = TRUE;
        DwmSetWindowAttribute(dlg, 20, &dark, sizeof(dark));
        LOGFONTW lf = {};
        GetObjectW((HFONT)SendMessageW(dlg, WM_GETFONT, 0, 0), sizeof(lf), &lf);
        lf.lfWeight = FW_SEMIBOLD;
        heading = CreateFontIndirectW(&lf);
        for (int id = IDC_PREP_TITLE; id <= IDC_GENERAL_TITLE; ++id)
            SendDlgItemMessageW(dlg, id, WM_SETFONT, (WPARAM)heading, FALSE);
        for (const auto &t : toggles) {
            SetWindowTheme(GetDlgItem(dlg, t.id), L"", L"");
            CheckDlgButton(dlg, t.id, initial.*t.field ? BST_CHECKED : BST_UNCHECKED);
        }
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
        UpdateFields(dlg);
        AddHelp(dlg);
        return TRUE;
    }
    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        int id = GetDlgCtrlID((HWND)l);
        bool title = id >= IDC_PREP_TITLE && id <= IDC_GENERAL_TITLE;
        bool edit = id >= IDC_OFFSET_MM && id <= IDC_GAP_MM;
        HDC dc = (HDC)w;
        COLORREF bg = title ? RGB(68,69,72) : edit ? RGB(39,40,42) : RGB(53,54,56);
        SetDCBrushColor(dc, bg);
        SetBkColor(dc, bg);
        SetTextColor(dc, id == IDC_ERROR ? RGB(255,176,145) : RGB(235,236,238));
        return (INT_PTR)GetStockObject(DC_BRUSH);
    }
    case WM_COMMAND:
        if (LOWORD(w) == IDOK) {
            Apply(dlg); // Closes the window on success.
        } else if (LOWORD(w) == IDCANCEL) {
            DestroyWindow(dlg);
        } else if (HIWORD(w) == BN_CLICKED) {
            UpdateFields(dlg);
        }
        return TRUE;
    case WM_CLOSE:
        DestroyWindow(dlg);
        return TRUE;
    case WM_NCDESTROY:
        DeleteObject(heading);
        heading = NULL;
        settings = NULL;
        break;
    }
    return FALSE;
}

bool ShowCutSettings(void)
{
    if (!settings) {
        if (!CfgLoad(&initial)) return false;
        settings = CreateDialogW(GetModuleHandleW(NULL), MAKEINTRESOURCE(IDD_CUT_SETTINGS),
                                 NULL, SettingsProc);
        if (!settings) return false;
    }
    ShowWindow(settings, SW_RESTORE);
    SetForegroundWindow(settings);
    return true;
}
