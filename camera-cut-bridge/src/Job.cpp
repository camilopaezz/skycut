#include "CameraCutBridge.h"

#include <stdio.h>
#include "PltGuides.h"
#include "CutOrder.h"
#include <string>
#include <exception>

static int g_jobBusy;

static int JobBytesPrintable(const unsigned char *p, DWORD n)
{
    DWORD i;

    for (i = 0; i < n; i++) {
        unsigned char c = p[i];
        if (c == '\t' || c == '\r' || c == '\n')
            continue;
        if (c < 32 || c > 126)
            return 0;
    }
    return 1;
}

static void JobLogPreview(const unsigned char *p, DWORD n)
{
    wchar_t line[1024];
    DWORD i, used;

    if (JobBytesPrintable(p, n)) {
        used = n;
        if (used > 500)
            used = 500;
        for (i = 0; i < used; i++)
            line[i] = (wchar_t)p[i];
        line[used] = L'\0';
        Logf(L"job text: %s", line);
        return;
    }

    used = 0;
    for (i = 0; i < n && used + 3 < 1000; i++) {
        _snwprintf(line + used, 1024 - used, L"%02X ", p[i]);
        used = (DWORD)wcslen(line);
    }
    line[used] = L'\0';
    Logf(L"job hex: %s", line);
}

static void JobLogFile(const wchar_t *path)
{
    HANDLE h;
    DWORD sizeHi = 0, sizeLo, got = 0;
    unsigned char buf[512];

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                    NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        Logf(L"job open failed gle=%lu %s", GetLastError(), path);
        return;
    }
    sizeLo = GetFileSize(h, &sizeHi);
    if (sizeLo == INVALID_FILE_SIZE && GetLastError() != NO_ERROR) {
        Logf(L"job size failed gle=%lu %s", GetLastError(), path);
        CloseHandle(h);
        return;
    }
    Logf(L"job size=%lu %s", sizeLo, path);
    if (ReadFile(h, buf, sizeof(buf), &got, NULL) && got > 0)
        JobLogPreview(buf, got);
    CloseHandle(h);
}

static void JobFindGlob(const wchar_t *dir, const wchar_t *glob)
{
    wchar_t pattern[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    size_t n;
    int slash;

    if (!dir || !dir[0])
        return;
    n = wcslen(dir);
    slash = (n > 0 && dir[n - 1] != L'\\' && dir[n - 1] != L'/') ? 1 : 0;
    _snwprintf(pattern, MAX_PATH, L"%s%s%s", dir, slash ? L"\\" : L"", glob);
    pattern[MAX_PATH - 1] = L'\0';

    h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        Logf(L"temp match %s: %s", glob, fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

static void JobLogIfExistsA(const char *pathA)
{
    wchar_t w[64];
    DWORD attr = GetFileAttributesA(pathA);
    if (attr == INVALID_FILE_ATTRIBUTES)
        return;
    MultiByteToWideChar(CP_ACP, 0, pathA, -1, w, 64);
    w[63] = L'\0';
    Logf(L"found %s", w);
}

// Prepare the exact file the vendor consumes. Never scan or rewrite unrelated PLTs.
static bool JobPrepare(const wchar_t *path, bool guides, bool order, int tolerance)
{
    HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        Logf(L"guide conversion: open failed gle=%lu", GetLastError());
        return false;
    }
    LARGE_INTEGER size;
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > 64*1024*1024) {
        CloseHandle(file);
        Logf(L"guide conversion: unreadable or oversized job");
        return false;
    }
    std::string input((size_t)size.QuadPart, '\0'), output;
    DWORD got = 0;
    BOOL read = ReadFile(file, input.empty() ? NULL : &input[0], (DWORD)input.size(), &got, NULL);
    CloseHandle(file);
    if (!read || got != input.size()) {
        Logf(L"guide conversion: incomplete read");
        return false;
    }
    std::string step;
    output = input;
    if (guides) {
        if (PltConvertGuides(output, step)) {
            output.swap(step);
            Logf(L"guide conversion: enclosing rectangle replaced");
        } else {
            Logf(L"guide conversion: unchanged (existing guides or unsupported/ambiguous PLT)");
        }
    }
    // Order after guide conversion so the removed frame is never reordered.
    if (order) {
        if (CorelOrderCuts(output, step)) {
            output.swap(step);
            Logf(L"cut order: zigzag rows applied");
        } else {
            Logf(L"cut order: unchanged (already ordered or unsupported PLT)");
        }
    }
    // Order first so simplification cannot change nesting or entry selection.
    if (tolerance >= 0) {
        NodeStats stats;
        if (CorelReduceNodes(output, step, tolerance, stats))
            output.swap(step);
        if (stats.before)
            Logf(L"node reduction: %zu -> %zu artwork moves, tolerance=%d",
                 stats.before, stats.before - stats.removed, tolerance);
        else
            Logf(L"node reduction: skipped (unsupported format or no artwork)");
    }
    if (output == input)
        return true;
    std::wstring backup = std::wstring(path) + L".before-guides";
    wchar_t temp[MAX_PATH];
    const Paths *paths = GetPaths();
    if (!paths || !GetTempFileNameW(paths->tempDir, L"scg", 0, temp))
        return false;
    file = CreateFileW(temp, GENERIC_WRITE, 0, NULL, TRUNCATE_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, NULL);
    DWORD written = 0;
    bool saved = false;
    if (file != INVALID_HANDLE_VALUE) {
        saved = WriteFile(file, output.data(), (DWORD)output.size(), &written, NULL) &&
                written == output.size() && FlushFileBuffers(file);
        CloseHandle(file);
    }
    if (saved)
        saved = CopyFileW(path, backup.c_str(), FALSE) != FALSE;
    if (saved)
        saved = ReplaceFileW(path, temp, NULL, 0, NULL, NULL) != FALSE;
    if (!saved) {
        Logf(L"job preparation: save failed gle=%lu; send stopped", GetLastError());
        DeleteFileW(temp);
        return false;
    }
    Logf(L"job preparation: saved; backup=%s", backup.c_str());
    return true;
}

void JobOnGo(HWND hDlg, UINT readyMessage, WPARAM wParam, LPARAM lParam)
{
    const Paths *paths;
    DWORD attr;
    int haveJob;

    if (g_jobBusy) {
        Logf(L"JobOnGo skipped (busy)");
        return;
    }
    g_jobBusy = 1;

    Logf(L"go");

    // Reload all saved preparation options for each export.
    Cfg *cfg = GetCfg();
    CfgLoad(cfg);
    paths = GetPaths();
    haveJob = 0;
    if (paths && paths->jobPath[0]) {
        attr = GetFileAttributesW(paths->jobPath);
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY)) {
            haveJob = 1;
            JobLogFile(paths->jobPath);
            bool guides = cfg && cfg->cutOutlineEn;
            bool order = cfg && cfg->cutOrderEn;
            if (!guides)
                Logf(L"guide conversion: skipped (CutOutline disabled)");
            if (!order)
                Logf(L"cut order: skipped (CutOrder disabled)");
            int tolerance = cfg && cfg->reduceNodes ? cfg->nodeTolerance : -1;
            if (guides || order || tolerance >= 0) {
                bool prepared = false;
                try {
                    prepared = JobPrepare(paths->jobPath, guides, order, tolerance);
                } catch (const std::exception &) {
                    Logf(L"job preparation: exception; send stopped");
                }
                if (!prepared) {
                    SetStatus(hDlg, L"Could not prepare job. Job was not sent.");
                    g_jobBusy = 0;
                    return;
                }
            }
        }
    }

    if (!haveJob) {
        SetStatus(hDlg, L"No job file. Job was not sent.");
        g_jobBusy = 0;
        return;
    }

    if (paths)
        JobFindGlob(paths->tempDir, L"*.plt");
    if (paths)
        JobFindGlob(paths->tempDir, L"*.prn");

    JobLogIfExistsA("c:\\myoutput.prn");
    JobLogIfExistsA("c:\\myoutput");

    {
        if (cfg && cfg->useVendorCore) {
            /* The vendor may consume the file only after preparation completes. */
            if (!CoreEnsureRunning())
                SetStatus(hDlg, L"engine\\CameraCut.exe missing — reinstall");
            else {
                CoreForward(readyMessage, wParam, lParam);
            }
        } else {
            MchEnsureRunning();
        }
    }

    if (haveJob)
        SetStatus(hDlg, paths->jobPath);
    else if (!GetCfg() || !GetCfg()->useVendorCore)
        SetStatus(hDlg, L"no job file");

    g_jobBusy = 0;
}
