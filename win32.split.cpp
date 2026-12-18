// SplitFile.cpp : Defines the entry point for the application.
//
#pragma comment(linker,"\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

#include "framework.h"
#include "SplitFile.h"
#include <commdlg.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cwctype>
#include <cstring>
#pragma comment(lib, "comdlg32.lib")

#define IDC_EDIT_PATH   1001
#define IDC_BTN_BROWSE  1002
#define IDC_EDIT_SIZE   1003
#define IDC_BTN_SPLIT   1004
#define IDC_EDIT_HEAD   1005
#define IDC_BTN_HEAD    1006
#define IDC_EDIT_TAIL   1007
#define IDC_BTN_TAIL    1008
#define IDC_EDIT_OUT    1009
#define IDC_BTN_MERGE   1010

HWND hEditPath, hEditSize, hEditHead, hEditTail, hEditOut;
#define MAX_LOADSTRING 100

// Global Variables:
HINSTANCE hInst;                                // current instance
WCHAR szTitle[MAX_LOADSTRING];                  // The title bar text
WCHAR szWindowClass[MAX_LOADSTRING];            // the main window class name

// Forward declarations of functions included in this code module:
ATOM                MyRegisterClass(HINSTANCE hInstance);
BOOL                InitInstance(HINSTANCE, int);
LRESULT CALLBACK    WndProc(HWND, UINT, WPARAM, LPARAM);
INT_PTR CALLBACK    About(HWND, UINT, WPARAM, LPARAM);

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
    _In_opt_ HINSTANCE hPrevInstance,
    _In_ LPWSTR    lpCmdLine,
    _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);

    // Initialize global strings
    LoadStringW(hInstance, IDS_APP_TITLE, szTitle, MAX_LOADSTRING);
    LoadStringW(hInstance, IDC_SPLITFILE, szWindowClass, MAX_LOADSTRING);
    MyRegisterClass(hInstance);

    // Perform application initialization:
    if (!InitInstance(hInstance, nCmdShow))
    {
        return FALSE;
    }

    HACCEL hAccelTable = LoadAccelerators(hInstance, MAKEINTRESOURCE(IDC_SPLITFILE));

    MSG msg;

    // Main message loop:
    while (GetMessage(&msg, nullptr, 0, 0))
    {
        if (!TranslateAccelerator(msg.hwnd, hAccelTable, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    return (int)msg.wParam;
}

// ---------------------------------------------------------------------------
//  DEFAULT head / tail bytes (used when no head/tail file is chosen)
// ---------------------------------------------------------------------------
static const unsigned char HEAD[] = { 0x7A };
static const unsigned char TAIL[] = { 0xA7,0x4E };

// Get the text of an EDIT box, trimming spaces and " at both ends
static std::wstring GetText(HWND h)
{
    int len = GetWindowTextLengthW(h);
    std::wstring s(len + 1, L'\0');
    GetWindowTextW(h, &s[0], len + 1);
    s.resize(len);

    const wchar_t* trim = L" \t\"";
    size_t b = s.find_first_not_of(trim);
    if (b == std::wstring::npos) return L"";
    size_t e = s.find_last_not_of(trim);
    return s.substr(b, e - b + 1);
}

// Open the file dialog and write the chosen path into hTarget
static bool PickFile(HWND hWnd, HWND hTarget, const wchar_t* filter)
{
    OPENFILENAMEW ofn = { 0 };
    WCHAR szFile[MAX_PATH] = { 0 };
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hWnd;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = filter;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST;

    if (!GetOpenFileNameW(&ofn)) return false;
    SetWindowTextW(hTarget, szFile);
    return true;
}

// Read a small file (1 byte .. 1 MB) to use as head/tail bytes
static bool LoadBytes(const std::wstring& path, std::vector<unsigned char>& out, std::wstring& err)
{
    out.clear();
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) {
        err = L"Cannot open file: " + path;
        return false;
    }

    _fseeki64(f, 0, SEEK_END);
    long long size = _ftelli64(f);
    _fseeki64(f, 0, SEEK_SET);

    if (size <= 0 || size > 1024 * 1024) {
        fclose(f);
        err = L"Head/tail file must be between 1 byte and 1 MB:\n" + path;
        return false;
    }

    out.resize((size_t)size);
    size_t n = fread(out.data(), 1, out.size(), f);
    fclose(f);

    if (n != out.size()) {
        err = L"Read error: " + path;
        return false;
    }
    return true;
}

// Get head/tail bytes from the 2 file boxes; empty box = default bytes
static bool GetMarkers(std::vector<unsigned char>& head,
    std::vector<unsigned char>& tail, std::wstring& err)
{
    std::wstring hp = GetText(hEditHead);
    std::wstring tp = GetText(hEditTail);

    if (!hp.empty()) { if (!LoadBytes(hp, head, err)) return false; }
    else head.assign(HEAD, HEAD + sizeof(HEAD));

    if (!tp.empty()) { if (!LoadBytes(tp, tail, err)) return false; }
    else tail.assign(TAIL, TAIL + sizeof(TAIL));

    return true;
}

// Output name: empty -> fallback; no folder given -> same folder as srcPath
static std::wstring ResolveOut(const std::wstring& srcPath, const std::wstring& name,
    const std::wstring& fallback)
{
    if (name.empty()) return fallback;
    if (name.find_first_of(L"\\/:") != std::wstring::npos) return name;

    size_t slash = srcPath.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return name;
    return srcPath.substr(0, slash + 1) + name;
}

// ---------------------------------------------------------------------------
//  SPLIT:  <outBase>-1.path, <outBase>-2.path, ...
// ---------------------------------------------------------------------------
static bool DoSplit(const std::wstring& path, const std::wstring& outBase,
    unsigned long long chunkBytes,
    const std::vector<unsigned char>& head, const std::vector<unsigned char>& tail,
    int& partCount, std::wstring& err)
{
    FILE* in = nullptr;
    if (_wfopen_s(&in, path.c_str(), L"rb") != 0 || !in) {
        err = L"Cannot open source file";
        return false;
    }

    std::vector<unsigned char> buf(1024 * 1024);
    partCount = 0;

    while (true)
    {
        int c = fgetc(in);
        if (c == EOF) break;
        ungetc(c, in);

        ++partCount;
        std::wstring partPath = outBase + L"-" + std::to_wstring(partCount) + L".path";

        FILE* out = nullptr;
        if (_wfopen_s(&out, partPath.c_str(), L"wb") != 0 || !out) {
            err = L"Cannot create file: " + partPath;
            fclose(in);
            return false;
        }

        fwrite(head.data(), 1, head.size(), out);

        unsigned long long remain = chunkBytes;
        while (remain > 0)
        {
            size_t want = remain < buf.size() ? (size_t)remain : buf.size();
            size_t n = fread(buf.data(), 1, want, in);
            if (n == 0) break;
            if (fwrite(buf.data(), 1, n, out) != n) {
                fclose(out);
                fclose(in);
                err = L"Write error (disk full?)";
                return false;
            }
            remain -= n;
        }

        fwrite(tail.data(), 1, tail.size(), out);
        fclose(out);
    }

    fclose(in);

    if (partCount == 0) {
        err = L"Source file is empty";
        return false;
    }
    return true;
}

// If p is "xxx-N.path", strip it to "xxx" and return true
static bool BaseFromPart(std::wstring& p)
{
    const std::wstring ext = L".path";
    if (p.size() <= ext.size() ||
        p.compare(p.size() - ext.size(), ext.size(), ext) != 0) return false;

    size_t end = p.size() - ext.size();
    size_t dash = p.rfind(L'-', end - 1);
    if (dash == std::wstring::npos || dash + 1 >= end) return false;

    for (size_t k = dash + 1; k < end; ++k)
        if (!iswdigit(p[k])) return false;

    p.erase(dash);
    return true;
}

// Return only the file name part of a path
static std::wstring FileNameOf(const std::wstring& p)
{
    size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? p : p.substr(slash + 1);
}

// ---------------------------------------------------------------------------
//  MERGE:  read <base>-1.path, <base>-2.path, ... and write to outPath
// ---------------------------------------------------------------------------
static bool DoMerge(const std::wstring& base, const std::wstring& outPath,
    const std::vector<unsigned char>& head, const std::vector<unsigned char>& tail,
    int& partCount, std::wstring& err)
{
    FILE* out = nullptr;
    if (_wfopen_s(&out, outPath.c_str(), L"wb") != 0 || !out) {
        err = L"Cannot create file: " + outPath;
        return false;
    }

    std::vector<unsigned char> buf(1024 * 1024);
    partCount = 0;

    auto fail = [&](FILE* in, const std::wstring& msg) {
        if (in) fclose(in);
        fclose(out);
        _wremove(outPath.c_str());
        err = msg;
        return false;
        };

    const long long hs = (long long)head.size();
    const long long ts = (long long)tail.size();

    while (true)
    {
        std::wstring partPath = base + L"-" + std::to_wstring(partCount + 1) + L".path";
        FILE* in = nullptr;
        if (_wfopen_s(&in, partPath.c_str(), L"rb") != 0 || !in) break;

        _fseeki64(in, 0, SEEK_END);
        long long size = _ftelli64(in);

        if (size < hs + ts)
            return fail(in, L"Part " + std::to_wstring(partCount + 1) + L" is too small/corrupted");

        std::vector<unsigned char> hbuf((size_t)hs), tbuf((size_t)ts);

        _fseeki64(in, 0, SEEK_SET);
        fread(hbuf.data(), 1, (size_t)hs, in);
        _fseeki64(in, size - ts, SEEK_SET);
        fread(tbuf.data(), 1, (size_t)ts, in);

        if (hbuf != head || tbuf != tail)
            return fail(in, L"Part " + std::to_wstring(partCount + 1) + L" has wrong head/tail bytes");

        _fseeki64(in, hs, SEEK_SET);
        long long remain = size - hs - ts;
        while (remain > 0)
        {
            size_t want = remain < (long long)buf.size() ? (size_t)remain : buf.size();
            size_t n = fread(buf.data(), 1, want, in);
            if (n == 0) return fail(in, L"Read error in part " + std::to_wstring(partCount + 1));
            if (fwrite(buf.data(), 1, n, out) != n)
                return fail(in, L"Write error (disk full?)");
            remain -= n;
        }

        fclose(in);
        ++partCount;
    }

    fclose(out);
    if (partCount == 0) {
        _wremove(outPath.c_str());
        err = L"Part not found: \"" + base + L"-1.path\"";
        return false;
    }
    return true;
}

//
//  FUNCTION: MyRegisterClass()
//
//  PURPOSE: Registers the window class.
//
ATOM MyRegisterClass(HINSTANCE hInstance)
{
    WNDCLASSEXW wcex;

    wcex.cbSize = sizeof(WNDCLASSEX);

    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WndProc;
    wcex.cbClsExtra = 0;
    wcex.cbWndExtra = 0;
    wcex.hInstance = hInstance;
    wcex.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_SPLITFILE));
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcex.lpszMenuName = MAKEINTRESOURCEW(IDC_SPLITFILE);
    wcex.lpszClassName = szWindowClass;
    wcex.hIconSm = LoadIcon(wcex.hInstance, MAKEINTRESOURCE(IDI_SMALL));

    return RegisterClassExW(&wcex);
}

//
//   FUNCTION: InitInstance(HINSTANCE, int)
//
//   PURPOSE: Saves instance handle and creates main window
//
BOOL InitInstance(HINSTANCE hInstance, int nCmdShow)
{
    hInst = hInstance; // Store instance handle in our global variable

    // Fixed-size frame; compute window size from a 480 x 285 client area (with menu)
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = { 0, 0, 480, 285 };
    AdjustWindowRect(&rc, style, TRUE);

    HWND hWnd = CreateWindowW(szWindowClass, L"Split File - Windows", style,
        CW_USEDEFAULT, 0, rc.right - rc.left, rc.bottom - rc.top,
        nullptr, nullptr, hInstance, nullptr);

    if (!hWnd)
    {
        return FALSE;
    }

    ShowWindow(hWnd, nCmdShow);
    UpdateWindow(hWnd);

    return TRUE;
}

static BOOL CALLBACK SetFontProc(HWND h, LPARAM lp)
{
    SendMessage(h, WM_SETFONT, (WPARAM)lp, TRUE);
    return TRUE;
}

//
//  FUNCTION: WndProc(HWND, UINT, WPARAM, LPARAM)
//
//  PURPOSE: Processes messages for the main window.
//
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
    {
        HFONT hFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);

        // --- File path ---
        CreateWindowW(L"STATIC", L"File path:",
            WS_CHILD | WS_VISIBLE, 20, 15, 120, 20, hWnd, nullptr, hInst, nullptr);
        hEditPath = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            20, 37, 330, 24, hWnd, (HMENU)IDC_EDIT_PATH, hInst, nullptr);
        CreateWindowW(L"BUTTON", L"Browse...",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            360, 37, 85, 24, hWnd, (HMENU)IDC_BTN_BROWSE, hInst, nullptr);

        // --- Part size ---
        CreateWindowW(L"STATIC", L"Part size (MB):",
            WS_CHILD | WS_VISIBLE, 20, 75, 180, 20, hWnd, nullptr, hInst, nullptr);
        hEditSize = CreateWindowW(L"EDIT", L"12",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_NUMBER,
            200, 72, 80, 24, hWnd, (HMENU)IDC_EDIT_SIZE, hInst, nullptr);

        // --- Head bytes file ---
        CreateWindowW(L"STATIC", L"Head bytes file:",
            WS_CHILD | WS_VISIBLE, 20, 107, 105, 20, hWnd, nullptr, hInst, nullptr);
        hEditHead = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            130, 104, 220, 24, hWnd, (HMENU)IDC_EDIT_HEAD, hInst, nullptr);
        CreateWindowW(L"BUTTON", L"Browse...",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            360, 104, 85, 24, hWnd, (HMENU)IDC_BTN_HEAD, hInst, nullptr);

        // --- Tail bytes file ---
        CreateWindowW(L"STATIC", L"Tail bytes file:",
            WS_CHILD | WS_VISIBLE, 20, 137, 105, 20, hWnd, nullptr, hInst, nullptr);
        hEditTail = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            130, 134, 220, 24, hWnd, (HMENU)IDC_EDIT_TAIL, hInst, nullptr);
        CreateWindowW(L"BUTTON", L"Browse...",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            360, 134, 85, 24, hWnd, (HMENU)IDC_BTN_TAIL, hInst, nullptr);

        // --- Output name ---
        CreateWindowW(L"STATIC", L"Output name:",
            WS_CHILD | WS_VISIBLE, 20, 167, 105, 20, hWnd, nullptr, hInst, nullptr);
        hEditOut = CreateWindowW(L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL,
            130, 164, 315, 24, hWnd, (HMENU)IDC_EDIT_OUT, hInst, nullptr);

        // --- Hint ---
        CreateWindowW(L"STATIC",
            L"Empty head/tail box = default bytes. Picking a part file (xxx-1.path) fills in the original name automatically.",
            WS_CHILD | WS_VISIBLE, 20, 197, 425, 32, hWnd, nullptr, hInst, nullptr);

        // --- Buttons ---
        CreateWindowW(L"BUTTON", L"Split",
            WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
            80, 237, 140, 32, hWnd, (HMENU)IDC_BTN_SPLIT, hInst, nullptr);
        CreateWindowW(L"BUTTON", L"Merge",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            260, 237, 140, 32, hWnd, (HMENU)IDC_BTN_MERGE, hInst, nullptr);

        // Apply the font to all child controls
        EnumChildWindows(hWnd, SetFontProc, (LPARAM)hFont);
    }
    break;

    case WM_COMMAND:
    {
        int wmId = LOWORD(wParam);
        switch (wmId)
        {
        case IDC_BTN_BROWSE:
        {
            if (!PickFile(hWnd, hEditPath, L"All Files\0*.*\0Part files (*.path)\0*.path\0"))
                break;

            // Picked a part file (xxx-1.path): output name = original file name
            static bool outAuto = false;
            std::wstring orig = GetText(hEditPath);
            if (BaseFromPart(orig))
            {
                SetWindowTextW(hEditOut, FileNameOf(orig).c_str());
                outAuto = true;
            }
            else if (outAuto)
            {
                SetWindowTextW(hEditOut, L"");
                outAuto = false;
            }
        }
        break;

        case IDC_BTN_HEAD:
            PickFile(hWnd, hEditHead, L"All Files\0*.*\0");
            break;

        case IDC_BTN_TAIL:
            PickFile(hWnd, hEditTail, L"All Files\0*.*\0");
            break;

        case IDC_BTN_SPLIT:
        {
            std::wstring filePath = GetText(hEditPath);
            if (filePath.empty())
            {
                MessageBoxW(hWnd, L"Please choose a file first!", L"Notice", MB_ICONWARNING);
                break;
            }

            unsigned long long mb = _wcstoui64(GetText(hEditSize).c_str(), nullptr, 10);
            if (mb == 0)
            {
                MessageBoxW(hWnd, L"Part size must be greater than 0!", L"Notice", MB_ICONWARNING);
                break;
            }

            std::vector<unsigned char> head, tail;
            std::wstring err;
            if (!GetMarkers(head, tail, err))
            {
                MessageBoxW(hWnd, err.c_str(), L"Error", MB_OK | MB_ICONERROR);
                break;
            }

            // Base name of the parts: <name>-1.path ... (empty = same as source file)
            std::wstring outBase = ResolveOut(filePath, GetText(hEditOut), filePath);

            int parts = 0;
            SetCursor(LoadCursor(nullptr, IDC_WAIT));
            bool ok = DoSplit(filePath, outBase, mb * 1024ULL * 1024ULL, head, tail, parts, err);
            SetCursor(LoadCursor(nullptr, IDC_ARROW));

            if (ok)
            {
                std::wstring msg = L"Split into " + std::to_wstring(parts) +
                    L" parts:\n" + outBase + L"-1.path ...";
                MessageBoxW(hWnd, msg.c_str(), L"Done", MB_OK | MB_ICONINFORMATION);
            }
            else
            {
                MessageBoxW(hWnd, err.c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
        }
        break;

        case IDC_BTN_MERGE:
        {
            std::wstring filePath = GetText(hEditPath);
            if (filePath.empty())
            {
                MessageBoxW(hWnd, L"Please choose a file first!", L"Notice", MB_ICONWARNING);
                break;
            }

            std::wstring base = filePath;
            bool fromPart = BaseFromPart(base);   // either "done.bin-1.path" or "done.bin" works

            std::vector<unsigned char> head, tail;
            std::wstring err;
            if (!GetMarkers(head, tail, err))
            {
                MessageBoxW(hWnd, err.c_str(), L"Error", MB_OK | MB_ICONERROR);
                break;
            }

            // Output file: empty name = original name (part file given) or <base>.merged
            std::wstring outPath = ResolveOut(base, GetText(hEditOut),
                fromPart ? base : base + L".merged");

            if (GetFileAttributesW(outPath.c_str()) != INVALID_FILE_ATTRIBUTES)
            {
                std::wstring q = L"File already exists:\n" + outPath + L"\n\nOverwrite?";
                if (MessageBoxW(hWnd, q.c_str(), L"Confirm", MB_YESNO | MB_ICONQUESTION) != IDYES)
                    break;
            }

            int parts = 0;
            SetCursor(LoadCursor(nullptr, IDC_WAIT));
            bool ok = DoMerge(base, outPath, head, tail, parts, err);
            SetCursor(LoadCursor(nullptr, IDC_ARROW));

            if (ok)
            {
                std::wstring msg = L"Merged " + std::to_wstring(parts) +
                    L" parts into:\n" + outPath;
                MessageBoxW(hWnd, msg.c_str(), L"Done", MB_OK | MB_ICONINFORMATION);
            }
            else
            {
                MessageBoxW(hWnd, err.c_str(), L"Error", MB_OK | MB_ICONERROR);
            }
        }
        break;

        case IDM_EXIT:
            DestroyWindow(hWnd);
            break;
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
        }
    }
    break;

    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        EndPaint(hWnd, &ps);
    }
    break;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}
