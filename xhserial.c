/* ============================================================
 * XHSERIAL - Creo Parametric Pro/TOOLKIT auxiliary application
 * Free-standing serial number balloon (xh.sym, variable text A)
 *
 * UI: three ribbon commands ("Serial Options...", "Add Subdirs",
 *     "Mark Key Dimensions").
 *     The modeless options panel is shown on demand, stays above the
 *     active Creo window, and provides Next Number / Angle / Height /
 *     Scale / Current Symbol plus symbol picker, continuous insert and
 *     star key-dimension marking. Height and Scale are linked through the
 *     instance's default height.
 * Config: xhserial.ini (6 lines; legacy 4 lines supported).
 *         search_path augmentation is session-only (no config.pro writes).
 * Build: build.bat
 * ============================================================ */

#define PRO_USE_VAR_ARGS

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>
#include <io.h>
#include <string.h>
#include <math.h>

#include <ProToolkit.h>
#include <ProMdl.h>
#include <ProDrawing.h>
#include <ProDtlsymdef.h>
#include <ProDtlsyminst.h>
#include <ProDtlattach.h>
#include <ProUtil.h>
#include <ProArray.h>
#include <ProMenu.h>
#include <ProMenubar.h>
#include <ProMessage.h>
#include <ProGraphic.h>
#include <ProWindows.h>
#include <ProUICmd.h>
#include <ProSelection.h>
#include <ProDimension.h>
#include <ProRibbon.h>
#include <ProUIDialog.h>
#include <ProUIInputpanel.h>
#include <ProUILabel.h>
#include <ProUIPushbutton.h>

#define MSG_FILE          "xhserial.txt"
#define MSG_FILE_W        L"xhserial.txt"
#define SYMBOL_NAME_DEFAULT L"xh"
#define VARTEXT_DEFAULT   L"A"
#define SYMBOL_DIR        L"symbols"
#define AUTO_FLAG         L"AUTO"

#define CMD_PANEL         "XhSerialPanel"
#define CMD_ADD_SUBDIRS   "XhSerialAddSubdirs"
#define CMD_KEYDIM        "XhSerialKeyDim"
#define BTN_PANEL         "XhSerialPanelBtn"
#define BTN_ADD_SUBDIRS   "XhSerialAddSubdirsBtn"
#define BTN_KEYDIM        "XhSerialKeyDimBtn"
#define KEYDIM_MARK       L"\u2605"    /* U+2605 BLACK STAR */
#define MENU_NAME         "Utilities"

#define DLG_NAME          "xhserial_options"
#define INI_NAME          L"xhserial.ini"
#define LOG_NAME          L"xhserial.log"
#define RIBBON_FILE       L"toolkitribbonui.rbn"
#define RIBBON_FILE_ALT   L"xhserial.rbn"

#define MAX_ADD_DIRS      300
#define MAX_SUBDIR_DEPTH  6
#define MAX_AUTO_DIRS     24
#define XH_A_REPARSE      0x400   /* FILE_ATTRIBUTE_REPARSE_POINT */
#define DEFAULT_HEIGHT    2.0

#define CHK(call) do { st = (call); if (st != PRO_TK_NO_ERROR) return st; } while (0)

static int     gNextNo = 1;
static double  gAngleDeg = 0.0;
static double  gHeight = DEFAULT_HEIGHT;
static double  gScale = 1.0;         /* relative to default instance height */
static double  gBaseHeight = DEFAULT_HEIGHT; /* last observed default instance height */
static int     gHeightScaleLast = 1; /* 1 = height edited last, 2 = scale edited last */
static int     gInsertRunning = 0;
static int     gInsertStop = 0;
static int     gKeyDimRunning = 0;
static int     gPanelBuilt = 0;
static int     gPanelClosing = 0;
static int     gPanelSyncing = 0;
static int     gMsgRepaired = 0;
static wchar_t gDllDir[PRO_PATH_SIZE] = L"";
static wchar_t gSymbolSpec[PRO_PATH_SIZE] = AUTO_FLAG;
static wchar_t gVartextName[PRO_LINE_SIZE] = VARTEXT_DEFAULT;
static wchar_t gSymName[PRO_NAME_SIZE] = SYMBOL_NAME_DEFAULT;
static wchar_t gChosenSymPath[PRO_PATH_SIZE] = L"";
static wchar_t gLastUsedPath[PRO_PATH_SIZE] = L"";
static wchar_t gSubdirCandidates[MAX_ADD_DIRS][PRO_PATH_SIZE];

/* ---------- small helpers ---------- */

/* Resolve this DLL's own HMODULE from an address inside it.
   GetModuleFileNameW(NULL, ...) returns parametric.exe, NOT the DLL path;
   using NULL would put ini/log/self-healing files into Creo's bin folder.
   Do not rename to GetDllDirectory (windows.h maps that to GetDllDirectoryA). */
static void XhGetDllDir(wchar_t *dir, int maxLen) {
    wchar_t path[MAX_PATH];
    wchar_t *p;
    HMODULE hMod = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            (LPCWSTR)(UINT_PTR)XhGetDllDir, &hMod) ||
        hMod == NULL || GetModuleFileNameW(hMod, path, MAX_PATH) == 0) {
        GetModuleFileNameW(NULL, path, MAX_PATH);
    }
    p = wcsrchr(path, L'\\');
    if (p != NULL) *p = L'\0';
    wcsncpy_s(dir, (size_t)maxLen, path, _TRUNCATE);
}

static void XhPath(wchar_t *out, int maxLen, const wchar_t *file) {
    swprintf(out, (size_t)maxLen, L"%s\\%s", gDllDir, file);
}

static void TrimW(wchar_t *s) {
    size_t n;
    wchar_t *p;
    if (s == NULL) return;
    while (*s == L' ' || *s == L'\t' || *s == L'\r' || *s == L'\n') s++;
    n = wcslen(s);
    while (n > 0 && (s[n - 1] == L' ' || s[n - 1] == L'\t' ||
                     s[n - 1] == L'\r' || s[n - 1] == L'\n')) s[--n] = L'\0';
    for (p = s; *p; p++) if (*p == L'/') *p = L'\\';
}

static void NormalizeDir(wchar_t *s) {
    size_t n;
    if (s == NULL) return;
    TrimW(s);
    n = wcslen(s);
    while (n > 1 && s[n - 1] == L'\\') s[--n] = L'\0';
}

static void XhTrace(const wchar_t *fmt, ...) {
    wchar_t logPath[PRO_PATH_SIZE];
    FILE *fp = NULL;
    va_list args;
    XhPath(logPath, PRO_PATH_SIZE, LOG_NAME);
    if (_wfopen_s(&fp, logPath, L"a, ccs=UTF-8") == 0 && fp != NULL) {
        va_start(args, fmt);
        vfwprintf(fp, fmt, args);
        va_end(args);
        fwprintf(fp, L"\n");
        fclose(fp);
    }
}

/* ---------- self-healing message files ----------
 * Chinese text is stored as \u escapes so this C source stays pure ASCII.
 */
static const wchar_t *MSG_EN_CONTENT =
    L"XhSerialBtn\nInsert Serial\n#\n\n"
    L"XhSerialBtnHelp\nPlace auto-incrementing serial symbol continuously\n#\n\n"
    L"XhSerialSetNoBtn\nSet Next Number\n#\n\n"
    L"XhSerialSetNoBtnHelp\nSet the starting serial number for the next insertion\n#\n\n"
    L"XhSerialSetAngleBtn\nSet Symbol Angle\n#\n\n"
    L"XhSerialSetAngleBtnHelp\nSet the symbol rotation angle in degrees\n#\n\n"
    L"XhSerialPickSymBtn\nSelect Symbol...\n#\n\n"
    L"XhSerialPickSymBtnHelp\nChoose a .sym file from the Creo file browser\n#\n\n"
    L"XhSerialAutoSymBtn\nAuto Symbol\n#\n\n"
    L"XhSerialAutoSymBtnHelp\nSwitch back to automatic Creo symbol directory lookup\n#\n\n"
    L"XH_SET_NO_PROMPT\nEnter next serial number (1~999999):\n#\n\n"
    L"XH_SET_NO_OK\nNext serial number updated\n#\n\n"
    L"XH_SET_ANGLE_PROMPT\nEnter symbol angle in degrees (-360~360):\n#\n\n"
    L"XH_SET_ANGLE_OK\nSymbol angle updated\n#\n\n"
    L"XH_PROMPT\nClick on sheet to place serial number (middle/right button to finish)\n#\n\n"
    L"XH_ERR_DWG\nOpen a drawing first\n#\n\n"
    L"XH_ERR_SYM\nCannot load symbol; please pick a .sym file\n#\n\n"
    L"XH_SYM_SET\nSymbol selected and saved to xhserial.ini\n#\n\n"
    L"XH_SYM_AUTO\nSwitched to automatic Creo symbol directory lookup\n#\n\n"
    L"XhSerialAddSubdirsBtn\nAdd Subdirs to Search Path\n#\n\n"
    L"XhSerialAddSubdirsBtnHelp\nTemporarily append working directory subfolders to search_path\n#\n\n"
    L"XH_SEARCHPATH_OK\nWorking directory subfolders added to search_path (session only)\n#\n\n"
    L"XH_SEARCHPATH_NONE\nNo new subfolders to add to search_path\n#\n\n"
    L"XH_ERR_CWD\nCannot read the current working directory\n#\n\n"
    L"XhSerialPanelBtn\nSerial Options...\n#\n\n"
    L"XhSerialPanelBtnHelp\nOpen the modeless serial options panel\n#\n\n"
    L"XhSerialKeyDimBtn\nMark Key Dimensions\n#\n\n"
    L"XhSerialKeyDimBtnHelp\nToggle \u2605 key mark on dimensions (middle/right button to finish)\n#\n\n"
    L"XH_KEYDIM_PROMPT\nClick dimensions to toggle \u2605 key mark (middle/right button to finish)\n#\n\n"
    L"XH_KEYDIM_ADD\n\u2605 key mark added\n#\n\n"
    L"XH_KEYDIM_CLEAR\n\u2605 key mark removed\n#\n\n"
    L"XH_KEYDIM_SKIP\nNot a dimension, skipped\n#\n\n"
    L"XH_KEYDIM_FAIL\nCannot modify dimension prefix\n#\n\n"
    L"XH_KEYDIM_DONE\nKey dimension marking finished\n#\n\n"
    L"XH_KEYDIM_CANCEL\nNo dimension changed\n#\n";

static const wchar_t *MSG_ZH_CONTENT =
    L"XhSerialBtn\n\u63D2\u5165\u5E8F\u53F7\n#\n\n"
    L"XhSerialBtnHelp\n\u8FDE\u7EED\u653E\u7F6E\u81EA\u52A8\u9012\u589E\u5E8F\u53F7\n#\n\n"
    L"XhSerialSetNoBtn\n\u4E0B\u4E2A\u5E8F\u53F7\n#\n\n"
    L"XhSerialSetNoBtnHelp\n\u8BBE\u7F6E\u4E0B\u4E00\u6B21\u63D2\u5165\u7684\u8D77\u59CB\u5E8F\u53F7\n#\n\n"
    L"XhSerialSetAngleBtn\n\u7B26\u53F7\u89D2\u5EA6\n#\n\n"
    L"XhSerialSetAngleBtnHelp\n\u8BBE\u7F6E\u7B26\u53F7\u65CB\u8F6C\u89D2\u5EA6\uFF08\u5EA6\uFF09\n#\n\n"
    L"XhSerialPickSymBtn\n\u9009\u62E9\u7B26\u53F7\u2026\n#\n\n"
    L"XhSerialPickSymBtnHelp\n\u4ECE\u6587\u4EF6\u6D4F\u89C8\u5668\u9009\u62E9 .sym \u7B26\u53F7\u6587\u4EF6\n#\n\n"
    L"XhSerialAutoSymBtn\n\u81EA\u52A8\u67E5\u627E\u7B26\u53F7\n#\n\n"
    L"XhSerialAutoSymBtnHelp\n\u5207\u56DE\u81EA\u52A8\u67E5\u627E Creo \u7B26\u53F7\u76EE\u5F55\n#\n\n"
    L"XH_SET_NO_PROMPT\n\u8F93\u5165\u4E0B\u4E2A\u5E8F\u53F7 (1~999999)\uFF1A\n#\n\n"
    L"XH_SET_NO_OK\n\u5DF2\u8BBE\u7F6E\u4E0B\u4E2A\u5E8F\u53F7\n#\n\n"
    L"XH_SET_ANGLE_PROMPT\n\u8F93\u5165\u7B26\u53F7\u89D2\u5EA6 (-360~360)\uFF1A\n#\n\n"
    L"XH_SET_ANGLE_OK\n\u5DF2\u8BBE\u7F6E\u7B26\u53F7\u89D2\u5EA6\n#\n\n"
    L"XH_PROMPT\n\u70B9\u51FB\u56FE\u7EB8\u653E\u7F6E\u5E8F\u53F7\uFF08\u4E2D\u952E\u6216\u53F3\u952E\u7ED3\u675F\uFF09\n#\n\n"
    L"XH_ERR_DWG\n\u8BF7\u5148\u6253\u5F00\u5DE5\u7A0B\u56FE\n#\n\n"
    L"XH_ERR_SYM\n\u65E0\u6CD5\u52A0\u8F7D\u7B26\u53F7\uFF0C\u8BF7\u624B\u52A8\u9009\u62E9 .sym \u6587\u4EF6\n#\n\n"
    L"XH_SYM_SET\n\u5DF2\u9009\u62E9\u7B26\u53F7\u5E76\u4FDD\u5B58\u5230 xhserial.ini\n#\n\n"
    L"XH_SYM_AUTO\n\u5DF2\u5207\u6362\u4E3A\u81EA\u52A8\u67E5\u627E Creo \u7B26\u53F7\u76EE\u5F55\n#\n\n"
    L"XhSerialAddSubdirsBtn\n\u53E0\u52A0\u5B50\u76EE\u5F55\n#\n\n"
    L"XhSerialAddSubdirsBtnHelp\n\u628A\u5DE5\u4F5C\u76EE\u5F55\u4E0B\u7684\u5B50\u76EE\u5F55\u4E34\u65F6\u53E0\u52A0\u8FDB search_path\uFF08\u4E0D\u5199 config.pro\uFF0C\u91CD\u542F Creo \u540E\u5931\u6548\uFF09\n#\n\n"
    L"XH_SEARCHPATH_OK\n\u5DF2\u4E34\u65F6\u53E0\u52A0\u5DE5\u4F5C\u76EE\u5F55\u7684\u5B50\u76EE\u5F55\u5230 search_path\uFF08\u91CD\u542F Creo \u540E\u5931\u6548\uFF09\n#\n\n"
    L"XH_SEARCHPATH_NONE\n\u6CA1\u6709\u53EF\u65B0\u589E\u7684\u5B50\u76EE\u5F55\n#\n\n"
    L"XH_ERR_CWD\n\u65E0\u6CD5\u8BFB\u53D6\u5F53\u524D\u5DE5\u4F5C\u76EE\u5F55\n#\n\n"
    L"XhSerialPanelBtn\n\u5E8F\u53F7\u9009\u9879\u2026\n#\n\n"
    L"XhSerialPanelBtnHelp\n\u6253\u5F00\u5E8F\u53F7\u5DE5\u5177\u9009\u9879\u677F\n#\n\n"
    L"XhSerialKeyDimBtn\n\u91CD\u70B9\u5C3A\u5BF8 \u2605 \u6807\u8BB0\n#\n\n"
    L"XhSerialKeyDimBtnHelp\n\u8FDE\u7EED\u70B9\u51FB\u5C3A\u5BF8\u5207\u6362 \u2605 \u91CD\u70B9\u6807\u8BB0\uFF08\u4E2D\u952E\u6216\u53F3\u952E\u7ED3\u675F\uFF09\n#\n\n"
    L"XH_KEYDIM_PROMPT\n\u70B9\u51FB\u5C3A\u5BF8\u5207\u6362 \u2605 \u91CD\u70B9\u6807\u8BB0\uFF08\u4E2D\u952E\u6216\u53F3\u952E\u7ED3\u675F\uFF09\n#\n\n"
    L"XH_KEYDIM_ADD\n\u5DF2\u52A0 \u2605 \u91CD\u70B9\u6807\u8BB0\n#\n\n"
    L"XH_KEYDIM_CLEAR\n\u5DF2\u53D6\u6D88 \u2605 \u91CD\u70B9\u6807\u8BB0\n#\n\n"
    L"XH_KEYDIM_SKIP\n\u4E0D\u662F\u666E\u901A\u5C3A\u5BF8\uFF0C\u5DF2\u8DF3\u8FC7\n#\n\n"
    L"XH_KEYDIM_FAIL\n\u65E0\u6CD5\u4FEE\u6539\u8BE5\u5C3A\u5BF8\u524D\u7F00\n#\n\n"
    L"XH_KEYDIM_DONE\n\u91CD\u70B9\u5C3A\u5BF8\u6807\u8BB0\u7ED3\u675F\n#\n\n"
    L"XH_KEYDIM_CANCEL\n\u672A\u4FEE\u6539\u4EFB\u4F55\u5C3A\u5BF8\n#\n";

static int MsgFileHasKeys(const wchar_t *path) {
    static const char *keys[] = {
        "XhSerialPanelBtn", "XhSerialPanelBtnHelp",
        "XhSerialAddSubdirsBtn", "XhSerialAddSubdirsBtnHelp",
        "XhSerialKeyDimBtn", "XhSerialKeyDimBtnHelp", "XH_KEYDIM_PROMPT",
        "XH_PROMPT", "XH_ERR_SYM", "XH_SYM_SET", "XH_SYM_AUTO",
        "XH_SEARCHPATH_OK", "XH_ERR_CWD", NULL
    };
    FILE *fp = NULL;
    char buf[16384], *r, *w;
    size_t n, klen;
    int i;
    if (_wfopen_s(&fp, path, L"rb") != 0 || fp == NULL) return 0;
    n = fread(buf, 1, sizeof(buf) - 1, fp);
    buf[n] = '\0';
    fclose(fp);
    if (strstr(buf, "#\\n") != NULL) return 0; /* literal \n damage */
    for (r = buf, w = buf; *r; r++) if (*r != '\r') *w++ = *r;
    *w = '\0';
    for (i = 0; keys[i] != NULL; i++) {
        char pat[128];
        klen = strlen(keys[i]);
        sprintf_s(pat, sizeof(pat), "\n%s\n", keys[i]);
        if (strstr(buf, pat) == NULL &&
            !(strncmp(buf, keys[i], klen) == 0 && buf[klen] == '\n')) return 0;
    }
    return strstr(buf, "\n#\n") != NULL;
}

static void WriteMsgFile(const wchar_t *path, const wchar_t *content) {
    int n = WideCharToMultiByte(CP_ACP, 0, content, -1, NULL, 0, NULL, NULL);
    char *buf;
    FILE *fp = NULL;
    if (n <= 0 || (buf = (char*)malloc((size_t)n)) == NULL) return;
    WideCharToMultiByte(CP_ACP, 0, content, -1, buf, n, NULL, NULL);
    if (_wfopen_s(&fp, path, L"wb") == 0 && fp != NULL) {
        fwrite(buf, 1, (size_t)(n - 1), fp);
        fclose(fp);
        XhTrace(L"MSG FILE REPAIRED: %s (%d bytes)", path, n - 1);
    } else {
        XhTrace(L"MSG FILE WRITE FAIL: %s", path);
    }
    free(buf);
}

static void ReadTextDirFromDat(wchar_t *out, int maxLen) {
    wchar_t datPath[PRO_PATH_SIZE];
    FILE *fp = NULL;
    char line[1024], *p;
    size_t len, wlen;
    out[0] = L'\0';
    XhPath(datPath, PRO_PATH_SIZE, L"xhserial.dat");
    if (_wfopen_s(&fp, datPath, L"rb") != 0 || fp == NULL) return;
    while (fgets(line, (int)sizeof(line), fp) != NULL) {
        if (strncmp(line, "text_dir", 8) != 0) continue;
        p = line + 8;
        while (*p == ' ' || *p == '\t') p++;
        len = strlen(p);
        while (len > 0 && (p[len - 1] == '\r' || p[len - 1] == '\n' ||
                           p[len - 1] == ' ' || p[len - 1] == '\t')) p[--len] = '\0';
        MultiByteToWideChar(CP_ACP, 0, p, -1, out, maxLen);
        TrimW(out);
        if (out[0] == L'"') wmemmove(out, out + 1, wcslen(out)); /* legacy quotes */
        wlen = wcslen(out);
        if (wlen > 0 && out[wlen - 1] == L'"') out[wlen - 1] = L'\0';
        TrimW(out);
        XhTrace(L"DAT text_dir=%s", out);
        break;
    }
    fclose(fp);
}

static void EnsureOneMsgDir(const wchar_t *textDir) {
    static const wchar_t *subs[2] = { L"usascii", L"chinese_cn" };
    const wchar_t *contents[2] = { MSG_EN_CONTENT, MSG_ZH_CONTENT };
    wchar_t path[PRO_PATH_SIZE];
    int i;
    for (i = 0; i < 2; i++) {
        swprintf(path, PRO_PATH_SIZE, L"%s\\%s\\%s", textDir, subs[i], MSG_FILE_W);
        if (!MsgFileHasKeys(path)) {
            WriteMsgFile(path, contents[i]);
            gMsgRepaired = 1;
        }
    }
    /* Fallback: some Creo builds read <text_dir>\xhserial.txt directly */
    swprintf(path, PRO_PATH_SIZE, L"%s\\%s", textDir, MSG_FILE_W);
    if (!MsgFileHasKeys(path)) {
        WriteMsgFile(path, MSG_EN_CONTENT);
        gMsgRepaired = 1;
    }
}

static void EnsureAllMessageFiles(void) {
    wchar_t localText[PRO_PATH_SIZE], datText[PRO_PATH_SIZE];
    swprintf(localText, PRO_PATH_SIZE, L"%s\\text", gDllDir);
    ReadTextDirFromDat(datText, PRO_PATH_SIZE);
    EnsureOneMsgDir(localText);
    if (datText[0] != L'\0' && _wcsicmp(datText, localText) != 0) {
        EnsureOneMsgDir(datText);
    }
}

/* ---------- ini config ---------- */

static void LoadIni(void) {
    wchar_t path[PRO_PATH_SIZE], line[PRO_PATH_SIZE * 2];
    FILE *fp = NULL;
    int i;
    gNextNo = 1; gAngleDeg = 0.0; gHeight = DEFAULT_HEIGHT; gScale = 1.0;
    gBaseHeight = DEFAULT_HEIGHT; gHeightScaleLast = 1;
    wcscpy_s(gSymbolSpec, PRO_PATH_SIZE, AUTO_FLAG);
    wcscpy_s(gVartextName, PRO_LINE_SIZE, VARTEXT_DEFAULT);
    XhPath(path, PRO_PATH_SIZE, INI_NAME);
    if (_wfopen_s(&fp, path, L"r, ccs=UTF-8") != 0 || fp == NULL) return;
    for (i = 0; i < 6 && fgetws(line, (int)(sizeof(line) / sizeof(wchar_t)), fp) != NULL; i++) {
        double v;
        TrimW(line);
        if (line[0] == L'\0' || line[0] == L'!') continue;
        if (i == 1) wcsncpy_s(gSymbolSpec, PRO_PATH_SIZE, line, _TRUNCATE);
        else if (i == 2) wcsncpy_s(gVartextName, PRO_LINE_SIZE, line, _TRUNCATE);
        else if (swscanf(line, L"%lf", &v) == 1) {
            if (i == 0 && v >= 1 && v <= 999999) gNextNo = (int)v;
            else if (i == 3 && v >= -360.0 && v <= 360.0) gAngleDeg = v;
            else if (i == 4 && v >= 0.0 && v <= 10000.0) gHeight = v;
            else if (i == 5 && v > 0.0 && v <= 100.0) gScale = v;
        }
    }
    fclose(fp);
}

static void SaveIni(void) {
    wchar_t path[PRO_PATH_SIZE];
    FILE *fp = NULL;
    XhPath(path, PRO_PATH_SIZE, INI_NAME);
    if (_wfopen_s(&fp, path, L"w, ccs=UTF-8") == 0 && fp != NULL) {
        fwprintf(fp, L"%d\n%s\n%s\n%.6f\n%.6f\n%.6f\n",
                 gNextNo, gSymbolSpec, gVartextName, gAngleDeg, gHeight, gScale);
        fclose(fp);
    }
}

static void ApplySymbolSpec(void) {
    wchar_t spec[PRO_PATH_SIZE], *dot, *slash;
    wcscpy_s(spec, PRO_PATH_SIZE, gSymbolSpec);
    TrimW(spec);
    gChosenSymPath[0] = L'\0';
    wcscpy_s(gSymName, PRO_NAME_SIZE, SYMBOL_NAME_DEFAULT);
    if (spec[0] == L'\0' || _wcsicmp(spec, AUTO_FLAG) == 0) {
        XhTrace(L"MODE AUTO");
        return;
    }
    dot = wcsrchr(spec, L'.');
    if (dot != NULL && _wcsicmp(dot, L".sym") == 0) {
        wcscpy_s(gChosenSymPath, PRO_PATH_SIZE, spec);
        slash = wcsrchr(spec, L'\\');
        wcsncpy_s(gSymName, PRO_NAME_SIZE, slash ? slash + 1 : spec, _TRUNCATE);
        dot = wcsrchr(gSymName, L'.');
        if (dot != NULL) *dot = L'\0';
    } else {
        NormalizeDir(spec);
        swprintf(gChosenSymPath, PRO_PATH_SIZE, L"%s\\%s.sym", spec, SYMBOL_NAME_DEFAULT);
    }
    if (gSymName[0] == L'\0') wcscpy_s(gSymName, PRO_NAME_SIZE, SYMBOL_NAME_DEFAULT);
    XhTrace(L"MODE MANUAL path=%s name=%s", gChosenSymPath, gSymName);
}

/* ---------- symbol definition retrieval ----------
 * ProDrawingDtlsymdefRetrieve resolves filepath relative to pro_symbol_dir,
 * so try the official sample pattern (absolute dir + base name) first, then
 * several working-directory fallbacks.
 */
static ProError TryLoadFromDir(ProDrawing drawing, const wchar_t *dir,
                               const wchar_t *symName, int version,
                               ProDtlsymdef *symdef) {
    ProPath fp = {0}, oldDir = {0}, parent = {0}, dotPath = {0};
    ProName name = {0}, nameExt = {0};
    wchar_t dot[] = L".";
    int useVer = (version > 0) ? version : PRO_VALUE_UNUSED;
    int hasOld = (ProDirectoryCurrentGet(oldDir) == PRO_TK_NO_ERROR);
    ProError st = PRO_TK_E_NOT_FOUND;
    int mode;

    wcsncpy_s(name, PRO_NAME_SIZE, symName, _TRUNCATE);
    swprintf(nameExt, PRO_NAME_SIZE, L"%ls.sym", name);
    if (dir == NULL || dir[0] == L'\0') {
        st = ProDrawingDtlsymdefRetrieve((ProMdl)drawing, NULL, name, useVer, PRO_B_TRUE, symdef);
        XhTrace(L"  RETRIEVE(NULL,%s) status=%d", name, st);
        return st;
    }

    wcsncpy_s(fp, PRO_PATH_SIZE, dir, _TRUNCATE);
    wcscpy_s(dotPath, PRO_PATH_SIZE, dot);
    for (mode = 0; mode < 5 && st != PRO_TK_NO_ERROR; mode++) {
        wchar_t *filepath = NULL, *sym = name, *newcwd = NULL;
        if (mode == 0 || mode == 1) {
            filepath = fp;
            sym = (mode == 1) ? nameExt : name;
        } else if (mode == 2) {
            newcwd = fp; filepath = dotPath;
        } else if (mode == 3) {
            wchar_t *slash = wcsrchr(dir, L'\\');
            size_t n;
            if (slash == NULL || slash == dir) continue;
            n = (size_t)(slash - dir);
            wcsncpy_s(parent, PRO_PATH_SIZE, dir, n);
            parent[n] = L'\0';
            newcwd = parent; filepath = slash + 1;
        } else {
            newcwd = fp;
        }
        if (newcwd != NULL && (!hasOld || ProDirectoryChange(newcwd) != PRO_TK_NO_ERROR)) continue;
        st = ProDrawingDtlsymdefRetrieve((ProMdl)drawing, filepath, sym, useVer, PRO_B_TRUE, symdef);
        if (newcwd != NULL) ProDirectoryChange(oldDir);
        XhTrace(L"  RETRIEVE m=%d dir=%s name=%s status=%d", mode, dir, sym, st);
    }
    return st;
}

static ProError TryLoadByFullPath(ProDrawing drawing, const wchar_t *fullPath,
                                  ProDtlsymdef *symdef) {
    ProPath full = {0}, dir = {0};
    ProMdlName name = {0};
    ProMdlExtension ext = {0};
    wchar_t localName[PRO_NAME_SIZE], *slash, *dot;
    int version = 0, st;

    XhTrace(L"TRY FULL PATH: %s", fullPath);
    if (_waccess(fullPath, 0) != 0) {
        XhTrace(L"  FILE MISSING: %s", fullPath);
        return PRO_TK_E_NOT_FOUND;
    }
    wcsncpy_s(full, PRO_PATH_SIZE, fullPath, _TRUNCATE);
    st = ProFileMdlnameParse(full, dir, name, ext, &version);
    if (st == PRO_TK_NO_ERROR && name[0] != L'\0')
        return TryLoadFromDir(drawing, dir, name, version, symdef);

    slash = wcsrchr((wchar_t*)fullPath, L'\\');
    if (slash != NULL) {
        size_t n = (size_t)(slash - fullPath);
        wcsncpy_s(dir, PRO_PATH_SIZE, fullPath, n);
        dir[n] = L'\0';
        wcsncpy_s(localName, PRO_NAME_SIZE, slash + 1, _TRUNCATE);
    } else {
        dir[0] = L'\0';
        wcsncpy_s(localName, PRO_NAME_SIZE, fullPath, _TRUNCATE);
    }
    dot = wcsrchr(localName, L'.');
    if (dot != NULL) *dot = L'\0';
    return TryLoadFromDir(drawing, dir, localName, PRO_VALUE_UNUSED, symdef);
}

static ProError FindInDrawing(ProDrawing drawing, const wchar_t *symName,
                              ProDtlsymdef *symdef) {
    ProDtlsymdef *defs = NULL;
    ProDtlsymdefdata data = NULL;
    ProName nm;
    ProError st;
    int i, count;
    st = ProDrawingDtlsymdefsCollect(drawing, &defs);
    if (st != PRO_TK_NO_ERROR || defs == NULL) return st;
    st = PRO_TK_E_NOT_FOUND;
    if (ProArraySizeGet((ProArray)defs, &count) == PRO_TK_NO_ERROR) {
        for (i = 0; i < count; i++) {
            if (ProDtlsymdefDataGet(&defs[i], &data) != PRO_TK_NO_ERROR) continue;
            if (ProDtlsymdefdataNameGet(data, nm) != PRO_TK_NO_ERROR) continue;
            if (_wcsicmp(nm, symName) == 0) {
                *symdef = defs[i];
                st = PRO_TK_NO_ERROR;
                XhTrace(L"  REUSE symbol already in drawing: %s", nm);
                break;
            }
        }
    }
    ProArrayFree((ProArray*)&defs);
    return st;
}

static void GetDefaultSymbolDir(wchar_t *out, int maxLen) {
    ProPath cfg = {0};
    wchar_t *p;
    size_t n;
    out[0] = L'\0';
    if ((ProConfigoptionGet(L"pro_symbol_dir", cfg) == PRO_TK_NO_ERROR ||
         ProConfigoptionGet(L"pro_symbol_dir", cfg) == PRO_TK_LINE_TOO_LONG) &&
        cfg[0] != L'\0') {
        p = wcschr(cfg, L';');
        if (p != NULL) {
            n = (size_t)(p - cfg);
            wcsncpy_s(out, (size_t)maxLen, cfg, n);
            out[n] = L'\0';
        } else {
            wcsncpy_s(out, (size_t)maxLen, cfg, _TRUNCATE);
        }
        TrimW(out);
    }
    if (out[0] == L'\0') swprintf(out, (size_t)maxLen, L"%s\\%s", gDllDir, SYMBOL_DIR);
}

static ProError RetrieveSymDefAuto(ProDrawing drawing, ProDtlsymdef *symdef) {
    wchar_t dirs[MAX_AUTO_DIRS][PRO_PATH_SIZE];
    ProPath cfg = {0}, *sp = NULL, cwd = {0}, own = {0};
    wchar_t *tok, *next = NULL, sep[2] = L";";
    ProError st = PRO_TK_E_NOT_FOUND, ast;
    int nDirs = 0, count = 0, i;

    ProConfigoptionGet(L"pro_symbol_dir", cfg);
    if (cfg[0] != L'\0') {
        for (tok = wcstok_s(cfg, sep, &next); tok != NULL && nDirs < MAX_AUTO_DIRS;
             tok = wcstok_s(NULL, sep, &next)) {
            TrimW(tok);
            if (tok[0] != L'\0') wcsncpy_s(dirs[nDirs++], PRO_PATH_SIZE, tok, _TRUNCATE);
        }
    }
    ast = ProConfigoptArrayGet(L"search_path", &sp);
    if (ast == PRO_TK_NO_ERROR && sp != NULL &&
        ProArraySizeGet((ProArray)sp, &count) == PRO_TK_NO_ERROR) {
        for (i = 0; i < count && nDirs < MAX_AUTO_DIRS; i++) {
            TrimW(sp[i]);
            if (sp[i][0] != L'\0') wcsncpy_s(dirs[nDirs++], PRO_PATH_SIZE, sp[i], _TRUNCATE);
        }
        ProArrayFree((ProArray*)&sp);
    }
    if (ProDirectoryCurrentGet(cwd) == PRO_TK_NO_ERROR && nDirs < MAX_AUTO_DIRS)
        wcsncpy_s(dirs[nDirs++], PRO_PATH_SIZE, cwd, _TRUNCATE);
    swprintf(own, PRO_PATH_SIZE, L"%s\\%s", gDllDir, SYMBOL_DIR);
    if (nDirs < MAX_AUTO_DIRS) wcsncpy_s(dirs[nDirs++], PRO_PATH_SIZE, own, _TRUNCATE);

    for (i = 0; i < nDirs; i++) {
        st = TryLoadFromDir(drawing, dirs[i], gSymName, PRO_VALUE_UNUSED, symdef);
        if (st == PRO_TK_NO_ERROR) {
            swprintf(gLastUsedPath, PRO_PATH_SIZE, L"%s\\%s.sym", dirs[i], gSymName);
            return st;
        }
    }
    {
        ProName name;
        wcsncpy_s(name, PRO_NAME_SIZE, gSymName, _TRUNCATE);
        st = ProDrawingSystemDtlsymdefRetrieve((ProMdl)drawing, NULL, name,
                                               PRO_VALUE_UNUSED, PRO_B_TRUE, symdef);
        XhTrace(L"AUTO try system symbol dir status=%d", st);
        if (st == PRO_TK_NO_ERROR) {
            wcscpy_s(gLastUsedPath, PRO_PATH_SIZE, L"<Creo system symbol dir>");
            return st;
        }
    }
    st = FindInDrawing(drawing, gSymName, symdef);
    if (st == PRO_TK_NO_ERROR)
        wcscpy_s(gLastUsedPath, PRO_PATH_SIZE, L"<already in drawing>");
    return st;
}

static int PickSymbolViaCreoDialog(wchar_t *out, int maxLen) {
    ProName label;
    ProLine filter;
    ProPath defDir, selected = {0};
    ProError st;
    wcsncpy_s(label, PRO_NAME_SIZE, L"Select Symbol", _TRUNCATE);
    wcsncpy_s(filter, PRO_LINE_SIZE, L"*.sym", _TRUNCATE);
    GetDefaultSymbolDir(defDir, PRO_PATH_SIZE);
    st = ProFileMdlnameOpen(label, filter, NULL, NULL, defDir, NULL, selected);
    XhTrace(L"PICK DIALOG status=%d default=%s selected=%s", st, defDir, selected);
    if (st != PRO_TK_NO_ERROR || selected[0] == L'\0') return 0;
    wcsncpy_s(out, (size_t)maxLen, selected, _TRUNCATE);
    TrimW(out);
    return 1;
}

/* ---------- panel height/scale sync (also used by PlaceOneSymbol) ---------- */

static void PanelRefreshHS(void) {
    if (!gPanelBuilt || gPanelSyncing) return;
    gPanelSyncing = 1;
    if (gHeightScaleLast == 2 && gBaseHeight > 0.0) {
        gHeight = gBaseHeight * gScale;
    } else if (gBaseHeight > 0.0) {
        gScale = (gHeight > 0.0) ? (gHeight / gBaseHeight) : 1.0;
    }
    ProUIInputpanelDoubleSet(DLG_NAME, "HeightInput", gHeight);
    ProUIInputpanelDoubleSet(DLG_NAME, "ScaleInput", gScale);
    gPanelSyncing = 0;
}

/* Show the incremented next number in the panel without triggering input actions. */
static void PanelSetNextNo(void) {
    if (!gPanelBuilt || gPanelSyncing) return;
    gPanelSyncing = 1;
    ProUIInputpanelIntegerSet(DLG_NAME, "NoInput", gNextNo);
    gPanelSyncing = 0;
}

/* ---------- core: place one symbol with auto number ---------- */

static ProError PlaceOneSymbol(ProDrawing drawing, int number) {
    ProDtlsymdef symdef = {0};
    ProDtlsyminstdata data = NULL;
    ProDtlsyminst inst = {0};
    ProDtlattach attach = NULL;
    ProDtlvartext vartext = NULL;
    ProPoint3d pos = {0.0, 0.0, 0.0};
    ProMouseButton button = PRO_NO_BUTTON;
    ProFileName msgFile;
    ProLine numStr, varName;
    double baseH = 0.0, targetH = 0.0;
    ProError st;

    ProStringToWstring(msgFile, MSG_FILE);
    wcsncpy_s(varName, PRO_LINE_SIZE, gVartextName, _TRUNCATE);
    st = ProMessageDisplay(msgFile, "XH_PROMPT");
    if (st != PRO_TK_NO_ERROR) return st;
    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);

    XhTrace(L"WAIT PICK no=%d angle=%.6f height=%.6f scale=%.6f last=%d",
            number, gAngleDeg, gHeight, gScale, gHeightScaleLast);
    st = ProMousePickGet(PRO_ANY_BUTTON, &button, pos);
    if (st != PRO_TK_NO_ERROR) return st;
    XhTrace(L"PICK button=%d pos=%.1f,%.1f", (int)button, pos[0], pos[1]);
    if (gInsertStop || !gPanelBuilt) return PRO_TK_E_FOUND; /* panel closed: abort */
    if (button != PRO_LEFT_BUTTON) return PRO_TK_E_FOUND; /* sentinel: finished */

    ApplySymbolSpec();
    if (gChosenSymPath[0] != L'\0') {
        st = TryLoadByFullPath(drawing, gChosenSymPath, &symdef);
    } else {
        st = RetrieveSymDefAuto(drawing, &symdef);
    }
    if (st != PRO_TK_NO_ERROR) {
        wchar_t chosen[PRO_PATH_SIZE];
        XhTrace(L"SYM RETRIEVE FAIL %d; prompting user", st);
        if (PickSymbolViaCreoDialog(chosen, PRO_PATH_SIZE)) {
            wcsncpy_s(gSymbolSpec, PRO_PATH_SIZE, chosen, _TRUNCATE);
            ApplySymbolSpec();
            SaveIni();
            st = TryLoadByFullPath(drawing, gChosenSymPath, &symdef);
            if (st == PRO_TK_NO_ERROR) wcscpy_s(gLastUsedPath, PRO_PATH_SIZE, gChosenSymPath);
        }
        if (st != PRO_TK_NO_ERROR) {
            ProMessageDisplay(msgFile, "XH_ERR_SYM");
            return st;
        }
    } else {
        wcscpy_s(gLastUsedPath, PRO_PATH_SIZE, gChosenSymPath[0] ? gChosenSymPath : gLastUsedPath);
    }

    swprintf(numStr, PRO_LINE_SIZE, L"%d", number);
    st = ProDtlsyminstdataAlloc((ProMdl)drawing, &data);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstdataDefSet(data, &symdef);
    if (st != PRO_TK_NO_ERROR) goto cleanup;

    /* Base height in drawing/model units, matching Creo's Properties dialog */
    if (ProDtlsyminstdataScaledheightGet(data, &baseH) == PRO_TK_NO_ERROR && baseH > 0.0) {
        gBaseHeight = baseH;
        PanelRefreshHS();
    }
    if (fabs(gAngleDeg) > 0.000001) {
        st = ProDtlsyminstdataAngleSet(data, gAngleDeg);
        if (st != PRO_TK_NO_ERROR) goto cleanup;
    }
    /* Last edited field wins; zero height with default scale = symbol default */
    if (gHeightScaleLast == 2 && gScale > 0.0 && baseH > 0.0) targetH = baseH * gScale;
    else if (gHeight > 0.0) targetH = gHeight;
    else if (gScale > 0.0 && fabs(gScale - 1.0) > 0.000001 && baseH > 0.0) targetH = baseH * gScale;
    if (targetH > 0.0) {
        st = ProDtlsyminstdataScaledheightSet(data, targetH);
        XhTrace(L"SCALED HEIGHT SET %.6f (base=%.6f) status=%d", targetH, baseH, st);
        if (st != PRO_TK_NO_ERROR) goto cleanup;
    }

    st = ProDtlattachAlloc(PRO_DTLATTACHTYPE_FREE, NULL, pos, NULL, &attach);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstdataAttachtypeSet(data, PROSYMDEFATTACHTYPE_FREE);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstdataAttachmentSet(data, attach);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlvartextAlloc(varName, numStr, &vartext);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstdataVartextAdd(data, vartext);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstCreate((ProMdl)drawing, data, &inst);
    if (st != PRO_TK_NO_ERROR) goto cleanup;
    st = ProDtlsyminstShow(&inst);
    XhTrace(L"CREATED no=%d angle=%.2f from=%s show=%d",
            number, gAngleDeg, gLastUsedPath, st);

cleanup:
    if (vartext != NULL) ProDtlvartextFree(vartext);
    if (attach != NULL)  ProDtlattachFree(attach);
    if (data != NULL)    ProDtlsyminstdataFree(data);
    return st;
}

static int XhSerialInsertCore(void) {
    ProMdl mdl = NULL;
    ProMdlType type;
    ProFileName msgFile;
    ProError st;
    int done = 0;

    ProStringToWstring(msgFile, MSG_FILE);
    st = ProMdlCurrentGet(&mdl);
    if (st != PRO_TK_NO_ERROR) return 0;
    st = ProMdlTypeGet(mdl, &type);
    if (st != PRO_TK_NO_ERROR || type != PRO_MDL_DRAWING) {
        ProMessageDisplay(msgFile, "XH_ERR_DWG");
        return 0;
    }
    while (!done && !gInsertStop && gPanelBuilt) {
        if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
        st = PlaceOneSymbol((ProDrawing)mdl, gNextNo);
        if (gInsertStop || !gPanelBuilt) break;
        if (st == PRO_TK_NO_ERROR) {
            gNextNo++;
            SaveIni();
            PanelSetNextNo();
        } else {
            done = 1;
        }
    }
    if (gPanelBuilt) {
        PanelSetNextNo();
        ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    }
    ProWindowRepaint(PRO_VALUE_UNUSED);
    return 0;
}

/* ---------- modeless options panel with inline inputs ---------- */

static void XhGrid(ProUIGridopts *g, int row, int col, int hcells) {
    ProUIGridopts t;
    PRO_UI_GRIDOPTS_DEFAULT(t);
    t.row = row;
    t.column = col;
    t.horz_cells = hcells;
    t.vert_cells = 1;
    t.horz_resize = PRO_B_TRUE;
    t.vert_resize = PRO_B_FALSE;
    *g = t;
}

static ProError PanelLabel(const char *comp, int row, int col) {
    ProUIGridopts g;
    XhGrid(&g, row, col, 1);
    return ProUIDialogLabelAdd(DLG_NAME, (char*)comp, &g);
}

static ProError PanelButton(const char *comp, int row, int col, int hcells,
                            ProUIAction action, int async) {
    ProUIGridopts g;
    ProError st;
    XhGrid(&g, row, col, hcells);
    CHK(ProUIDialogPushbuttonAdd(DLG_NAME, (char*)comp, &g));
    ProUIPushbuttonActivateActionSet(DLG_NAME, (char*)comp, action, NULL);
    if (async) ProUIPushbuttonModaloverrideSet(DLG_NAME, (char*)comp, PROUIMODALOVERRIDE_ASYNC);
    return PRO_TK_NO_ERROR;
}

static ProError PanelDouble(const char *comp, int row, ProUIAction action,
                            double min, double max) {
    ProUIGridopts g;
    ProError st;
    XhGrid(&g, row, 1, 1);
    CHK(ProUIDialogInputpanelAdd(DLG_NAME, (char*)comp, &g));
    ProUIInputpanelInputtypeSet(DLG_NAME, (char*)comp, PROUIINPUTTYPE_DOUBLE);
    ProUIInputpanelDigitsSet(DLG_NAME, (char*)comp, 6);
    ProUIInputpanelColumnsSet(DLG_NAME, (char*)comp, 14);
    ProUIInputpanelMindoubleSet(DLG_NAME, (char*)comp, min);
    ProUIInputpanelMaxdoubleSet(DLG_NAME, (char*)comp, max);
    if (action != NULL) ProUIInputpanelInputActionSet(DLG_NAME, (char*)comp, action, NULL);
    return PRO_TK_NO_ERROR;
}

static void PanelSetText(int isButton, const char *comp, const wchar_t *text) {
    wchar_t buf[PRO_LINE_SIZE * 2];
    wcsncpy_s(buf, PRO_LINE_SIZE * 2, text, _TRUNCATE);
    if (isButton) ProUIPushbuttonTextSet(DLG_NAME, (char*)comp, buf);
    else          ProUILabelTextSet(DLG_NAME, (char*)comp, buf);
}

static void PanelCommitInputs(void) {
    int no = 0;
    double a = 0.0, h = 0.0, s = 0.0;
    if (!gPanelBuilt || gPanelSyncing) return;
    if (ProUIInputpanelIntegerGet(DLG_NAME, "NoInput", &no) == PRO_TK_NO_ERROR &&
        no >= 1 && no <= 999999) gNextNo = no;
    if (ProUIInputpanelDoubleGet(DLG_NAME, "AngleInput", &a) == PRO_TK_NO_ERROR &&
        a >= -360.0 && a <= 360.0) gAngleDeg = a;
    if (ProUIInputpanelDoubleGet(DLG_NAME, "HeightInput", &h) == PRO_TK_NO_ERROR &&
        h >= 0.0 && h <= 10000.0) gHeight = h;
    if (ProUIInputpanelDoubleGet(DLG_NAME, "ScaleInput", &s) == PRO_TK_NO_ERROR &&
        s > 0.0 && s <= 100.0) gScale = s;
}

static void PanelSyncLabels(void) {
    static const struct { const char *comp; const wchar_t *text; } texts[] = {
        { "NoLbl",     L"\u4E0B\u4E2A\u5E8F\u53F7" },
        { "AngleLbl",  L"\u89D2\u5EA6 (\u00B0)" },
        { "HeightLbl", L"\u9AD8\u5EA6" },
        { "ScaleLbl",  L"\u6BD4\u4F8B" },
        { "SymLbl",    L"\u5F53\u524D\u7B26\u53F7" },
        { "PickBtn",   L"\u9009\u62E9\u7B26\u53F7\u2026" },
        { "AutoBtn",   L"\u81EA\u52A8\u67E5\u627E" },
        { "InsertBtn", L"\u63D2\u5165\u5E8F\u53F7" },
        { "KeyDimBtn", L"\u91CD\u70B9\u5C3A\u5BF8 \u2605 \u6807\u8BB0" },
        { "CloseBtn",  L"\u5173\u95ED" },
        { NULL, NULL }
    };
    wchar_t symText[PRO_PATH_SIZE * 2];
    int i;
    if (!gPanelBuilt) return;
    for (i = 0; texts[i].comp != NULL; i++) {
        PanelSetText(i >= 5, texts[i].comp, texts[i].text);
    }
    if (gChosenSymPath[0] != L'\0') swprintf(symText, PRO_PATH_SIZE * 2, L"%s", gChosenSymPath);
    else swprintf(symText, PRO_PATH_SIZE * 2, L"AUTO / %s.sym", gSymName);
    PanelSetText(0, "SymValue", symText);

    gPanelSyncing = 1;
    ProUIInputpanelIntegerSet(DLG_NAME, "NoInput", gNextNo);
    ProUIInputpanelDoubleSet(DLG_NAME, "AngleInput", gAngleDeg);
    ProUIInputpanelDoubleSet(DLG_NAME, "HeightInput", gHeight);
    ProUIInputpanelDoubleSet(DLG_NAME, "ScaleInput", gScale);
    gPanelSyncing = 0;
}

/* last = 1: height edited; last = 2: scale edited */
static void PanelSyncHS(int last) {
    double v;
    if (!gPanelBuilt || gPanelSyncing) return;
    if (last == 1) {
        if (ProUIInputpanelDoubleGet(DLG_NAME, "HeightInput", &v) != PRO_TK_NO_ERROR ||
            v < 0.0 || v > 10000.0) return;
        gHeight = v;
        if (gBaseHeight > 0.0) gScale = (v > 0.0) ? (v / gBaseHeight) : 1.0;
    } else {
        if (ProUIInputpanelDoubleGet(DLG_NAME, "ScaleInput", &v) != PRO_TK_NO_ERROR ||
            v <= 0.0 || v > 100.0) return;
        gScale = v;
        if (gBaseHeight > 0.0) gHeight = gBaseHeight * v;
    }
    gHeightScaleLast = last;
    gPanelSyncing = 1;
    ProUIInputpanelDoubleSet(DLG_NAME, "HeightInput", gHeight);
    ProUIInputpanelDoubleSet(DLG_NAME, "ScaleInput", gScale);
    gPanelSyncing = 0;
    SaveIni();
    XhTrace(L"PANEL HS last=%d height=%.6f scale=%.6f base=%.6f",
            last, gHeight, gScale, gBaseHeight);
}

static void PanelHeightInputAction(char *d, char *c, ProAppData a) { PanelSyncHS(1); }
static void PanelScaleInputAction(char *d, char *c, ProAppData a) { PanelSyncHS(2); }

static void PanelPickSymAction(char *d, char *c, ProAppData a) {
    wchar_t chosen[PRO_PATH_SIZE];
    ProFileName msgFile;
    PanelCommitInputs();
    if (PickSymbolViaCreoDialog(chosen, PRO_PATH_SIZE)) {
        wcsncpy_s(gSymbolSpec, PRO_PATH_SIZE, chosen, _TRUNCATE);
        ApplySymbolSpec();
        SaveIni();
        PanelSyncLabels();
        ProStringToWstring(msgFile, MSG_FILE);
        ProMessageDisplay(msgFile, "XH_SYM_SET");
    }
}

static void PanelAutoSymAction(char *d, char *c, ProAppData a) {
    ProFileName msgFile;
    PanelCommitInputs();
    wcscpy_s(gSymbolSpec, PRO_PATH_SIZE, AUTO_FLAG);
    ApplySymbolSpec();
    SaveIni();
    PanelSyncLabels();
    ProStringToWstring(msgFile, MSG_FILE);
    ProMessageDisplay(msgFile, "XH_SYM_AUTO");
}

static int XhSerialKeyDim(uiCmdCmdId cmd, uiCmdValue *val, void *data);

/* Creo requires re-applying this whenever the active window changes */
static void PanelForegroundAction(char *d, char *c, ProAppData a) {
    ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
}

static void PanelInsertAction(char *d, char *c, ProAppData a) {
    if (gInsertRunning || gKeyDimRunning) return;
    gInsertRunning = 1;
    gInsertStop = 0;
    PanelCommitInputs();
    SaveIni();
    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    XhSerialInsertCore();
    gInsertRunning = 0;
    gInsertStop = 0;
}

static void PanelKeyDimAction(char *d, char *c, ProAppData a) {
    if (gInsertRunning || gKeyDimRunning) return;
    PanelCommitInputs();
    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    XhSerialKeyDim(NULL, NULL, NULL);
}

static void PanelCloseAction(char *d, char *c, ProAppData a) {
    gInsertStop = 1; /* stop the active insertion loop */
    ProMessageClear();
    PanelCommitInputs();
    SaveIni();
    if (gPanelClosing) return;
    gPanelClosing = 1;
    ProUIDialogDestroy(DLG_NAME);
    gPanelBuilt = 0;
    gPanelClosing = 0;
}

/* Values used whenever the options panel is opened. */
static void PanelResetDefaults(void) {
    gNextNo = 1;
    gAngleDeg = 0.0;
    gHeight = DEFAULT_HEIGHT;
    gScale = 1.0;
    gBaseHeight = DEFAULT_HEIGHT;
    gHeightScaleLast = 1;
    SaveIni();
}

static ProError BuildOptionsPanel(void) {
    ProUIGridopts g;
    ProError st;
    if (gPanelBuilt) return PRO_TK_NO_ERROR;
    CHK(ProUIDialogCreate(DLG_NAME, NULL));
    ProUIDialogTitleSet(DLG_NAME, L"\u5E8F\u53F7\u5DE5\u5177\u9009\u9879");
    ProUIDialogWidthSet(DLG_NAME, 420);
    ProUIDialogHeightSet(DLG_NAME, 335);
    ProUIDialogDialogstyleSet(DLG_NAME, PROUIDIALOGSTYLE_MODELESS);
    ProUIDialogStartlocationSet(DLG_NAME, PROUITOP_MIDDLE);
    ProUIDialogForgetPosition(DLG_NAME);
    ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    ProUIDialogActivateActionSet(DLG_NAME, PanelForegroundAction, NULL);

    CHK(PanelLabel("NoLbl", 0, 0));
    XhGrid(&g, 0, 1, 1);
    CHK(ProUIDialogInputpanelAdd(DLG_NAME, "NoInput", &g));
    ProUIInputpanelInputtypeSet(DLG_NAME, "NoInput", PROUIINPUTTYPE_INTEGER);
    ProUIInputpanelMinintegerSet(DLG_NAME, "NoInput", 1);
    ProUIInputpanelMaxintegerSet(DLG_NAME, "NoInput", 999999);
    ProUIInputpanelColumnsSet(DLG_NAME, "NoInput", 14);

    CHK(PanelLabel("AngleLbl", 1, 0));
    CHK(PanelDouble("AngleInput", 1, NULL, -360.0, 360.0));
    CHK(PanelLabel("HeightLbl", 2, 0));
    CHK(PanelDouble("HeightInput", 2, PanelHeightInputAction, 0.0, 10000.0));
    CHK(PanelLabel("ScaleLbl", 3, 0));
    CHK(PanelDouble("ScaleInput", 3, PanelScaleInputAction, 0.001, 100.0));
    CHK(PanelLabel("SymLbl", 4, 0));
    CHK(PanelLabel("SymValue", 4, 1));

    CHK(PanelButton("PickBtn", 5, 0, 1, PanelPickSymAction, 1));
    CHK(PanelButton("AutoBtn", 5, 1, 1, PanelAutoSymAction, 0));
    CHK(PanelButton("InsertBtn", 6, 0, 2, PanelInsertAction, 1));
    CHK(PanelButton("KeyDimBtn", 7, 0, 2, PanelKeyDimAction, 1));
    CHK(PanelButton("CloseBtn", 8, 0, 2, PanelCloseAction, 0));
    ProUIDialogDefaultbuttonSet(DLG_NAME, "InsertBtn");
    ProUIDialogCloseActionSet(DLG_NAME, PanelCloseAction, NULL);

    gPanelBuilt = 1;
    PanelSyncLabels();
    XhTrace(L"PANEL BUILD OK");
    return PRO_TK_NO_ERROR;
}

static int XhSerialPanel(uiCmdCmdId cmd, uiCmdValue *val, void *data) {
    ProError st;
    int dlgStatus = 0;
    int wasBuilt = gPanelBuilt;
    XhTrace(L"CMD PANEL ENTER built=%d", gPanelBuilt);
    if (!wasBuilt) PanelResetDefaults();
    st = BuildOptionsPanel();
    if (st != PRO_TK_NO_ERROR) {
        XhTrace(L"PANEL BUILD FAIL %d", st);
        return 0;
    }
    PanelSyncLabels();
    st = ProUIDialogActivate(DLG_NAME, &dlgStatus);
    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    XhTrace(L"PANEL ACTIVATE status=%d dlgStatus=%d built=%d", st, dlgStatus, gPanelBuilt);
    return 0;
}

/* ---------- session-only search_path augmentation ---------- */

static int IgnoredDir(const wchar_t *name) {
    return name == NULL || name[0] == L'\0' ||
           wcscmp(name, L".") == 0 || wcscmp(name, L"..") == 0 ||
           _wcsicmp(name, L".git") == 0 ||
           _wcsicmp(name, L"$RECYCLE.BIN") == 0 ||
           _wcsicmp(name, L"System Volume Information") == 0;
}

static void ScanSubdirsRec(const wchar_t *parent, int depth, int *count) {
    wchar_t pattern[PRO_PATH_SIZE], child[PRO_PATH_SIZE];
    struct _wfinddata_t fd;
    intptr_t handle;
    if (depth > MAX_SUBDIR_DEPTH || *count >= MAX_ADD_DIRS) return;
    swprintf(pattern, PRO_PATH_SIZE, L"%s\\*", parent);
    handle = _wfindfirst(pattern, &fd);
    if (handle == -1) return;
    do {
        if ((fd.attrib & _A_SUBDIR) == 0 ||
            (fd.attrib & (_A_HIDDEN | _A_SYSTEM | XH_A_REPARSE)) ||
            IgnoredDir(fd.name)) continue;
        swprintf(child, PRO_PATH_SIZE, L"%s\\%s", parent, fd.name);
        NormalizeDir(child);
        if (*count >= MAX_ADD_DIRS) break;
        wcsncpy_s(gSubdirCandidates[(*count)++], PRO_PATH_SIZE, child, _TRUNCATE);
        ScanSubdirsRec(child, depth + 1, count);
    } while (_wfindnext(handle, &fd) == 0);
    _findclose(handle);
}

static int AlreadyInSearch(ProPath *arr, int count, const wchar_t *cand) {
    wchar_t norm[PRO_PATH_SIZE], cur[PRO_PATH_SIZE];
    int i;
    wcsncpy_s(norm, PRO_PATH_SIZE, cand, _TRUNCATE);
    NormalizeDir(norm);
    for (i = 0; i < count; i++) {
        wcsncpy_s(cur, PRO_PATH_SIZE, arr[i], _TRUNCATE);
        NormalizeDir(cur);
        if (cur[0] != L'\0' && _wcsicmp(cur, norm) == 0) return 1;
    }
    return 0;
}

static int XhSerialAddSubdirs(uiCmdCmdId cmd, uiCmdValue *val, void *data) {
    ProPath cwd = {0}, *existing = NULL;
    ProFileName msgFile;
    ProError st;
    int i, nExisting = 0, nCand = 0, added = 0;

    ProStringToWstring(msgFile, MSG_FILE);
    XhTrace(L"CMD ADD SUBDIRS ENTER");
    if (ProDirectoryCurrentGet(cwd) != PRO_TK_NO_ERROR || cwd[0] == L'\0') {
        ProMessageDisplay(msgFile, "XH_ERR_CWD");
        return 0;
    }
    NormalizeDir(cwd);
    st = ProConfigoptArrayGet(L"search_path", &existing);
    if (st == PRO_TK_NO_ERROR && existing != NULL)
        ProArraySizeGet((ProArray)existing, &nExisting);
    ScanSubdirsRec(cwd, 1, &nCand);
    for (i = 0; i < nCand; i++) {
        if (AlreadyInSearch(existing, nExisting, gSubdirCandidates[i])) continue;
        if (ProConfigoptSet(L"search_path", gSubdirCandidates[i]) == PRO_TK_NO_ERROR) {
            added++;
            XhTrace(L"  ADD [%d] %s", added, gSubdirCandidates[i]);
        }
    }
    if (existing != NULL) ProArrayFree((ProArray*)&existing);
    XhTrace(L"  ADD SUBDIRS DONE cwd=%s candidates=%d added=%d", cwd, nCand, added);
    ProMessageDisplay(msgFile, added > 0 ? "XH_SEARCHPATH_OK" : "XH_SEARCHPATH_NONE");
    return 0;
}

/* ---------- key dimension \u2605 mark (dimension prefix toggle) ----------
 * Creo dimension text = prefix + value + suffix; the prefix is a separate
 * field (Properties / Prefix box). Toggling \u2605 in the prefix leaves the
 * model-driven @D value untouched, unlike ProDimensionTextSet.
 */
static int XhKeyDimRun(void) {
    ProMdl mdl = NULL;
    ProMdlType type;
    ProSelection *sels = NULL;
    ProSelectionEnvOption opts[3];
    ProSelectionEnv selEnv = NULL;
    ProDimension dim = {0};
    ProView view = NULL;
    ProFileName msgFile;
    ProLine prefix, newPrefix;
    char *msg;
    ProError st;
    int nSel = 0, nDone = 0, nSkip = 0, nFail = 0;

    ProStringToWstring(msgFile, MSG_FILE);
    gInsertStop = 0;
    st = ProMdlCurrentGet(&mdl);
    if (st != PRO_TK_NO_ERROR) return 0;
    st = ProMdlTypeGet(mdl, &type);
    if (st != PRO_TK_NO_ERROR || type != PRO_MDL_DRAWING) {
        ProMessageDisplay(msgFile, "XH_ERR_DWG");
        return 0;
    }

    opts[0].attribute = PRO_SELECT_DONE_REQUIRED;   opts[0].value = 0;
    opts[1].attribute = PRO_SELECT_BY_MENU_ALLOWED; opts[1].value = 1;
    opts[2].attribute = PRO_SELECT_BY_BOX_ALLOWED;  opts[2].value = 0;
    st = ProSelectionEnvAlloc(opts, 3, &selEnv);
    XhTrace(L"KEYDIM ENV ALLOC status=%d", st);
    if (st != PRO_TK_NO_ERROR) return 0;

    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    ProMessageDisplay(msgFile, "XH_KEYDIM_PROMPT");

    for (;;) {
        int i, k = 0;
        sels = NULL; nSel = 0;
        if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
        st = ProSelect((char*)"dimension", 1, NULL, NULL, selEnv, NULL, &sels, &nSel);
        if (gInsertStop || st != PRO_TK_NO_ERROR || nSel < 1 || sels == NULL) break;
        st = ProSelectionModelitemGet(sels[0], &dim);
        view = NULL;
        ProSelectionViewGet(sels[0], &view);
        sels = NULL; /* Creo static memory: clear pointer only, never free */

        if (st != PRO_TK_NO_ERROR || dim.type != PRO_DIMENSION) {
            nSkip++;
            ProMessageDisplay(msgFile, "XH_KEYDIM_SKIP");
            continue;
        }
        prefix[0] = L'\0';
        st = ProDimensionPrefixGet(&dim, prefix);
        if (st != PRO_TK_NO_ERROR) prefix[0] = L'\0'; /* no prefix = empty */
        if (wcsstr(prefix, KEYDIM_MARK) != NULL) {
            for (i = 0; prefix[i] != L'\0' && k < PRO_LINE_SIZE - 1; i++) {
                if (prefix[i] == KEYDIM_MARK[0]) continue;
                newPrefix[k++] = prefix[i];
            }
            newPrefix[k] = L'\0';
            msg = "XH_KEYDIM_CLEAR";
        } else {
            if (swprintf_s(newPrefix, PRO_LINE_SIZE, L"%s%s",
                           KEYDIM_MARK, prefix) < 0) {
                nFail++;
                ProMessageDisplay(msgFile, "XH_KEYDIM_FAIL");
                continue;
            }
            msg = "XH_KEYDIM_ADD";
        }
        st = ProDimensionPrefixSet(&dim, newPrefix);
        XhTrace(L"KEYDIM id=%d prefix='%s' -> '%s' status=%d",
                dim.id, prefix, newPrefix, (int)st);
        if (st != PRO_TK_NO_ERROR) {
            nFail++;
            ProMessageDisplay(msgFile, "XH_KEYDIM_FAIL");
        } else {
            nDone++;
            ProMessageDisplay(msgFile, msg);
        }
        /* Repaint alone is not enough: regenerate view to rebuild display lists */
        if (view != NULL) ProDrawingViewRegenerate((ProDrawing)mdl, view);
        ProWindowRepaint(PRO_VALUE_UNUSED);
        ProWindowRefresh(PRO_VALUE_UNUSED);
    }

    if (selEnv != NULL) ProSelectionEnvFree(selEnv);
    XhTrace(L"KEYDIM DONE changed=%d skipped=%d failed=%d", nDone, nSkip, nFail);
    ProMessageDisplay(msgFile, nDone > 0 ? "XH_KEYDIM_DONE" : "XH_KEYDIM_CANCEL");
    if (gPanelBuilt) ProUIDialogAboveactivewindowSet(DLG_NAME, PRO_B_TRUE);
    return 0;
}

static int XhSerialKeyDim(uiCmdCmdId cmd, uiCmdValue *val, void *data) {
    if (gInsertRunning || gKeyDimRunning) return 0;
    gKeyDimRunning = 1;
    XhKeyDimRun();
    gKeyDimRunning = 0;
    return 0;
}

/* ---------- Toolkit entry points ---------- */

static uiCmdAccessState AccessAlwaysAvailable(uiCmdAccessMode mode) {
    return ACCESS_AVAILABLE;
}

static ProError RegisterOne(char *cmdName, char *btnName, char *helpName,
                            uiCmdCmdActFn fn, ProFileName msgFile,
                            uiCmdCmdId *cmdId) {
    ProError st = ProCmdActionAdd(cmdName, fn, uiProe2ndImmediate,
                                  AccessAlwaysAvailable, PRO_B_TRUE, PRO_B_TRUE, cmdId);
    XhTrace(L"CMD ADD %s status=%d", cmdName, st);
    if (st != PRO_TK_NO_ERROR) return st;
    st = ProCmdDesignate(*cmdId, btnName, helpName, helpName, msgFile);
    if (st == PRO_TK_MSG_NOT_FOUND)
        st = ProCmdDesignate(*cmdId, BTN_PANEL, "XhSerialPanelBtnHelp",
                             "XhSerialPanelBtnHelp", msgFile);
    XhTrace(L"CMD DESIGNATE %s status=%d", btnName, st);
    st = ProMenubarmenuPushbuttonAdd(MENU_NAME, btnName, btnName, helpName,
                                     NULL, PRO_B_TRUE, *cmdId, msgFile);
    if (st == PRO_TK_MSG_NOT_FOUND)
        st = ProMenubarmenuPushbuttonAdd(MENU_NAME, btnName, BTN_PANEL,
                                         "XhSerialPanelBtnHelp", NULL,
                                         PRO_B_TRUE, *cmdId, msgFile);
    XhTrace(L"MENU ADD %s status=%d", btnName, st);
    return st;
}

int user_initialize(void) {
    uiCmdCmdId cmdId = NULL;
    ProFileName msgFile;
    ProError st, rbnSt;

    XhGetDllDir(gDllDir, PRO_PATH_SIZE);
    gMsgRepaired = 0;
    EnsureAllMessageFiles();
    LoadIni();
    ApplySymbolSpec();
    ProStringToWstring(msgFile, MSG_FILE);
    XhTrace(L"INIT dllDir=%s msgRepaired=%d nextNo=%d angle=%.2f "
            "height=%.6f scale=%.6f spec=%s",
            gDllDir, gMsgRepaired, gNextNo, gAngleDeg, gHeight, gScale, gSymbolSpec);

    RegisterOne(CMD_PANEL, BTN_PANEL, "XhSerialPanelBtnHelp",
                (uiCmdCmdActFn)XhSerialPanel, msgFile, &cmdId);
    st = RegisterOne(CMD_ADD_SUBDIRS, BTN_ADD_SUBDIRS,
                     "XhSerialAddSubdirsBtnHelp",
                     (uiCmdCmdActFn)XhSerialAddSubdirs, msgFile, &cmdId);
    st = RegisterOne(CMD_KEYDIM, BTN_KEYDIM,
                     "XhSerialKeyDimBtnHelp",
                     (uiCmdCmdActFn)XhSerialKeyDim, msgFile, &cmdId);
    XhTrace(L"INIT last status=%d", st);

    rbnSt = ProRibbonDefinitionfileLoad((wchar_t*)RIBBON_FILE);
    if (rbnSt != PRO_TK_NO_ERROR)
        rbnSt = ProRibbonDefinitionfileLoad((wchar_t*)RIBBON_FILE_ALT);
    XhTrace(L"RIBBON LOAD status=%d", rbnSt);

    /* Creo loads message files before user_initialize; never abort on a stale
       message database. Restart Creo once after self-healing to refresh labels. */
    if (st == PRO_TK_MSG_NOT_FOUND || gMsgRepaired)
        XhTrace(L"INIT tolerate MSG_NOT_FOUND (msgRepaired=%d); restart Creo once", gMsgRepaired);
    return PRO_TK_NO_ERROR;
}

void user_terminate(void) {
    SaveIni();
    if (gPanelBuilt && !gPanelClosing) {
        gPanelClosing = 1;
        ProUIDialogDestroy(DLG_NAME);
        gPanelBuilt = 0;
        gPanelClosing = 0;
    }
}
