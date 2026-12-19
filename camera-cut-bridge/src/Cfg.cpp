#include "CameraCutBridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static Cfg g_cfg;
static int g_cfgReady;

static void CfgDefaults(Cfg *c)
{
    c->closeMm = 0.40;
    c->offsetMm = 0.35;
    c->cutOutlineEn = 0;
    c->closeEn = 1;
    c->offsetEn = 1;
    c->dashedEn = 0;
    c->lineLen = 0.40;
    c->lineSpace = 0.40;
    c->knifeOffset = 0;
    /* Prefer vendor core for real cut; Mch alone does not receive Corel jobs. */
    c->mchAutoStart = 0;
    c->useVendorCore = 1;
    c->cutOrderEn = 0;
    c->reduceNodes = 0;
    c->nodeTolerance = 0;
}

static int WideToAnsiPath(const wchar_t *wide, char *ansi, int cap)
{
    int n;

    if (!wide || !ansi || cap <= 0)
        return 0;
    n = WideCharToMultiByte(CP_ACP, 0, wide, -1, ansi, cap, NULL, NULL);
    return n > 0;
}

static double IniGetDoubleA(const char *section, const char *key, const char *def,
                            const char *ini)
{
    char buf[64];

    GetPrivateProfileStringA(section, key, def, buf, (DWORD)sizeof(buf), ini);
    return atof(buf);
}

Cfg *GetCfg(void)
{
    if (!g_cfgReady) {
        CfgDefaults(&g_cfg);
        g_cfgReady = 1;
    }
    return &g_cfg;
}

bool CfgLoad(Cfg *c)
{
    const Paths *paths;
    char iniA[MAX_PATH];
    DWORD attr;

    if (!c)
        c = GetCfg();
    CfgDefaults(c);

    paths = GetPaths();
    if (!paths || paths->cfgPath[0] == L'\0') {
        Logf(L"cfg path unavailable, using defaults");
        g_cfg = *c;
        g_cfgReady = 1;
        return false;
    }

    attr = GetFileAttributesW(paths->cfgPath);
    if (attr == INVALID_FILE_ATTRIBUTES) {
        Logf(L"cfg missing, using defaults: %s", paths->cfgPath);
        g_cfg = *c;
        g_cfgReady = 1;
        return false;
    }

    if (!WideToAnsiPath(paths->cfgPath, iniA, (int)sizeof(iniA))) {
        Logf(L"cfg path convert failed, using defaults");
        g_cfg = *c;
        g_cfgReady = 1;
        return false;
    }

    c->closeMm = IniGetDoubleA("SETUP", "Close", "0.40", iniA);
    c->offsetMm = IniGetDoubleA("SETUP", "Offset", "0.35", iniA);
    c->cutOutlineEn = (int)GetPrivateProfileIntA("SETUP", "CutOutlineEn", 0, iniA);
    c->closeEn = (int)GetPrivateProfileIntA("SETUP", "CloseEn", 1, iniA);
    c->offsetEn = (int)GetPrivateProfileIntA("SETUP", "OffsetEn", 1, iniA);
    c->dashedEn = (int)GetPrivateProfileIntA("SETUP", "DashedEn", 0, iniA);
    c->lineLen = IniGetDoubleA("SETUP", "LineLen", "0.40", iniA);
    c->lineSpace = IniGetDoubleA("SETUP", "LineSpace", "0.40", iniA);
    c->knifeOffset = IniGetDoubleA("SETUP", "KnifeOffset", "0", iniA);
    c->mchAutoStart = (int)GetPrivateProfileIntA("BRIDGE", "MchAutoStart", 0, iniA);
    c->useVendorCore = (int)GetPrivateProfileIntA("BRIDGE", "UseVendorCore", 1, iniA);
    c->reduceNodes = GetPrivateProfileIntA("BRIDGE", "ReduceNodes", 0, iniA) == 1;
    int tolerance = (int)GetPrivateProfileIntA("BRIDGE", "NodeTolerance", 0, iniA);
    if (tolerance == 1 || tolerance == 2 || tolerance == 4 || tolerance == 8)
        c->nodeTolerance = tolerance;
    c->cutOrderEn = (int)GetPrivateProfileIntA("BRIDGE", "CutOrder", 0, iniA);

    g_cfg = *c;
    g_cfgReady = 1;
    Logf(L"cfg loaded %s close=%.2f offset=%.2f mchAutoStart=%d useVendorCore=%d cutOrder=%d",
         paths->cfgPath, c->closeMm, c->offsetMm, c->mchAutoStart, c->useVendorCore,
         c->cutOrderEn);
    return true;
}

// Write in place: the engine reads a hard link to this same file.
// Only touch controls edited since the dialog opened.
bool SaveCutSettings(const Cfg *before, const Cfg *after)
{
    const wchar_t *file = GetPaths()->cfgPath;
    struct Field {
        const wchar_t *section, *key;
        double from, to;
        bool decimal;
        wchar_t previous[64];
    };
    Field fields[] = {
        {L"SETUP", L"CutOutlineEn", double(before->cutOutlineEn), double(after->cutOutlineEn)},
        {L"BRIDGE", L"ReduceNodes", double(before->reduceNodes), double(after->reduceNodes)},
        {L"BRIDGE", L"NodeTolerance", double(before->nodeTolerance), double(after->nodeTolerance)},
        {L"BRIDGE", L"CutOrder", double(before->cutOrderEn), double(after->cutOrderEn)},
        {L"SETUP", L"OffsetEn", double(before->offsetEn), double(after->offsetEn)},
        {L"SETUP", L"CloseEn", double(before->closeEn), double(after->closeEn)},
        {L"SETUP", L"DashedEn", double(before->dashedEn), double(after->dashedEn)},
        {L"SETUP", L"Offset", before->offsetMm, after->offsetMm, true},
        {L"SETUP", L"Close", before->closeMm, after->closeMm, true},
        {L"SETUP", L"LineLen", before->lineLen, after->lineLen, true},
        {L"SETUP", L"LineSpace", before->lineSpace, after->lineSpace, true}
    };
    for (Field &f : fields) {
        if (f.from == f.to) continue;
        wchar_t value[64];
        swprintf(value, 64, f.decimal ? L"%.2f" : L"%.0f", f.to);
        GetPrivateProfileStringW(f.section, f.key, L"", f.previous, 64, file);
        if (!WritePrivateProfileStringW(f.section, f.key, value, file)) {
            Logf(L"Settings write failed for %s: %lu", f.key, GetLastError());
            for (Field *p = fields; p != &f; ++p) {
                if (p->from != p->to && !WritePrivateProfileStringW(p->section, p->key,
                        *p->previous ? p->previous : NULL, file))
                    Logf(L"Settings rollback failed for %s", p->key);
            }
            return false;
        }
    }
    return CfgLoad(GetCfg());
}
