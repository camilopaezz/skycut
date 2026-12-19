#include "CameraCutBridge.h"
#include "PltGuides.h"
#include "CutOrder.h"
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <vector>
struct File {std::wstring path;};
struct Event {UINT msg;WPARAM w;LPARAM l;};
static std::map<std::wstring,std::string> files;
static std::vector<Event> sent;
static bool failWrite=false, failReplace=false;
static Cfg cfg={1,1,0};
static int savedCutOutline=1, savedCutOrder=0;
static Paths paths={L"job",L"temp"};
static std::string expected;
#define Check(x) do { if (!(x)) { std::cerr << "Check failed at " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
void Logf(const wchar_t*,...) {}
void SetStatus(HWND,const wchar_t*) {}
Cfg *GetCfg() {return &cfg;}
bool CfgLoad(Cfg *c) {c->cutOutlineEn=savedCutOutline;c->cutOrderEn=savedCutOrder;return true;}
const Paths *GetPaths() {return &paths;}
HANDLE CreateFileW(const wchar_t*p,DWORD,DWORD,void*,DWORD mode,DWORD,HANDLE) {
    if(!files.count(p)) return INVALID_HANDLE_VALUE;
    if(mode==TRUNCATE_EXISTING) files[p].clear();
    return new File{p};
}
BOOL CloseHandle(HANDLE h) {delete static_cast<File*>(h);return TRUE;}
DWORD GetLastError() {return 5;}
DWORD GetFileSize(HANDLE h,DWORD*) {return files[static_cast<File*>(h)->path].size();}
BOOL GetFileSizeEx(HANDLE h,LARGE_INTEGER*s) {s->QuadPart=GetFileSize(h,nullptr);return TRUE;}
BOOL ReadFile(HANDLE h,void*buf,DWORD n,DWORD*got,void*) {
    auto &s=files[static_cast<File*>(h)->path];
    *got=std::min(n,(DWORD)s.size());
    if(*got) std::memcpy(buf,s.data(),*got);
    return TRUE;
}
BOOL WriteFile(HANDLE h,const void*buf,DWORD n,DWORD*got,void*) {
    if(failWrite) return FALSE;
    files[static_cast<File*>(h)->path]=std::string(static_cast<const char*>(buf),n);
    *got=n;return TRUE;
}
BOOL FlushFileBuffers(HANDLE) {return TRUE;}
BOOL CopyFileW(const wchar_t*a,const wchar_t*b,BOOL) {files[b]=files[a];return TRUE;}
BOOL ReplaceFileW(const wchar_t*a,const wchar_t*b,const wchar_t*,DWORD,void*,void*) {
    if(failReplace) return FALSE;
    files[a]=files[b];files.erase(b);return TRUE;
}
BOOL DeleteFileW(const wchar_t*p) {files.erase(p);return TRUE;}
UINT GetTempFileNameW(const wchar_t*,const wchar_t*,UINT,wchar_t*out) {
    std::wcscpy(out,L"tempfile");files[out]="";return 1;
}
HANDLE FindFirstFileW(const wchar_t*,WIN32_FIND_DATAW*) {return INVALID_HANDLE_VALUE;}
BOOL FindNextFileW(HANDLE,WIN32_FIND_DATAW*) {return FALSE;}
BOOL FindClose(HANDLE) {return TRUE;}
DWORD GetFileAttributesW(const wchar_t*p) {return files.count(p)?0:INVALID_FILE_ATTRIBUTES;}
DWORD GetFileAttributesA(const char*) {return INVALID_FILE_ATTRIBUTES;}
int MultiByteToWideChar(UINT,DWORD,const char*,int,wchar_t*,int) {return 0;}
bool CoreEnsureRunning() {return true;}
bool MchEnsureRunning() {return true;}
INT_PTR CoreForward(UINT msg,WPARAM w,LPARAM l) {
    if (files[L"job"] != expected) {
        size_t i = 0;
        while (i < files[L"job"].size() && i < expected.size() && files[L"job"][i] == expected[i]) ++i;
        std::cerr << "Send " << sent.size()+1 << " at " << i << " got " << files[L"job"].substr(i,60)
                  << " expected " << expected.substr(i,60) << std::endl;
    }
    Check(files[L"job"]==expected); // Assert conversion completed before forwarding.
    sent.push_back({msg,w,l});return 1;
}
std::string Read(const std::string&p) {
    std::ifstream f(p.c_str(),std::ios::binary);
    if(!f) throw std::runtime_error("Fixture missing");
    return std::string(std::istreambuf_iterator<char>(f),{});
}
int main(int argc,char **argv) {
    if(argc!=2) return 2;
    std::string dir=argv[1], original=Read(dir+"/corteLa.plt");
    expected=Read(dir+"/corteLaGuias.plt");files[L"job"]=original;
    JobOnGo(nullptr,WM_CC_PING,12,34);
    Check(sent.size()==1 && sent[0].msg==WM_CC_PING && sent[0].w==12 && sent[0].l==34);
    Check(files[L"job.before-guides"]==original);
    // A new export immediately after the first is still processed.
    files[L"job"]=original;
    JobOnGo(nullptr,WM_CC_PATH,4,9);
    Check(sent.size()==2 && sent[1].msg==WM_CC_PATH && sent[1].l==9);
    JobOnGo(nullptr,WM_CC_PING,0,0); // Already guided, unchanged.
    Check(sent.size()==3);
    for(int mode=0;mode<2;++mode) {
        files[L"job"]=original;failWrite=mode==0;failReplace=mode==1;
        JobOnGo(nullptr,WM_CC_PING,0,0);
        Check(sent.size()==3 && files[L"job"]==original && !files.count(L"tempfile"));
    }
    failWrite=failReplace=false;
    files.erase(L"job");
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==3);
    expected="IN;PU0,0;PD100,100;";files[L"job"]=expected;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==4);
    // Exercise the real client's intermediate Corel HPGL through the send hook.
    std::string corel=Read(dir+"/skycutexport.job");
    Check(PltConvertGuides(corel,expected));
    // Unmarked: the direction mark directly follows the first guide pen.
    Check(expected.find("LT;\r\nSP8;\r\nPU-19761 2399;\r\nPD-19881 2399;")!=std::string::npos);
    Check(expected.find("LT;\r\nSP8;\r\nPU19999 -2401;")!=std::string::npos);
    Check(expected.substr(expected.find("LT;\r\nSP5;"))==corel.substr(corel.find("LT;\r\nSP5;")));
    files[L"job"]=corel;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==5 && files[L"job.before-guides"]==corel);
    // Turning CutOutline off between sends must bypass conversion for both dialects.
    savedCutOutline=0;
    std::string backup=files[L"job.before-guides"];
    failWrite=failReplace=true;
    for(const std::string &input:std::vector<std::string>{original,corel}) {
        expected=input;files[L"job"]=input;
        JobOnGo(nullptr,WM_CC_PING,0,0);
        Check(files[L"job"]==input && files[L"job.before-guides"]==backup);
        Check(!files.count(L"tempfile"));
    }
    Check(sent.size()==7);
    // Re-enabling the saved setting must take effect on the very next send.
    savedCutOutline=1;failWrite=failReplace=false;
    Check(PltConvertGuides(corel,expected));files[L"job"]=corel;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==8);
    // CutOrder alone reorders the Corel export without adding guides.
    savedCutOutline=0;savedCutOrder=1;
    Check(CorelOrderCuts(corel,expected) && expected.find("SP8;")==std::string::npos);
    files[L"job"]=corel;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==9 && files[L"job.before-guides"]==corel);
    // Both settings: guides first, then ordering of the remaining artwork.
    savedCutOutline=1;
    std::string guided;
    Check(PltConvertGuides(corel,guided) && CorelOrderCuts(guided,expected));
    files[L"job"]=corel;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==10 && files[L"job.before-guides"]==corel);
    // Final cutter PLT is outside CutOrder's dialect and still gets guides.
    expected=Read(dir+"/corteLaGuias.plt");files[L"job"]=original;
    JobOnGo(nullptr,WM_CC_PING,0,0);
    Check(sent.size()==11);
    savedCutOrder = savedCutOutline = 0;
    cfg.reduceNodes = 1;
    cfg.nodeTolerance = 2;
    std::string dense = "IN;LT;SP5;PU0 0;PD20 2;PD40 0;SP0;";
    files[L"job"] = dense;
    expected = "IN;LT;SP5;PU0 0;PD40 0;SP0;";
    JobOnGo(nullptr, WM_CC_PING, 0, 0);
    Check(sent.size() == 12 && files[L"job.before-guides"] == dense);
    cfg.reduceNodes = 0;
    expected = files[L"job"] = dense;
    JobOnGo(nullptr, WM_CC_PING, 0, 0);
    Check(sent.size() == 13);
    savedCutOrder = savedCutOutline = cfg.reduceNodes = 1;
    std::string combined = corel;
    combined.insert(combined.find("PD17998 -2003;"), "PD17998 0;\r\n");
    files[L"job"] = combined;
    Check(CorelOrderCuts(guided, expected));
    JobOnGo(nullptr, WM_CC_PING, 0, 0);
    Check(sent.size() == 14 && files[L"job.before-guides"] == combined);
    std::cout<<"Send pipeline: CutOutline off/on, CutOrder alone and combined, conversion before forward, backup, registration parameters, repeat sends, existing guides, failed write/replace, missing and unsupported jobs passed.\n";
}
