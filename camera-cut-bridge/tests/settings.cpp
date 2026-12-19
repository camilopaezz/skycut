#include "CameraCutBridge.h"
#include "resource.h"
#include <cstdio>
#include <commctrl.h>
#include <cstdlib>
#include <initializer_list>

static Paths paths;
const Paths *GetPaths() { return &paths; }
void Logf(const wchar_t *, ...) {}
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "failed: %s\n", #x); exit(1); } } while (0)

static BOOL CALLBACK FindTips(HWND window, LPARAM result)
{
    wchar_t name[64];
    GetClassNameW(window, name, 64);
    if (GetWindow(window, GW_OWNER) == CutSettingsWindow() && !wcscmp(name, TOOLTIPS_CLASSW))
        *reinterpret_cast<HWND *>(result) = window;
    return TRUE;
}

int main()
{
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_WIN95_CLASSES};
    CHECK(InitCommonControlsEx(&controls));
    wchar_t temp[MAX_PATH], mark[32];
    CHECK(GetTempPathW(MAX_PATH, temp));
    CHECK(GetTempFileNameW(temp, L"sct", 0, paths.cfgPath));
    CHECK(WritePrivateProfileStringW(L"MARK", L"MSize", L"10", paths.cfgPath));
    CHECK(ShowCutSettings());
    HWND dlg = CutSettingsWindow();
    CHECK(dlg && !IsWindowEnabled(GetDlgItem(dlg, IDC_GAP_MM)));
    const wchar_t *labels[] = {L"0 - Exact", L"1 - Very fine", L"2 - Fine",
                               L"4 - Moderate", L"8 - Aggressive"};
    CHECK(SendDlgItemMessageW(dlg, IDC_TOLERANCE, CB_GETCOUNT, 0, 0) == 5);
    for (int i = 0; i < 5; ++i) {
        wchar_t text[64] = {};
        CHECK(SendDlgItemMessageW(dlg, IDC_TOLERANCE, CB_GETLBTEXTLEN, i, 0) < 64);
        CHECK(SendDlgItemMessageW(dlg, IDC_TOLERANCE, CB_GETLBTEXT, i, (LPARAM)text) != CB_ERR);
        CHECK(!wcscmp(text, labels[i]));
    }
    HWND popup = NULL;
    EnumThreadWindows(GetCurrentThreadId(), FindTips, (LPARAM)&popup);
    CHECK(popup);
    CHECK(!IsDlgButtonChecked(dlg, IDC_REDUCE));
    CHECK(!IsWindowEnabled(GetDlgItem(dlg, IDC_TOLERANCE)));
    CHECK(SendDlgItemMessageW(dlg, IDC_TOLERANCE, CB_GETCURSEL, 0, 0) == 0);
    for (int id : {IDC_REDUCE, IDC_TOLERANCE, IDC_OUTLINE, IDC_ORDER, IDC_OFFSET_ON, IDC_CLOSE_ON, IDC_DASH_ON,
                   IDC_OFFSET_MM, IDC_CLOSE_MM, IDC_DASH_MM, IDC_GAP_MM, IDOK, IDCANCEL}) {
        TOOLINFOW tool = {};
        tool.cbSize = sizeof(tool);
        tool.hwnd = dlg;
        tool.uId = (UINT_PTR)GetDlgItem(dlg, id);
        tool.uFlags = TTF_IDISHWND;
        wchar_t text[256] = {};
        tool.lpszText = text;
        CHECK(SendMessageW(popup, TTM_GETTOOLINFOW, 0, (LPARAM)&tool));
        CHECK(text[0]);
        if (id >= IDC_OFFSET_MM && id <= IDC_GAP_MM) {
            tool.uId = id;
            tool.uFlags = 0;
            CHECK(SendMessageW(popup, TTM_GETTOOLINFOW, 0, (LPARAM)&tool));
            CHECK(!IsRectEmpty(&tool.rect));
        }
    }
    SendDlgItemMessageW(dlg, IDC_ORDER, BM_CLICK, 0, 0);
    CHECK(ShowCutSettings() && CutSettingsWindow() == dlg);
    SendMessageW(dlg, WM_COMMAND, IDCANCEL, 0);
    CHECK(!CutSettingsWindow() && !IsWindow(popup));
    CHECK(GetPrivateProfileIntW(L"BRIDGE", L"CutOrder", 9, paths.cfgPath) == 9);
    CHECK(ShowCutSettings());
    dlg = CutSettingsWindow();
    SendDlgItemMessageW(dlg, IDC_REDUCE, BM_CLICK, 0, 0);
    CHECK(IsWindowEnabled(GetDlgItem(dlg, IDC_TOLERANCE)));
    SendDlgItemMessageW(dlg, IDC_TOLERANCE, CB_SETCURSEL, 3, 0);
    SendDlgItemMessageW(dlg, IDC_DASH_ON, BM_CLICK, 0, 0);
    CHECK(IsWindowEnabled(GetDlgItem(dlg, IDC_GAP_MM)));
    SendDlgItemMessageW(dlg, IDC_ORDER, BM_CLICK, 0, 0);
    SendDlgItemMessageW(dlg, IDC_OUTLINE, BM_CLICK, 0, 0);
    SetDlgItemTextW(dlg, IDC_OFFSET_MM, L"0,52");
    for (auto invalid : {L"-1", L"0", L"0.123", L"1a", L""}) {
        SetDlgItemTextW(dlg, IDC_GAP_MM, invalid);
        SendMessageW(dlg, WM_COMMAND, IDOK, 0);
        CHECK(CutSettingsWindow() == dlg);
        CHECK(GetPrivateProfileIntW(L"BRIDGE", L"CutOrder", 9, paths.cfgPath) == 9);
    }
    SetDlgItemTextW(dlg, IDC_GAP_MM, L"1.25");
    CHECK(SetFileAttributesW(paths.cfgPath, FILE_ATTRIBUTE_READONLY));
    SendMessageW(dlg, WM_COMMAND, IDOK, 0);
    CHECK(SetFileAttributesW(paths.cfgPath, FILE_ATTRIBUTE_NORMAL));
    CHECK(CutSettingsWindow() == dlg);
    SendMessageW(dlg, WM_COMMAND, IDOK, 0);
    CHECK(!CutSettingsWindow());
    CHECK(CfgLoad(GetCfg()));
    CHECK(GetCfg()->cutOrderEn && GetCfg()->cutOutlineEn && GetCfg()->dashedEn);
    CHECK(GetCfg()->offsetMm == 0.52 && GetCfg()->lineSpace == 1.25);
    CHECK(GetPrivateProfileStringW(L"MARK", L"MSize", L"", mark, 32, paths.cfgPath) == 2);
    CHECK(wcscmp(mark, L"10") == 0);
    CHECK(GetPrivateProfileIntW(L"BRIDGE", L"UseVendorCore", 9, paths.cfgPath) == 9);
    CHECK(GetCfg()->reduceNodes && GetCfg()->nodeTolerance == 4);
    CHECK(ShowCutSettings());
    CHECK(IsDlgButtonChecked(CutSettingsWindow(), IDC_REDUCE));
    CHECK(SendDlgItemMessageW(CutSettingsWindow(), IDC_TOLERANCE, CB_GETCURSEL, 0, 0) == 3);
    SendMessageW(CutSettingsWindow(), WM_CLOSE, 0, 0);
    CHECK(DeleteFileW(paths.cfgPath));
}
