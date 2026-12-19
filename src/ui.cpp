#include "ui.h"
#include "config.h"
#include "session.h"
#include "compress.h"
#include "capture.h"
#include "resource.h"
#include <gdiplus.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <map>
#include <set>
#include <memory>
#include <algorithm>

using Gdiplus::Graphics;
using Gdiplus::Font;
using Gdiplus::Color;
using Gdiplus::SolidBrush;
using Gdiplus::Pen;
using Gdiplus::RectF;
using Gdiplus::PointF;
using Gdiplus::StringFormat;
using Gdiplus::GraphicsPath;
using Gdiplus::Bitmap;
using Gdiplus::LinearGradientBrush;
using Gdiplus::FontStyleRegular;
using Gdiplus::FontStyleBold;
using Gdiplus::UnitPixel;
using Gdiplus::StringAlignment;
using Gdiplus::StringAlignmentNear;
using Gdiplus::StringAlignmentCenter;
using Gdiplus::StringAlignmentFar;
using Gdiplus::StringFormatFlagsNoWrap;
using Gdiplus::StringFormatFlagsLineLimit;
using Gdiplus::StringTrimmingEllipsisCharacter;
using Gdiplus::StringTrimmingNone;
using Gdiplus::SmoothingModeAntiAlias;
using Gdiplus::TextRenderingHintAntiAliasGridFit;
using Gdiplus::PixelOffsetModeHighQuality;
using Gdiplus::LineCapRound;
using Gdiplus::DashStyleDash;
using Gdiplus::FillModeWinding;

static const float kWinW = 1120.f;
static const float kWinH = 784.f;
static const float kSideW = 224.f;
static const float kPadX = 28.f;
static const float kCX = kSideW + kPadX;      // 252
static const float kCW = kWinW - kCX - kPadX; // 840
static const float kLeftW = 524.f;
static const float kRightW = 300.f;
static const float kRightX = kCX + kLeftW + 16.f;
static const wchar_t* kUiFamily = L"Microsoft YaHei UI";
static const wchar_t* kNumFamily = L"Segoe UI";

static Color Col(uint32_t rgb, BYTE a = 255) {
    return Color(a, (BYTE)((rgb >> 16) & 0xFF), (BYTE)((rgb >> 8) & 0xFF), (BYTE)(rgb & 0xFF));
}
static Color Alpha(Color c, BYTE a) { return Color(a, c.GetR(), c.GetG(), c.GetB()); }

static void AddRoundPath(GraphicsPath& p, float x, float y, float w, float h, float r) {
    if (w <= 0.f || h <= 0.f) return;
    r = std::max(0.f, std::min(r, std::min(w, h) * 0.5f));
    if (r <= 0.01f) { p.AddRectangle(RectF(x, y, w, h)); return; }
    float d = r * 2.f;
    p.AddArc(x, y, d, d, 180.f, 90.f);
    p.AddArc(x + w - d, y, d, d, 270.f, 90.f);
    p.AddArc(x + w - d, y + h - d, d, d, 0.f, 90.f);
    p.AddArc(x, y + h - d, d, d, 90.f, 90.f);
    p.CloseFigure();
}
static void FillRound(Graphics& g, float x, float y, float w, float h, float r, uint32_t rgb, BYTE a = 255) {
    SolidBrush b(Col(rgb, a)); GraphicsPath p; AddRoundPath(p, x, y, w, h, r); g.FillPath(&b, &p);
}
static void FillRoundColor(Graphics& g, float x, float y, float w, float h, float r, const Color& c) {
    SolidBrush b(c); GraphicsPath p; AddRoundPath(p, x, y, w, h, r); g.FillPath(&b, &p);
}
static void StrokeRound(Graphics& g, float x, float y, float w, float h, float r, uint32_t rgb, BYTE a = 255, float width = 1.f, bool dash = false) {
    Pen pen(Col(rgb, a), width); if (dash) pen.SetDashStyle(DashStyleDash);
    GraphicsPath p; AddRoundPath(p, x, y, w, h, r); g.DrawPath(&pen, &p);
}
static void FillRoundGradient(Graphics& g, float x, float y, float w, float h, float r, uint32_t c1, uint32_t c2, BYTE a = 255) {
    LinearGradientBrush lg(PointF(x, y), PointF(x + w, y + h), Alpha(Col(c1), a), Alpha(Col(c2), a));
    GraphicsPath p; AddRoundPath(p, x, y, w, h, r); g.FillPath(&lg, &p);
}
static void FillRectGradient(Graphics& g, float x, float y, float w, float h, uint32_t c1, uint32_t c2) {
    LinearGradientBrush lg(PointF(x, y), PointF(x + w, y + h), Col(c1), Col(c2));
    g.FillRectangle(&lg, x, y, w, h);
}
static void FillCircle(Graphics& g, float cx, float cy, float r, uint32_t rgb, BYTE a = 255) {
    SolidBrush b(Col(rgb, a)); g.FillEllipse(&b, cx - r, cy - r, r * 2.f, r * 2.f);
}
static void DrawCircle(Graphics& g, float cx, float cy, float r, uint32_t rgb, BYTE a = 255, float width = 1.5f) {
    Pen pen(Col(rgb, a), width); g.DrawEllipse(&pen, cx - r, cy - r, r * 2.f, r * 2.f);
}
static void HLine(Graphics& g, float x1, float x2, float y, uint32_t rgb, BYTE a = 255, float width = 1.f) {
    Pen p(Col(rgb, a), width); g.DrawLine(&p, x1, y, x2, y);
}

static void DrawText(Graphics& g, const std::wstring& s, Font* f, const Color& c, float x, float y, float w, float h,
                     StringAlignment al = StringAlignmentNear, bool ellipsis = false, bool wrap = false) {
    if (s.empty() || !f) return;
    SolidBrush br(c);
    StringFormat sf(StringFormat::GenericTypographic());
    sf.SetAlignment(al);
    sf.SetLineAlignment(StringAlignmentNear);
    DWORD flags = sf.GetFormatFlags();
    flags |= StringFormatFlagsLineLimit;
    if (!wrap) flags |= StringFormatFlagsNoWrap;
    sf.SetFormatFlags(flags);
    if (!wrap) {
        sf.SetTrimming(ellipsis ? StringTrimmingEllipsisCharacter : StringTrimmingNone);
    } else {
        sf.SetTrimming(StringTrimmingEllipsisCharacter);
    }
    sf.SetHotkeyPrefix(Gdiplus::HotkeyPrefixNone);
    RectF r(x, y, w, h);
    g.DrawString(s.c_str(), (INT)s.size(), f, r, &sf, &br);
}
static void DrawTextC(Graphics& g, const std::wstring& s, Font* f, const Color& c, float x, float y, float w, float h) {
    DrawText(g, s, f, c, x, y, w, h, StringAlignmentCenter, false, false);
}
static void DrawTextR(Graphics& g, const std::wstring& s, Font* f, const Color& c, float x, float y, float w, float h) {
    DrawText(g, s, f, c, x, y, w, h, StringAlignmentFar, true, false);
}

static bool PtIn(float px, float py, float x, float y, float w, float h) {
    return px >= x && py >= y && px <= x + w && py <= y + h;
}
static std::wstring LowerExt(const std::wstring& p) {
    size_t dot = p.rfind(L'.');
    if (dot == std::wstring::npos) return L"";
    return ToLowerAscii(p.substr(dot));
}
static bool IsVideoFileExt(const std::wstring& p) {
    static const wchar_t* exts[] = { L".mp4", L".mkv", L".mov", L".webm", L".avi", L".m4v", L".flv", L".ts", L".wmv", L".mpg", L".mpeg" };
    std::wstring e = LowerExt(p);
    for (auto x : exts) if (e == x) return true;
    return false;
}
static bool IsRecBusyState(RecState s) {
    return s == RecState::Preparing || s == RecState::Recording || s == RecState::Paused || s == RecState::Finalizing;
}
static bool IsRecTerminal(RecState s) {
    return s == RecState::Completed || s == RecState::Failed || s == RecState::Cancelled;
}
static bool IsCompBusyState(CompressState s) {
    return s == CompressState::Probing || s == CompressState::Running || s == CompressState::Finalizing;
}
static bool IsCompTerminal(CompressState s) {
    return s == CompressState::Completed || s == CompressState::Failed || s == CompressState::Cancelled;
}

static void ShellOpenPath(const std::wstring& path) {
    if (path.empty()) return;
    ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}
static void ShellShowInFolder(const std::wstring& path) {
    if (path.empty()) return;
    if (FileExists(path)) {
        std::wstring args = L"/select,\"" + path + L"\"";
        ShellExecuteW(nullptr, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    } else {
        std::wstring dir = DirNameOf(path);
        if (!dir.empty()) ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

struct UiHit { std::wstring id; float x, y, w, h; };

struct UiApp {
    HINSTANCE hInst = nullptr;
    HWND hwnd = nullptr;
    HICON hIconBig = nullptr;
    HICON hIconSmall = nullptr;
    std::unique_ptr<Bitmap> iconBmp;
    UINT dpi = 96;
    float scale = 1.f;
    int pw = 0, ph = 0;

    Config cfg;
    Recorder rec;
    Compressor comp;
    RecordStatus recSnap;
    CompressStatus compSnap;
    bool recLive = false;
    bool compLive = false;
    bool resultDismissed = false;

    int tab = 0; // 0 record, 1 compress, 2 settings
    std::vector<WindowInfo> windows;
    HWND selectedHwnd = nullptr;
    bool comboOpen = false;
    int comboScroll = 0;
    RectF comboListRect{};
    std::vector<UiHit> hits;
    std::wstring hover;
    bool trackingMouse = false;

    int compPreset = 1;
    std::wstring compInput;

    bool durationEditing = false;
    std::wstring durationEdit;
    int awaitHotkey = 0; // 1 toggle, 2 pause
    bool hotToggleOk = false, hotPauseOk = false;

    std::wstring toast;
    int toastKind = 0; // 0 normal, 1 success, 2 warn, 3 error
    uint64_t toastUntil = 0;
    bool toastVisible = false;

    std::map<std::wstring, std::unique_ptr<Font>> fonts;

    Font* FontOf(float px, bool bold = false, const wchar_t* fam = kUiFamily);
    void ShowToast(const std::wstring& s, int kind = 0, DWORD ms = 2600);
    void AddHit(const std::wstring& id, float x, float y, float w, float h);
    std::wstring HitTest(float x, float y) const;

    bool Init(HINSTANCE hi, int nCmdShow);
    int Run(HINSTANCE hi, int nCmdShow);
    void Cleanup();

    void RefreshWindows();
    WindowInfo* SelectedWindow();
    void SaveCfg();
    void RegisterHotkeys();
    void UnregisterHotkeys();
    void CommitDurationEdit(bool apply);
    void BeginHotkeyCapture(int which);
    void CancelHotkeyCapture();

    void StartRecording();
    void PickRegion();
    void StartCompress();
    void OpenVideoDialog();
    void ChooseOutputDir();
    void OnClick(float x, float y);
    void OnCommand(const std::wstring& id);
    void OnTimer();
    void OnMouseMove(float x, float y);
    void OnKeyDown(UINT vk, bool sys);
    void OnChar(wchar_t ch);
    void OnDrop(HDROP drop);
    void OnClose();
    void Render();
    void PaintTo(HDC target);

    void RenderSidebar(Graphics& g);
    void RenderHeader(Graphics& g);
    void RenderRecordPage(Graphics& g);
    void RenderSourceCard(Graphics& g, float x, float y, float w, float h, bool busy);
    void RenderSettingsCard(Graphics& g, float x, float y, float w, float h, bool busy);
    void RenderRightPanel(Graphics& g, float x, float y, float w, float h);
    void RenderIdleHero(Graphics& g, float x, float y, float w, float h);
    void RenderBusyHero(Graphics& g, float x, float y, float w, float h);
    void RenderResultHero(Graphics& g, float x, float y, float w, float h);
    void RenderSaveBar(Graphics& g, float x, float y, float w, float h, bool busy);
    void RenderComboPopup(Graphics& g);
    void RenderCompressPage(Graphics& g);
    void RenderSettingsPage(Graphics& g);
    void RenderToast(Graphics& g);

    static void DrawNavIcon(Graphics& g, int kind, float cx, float cy, const Color& c);
    static void DrawMediaIcon(Graphics& g, float cx, float cy, uint32_t rgb, BYTE a = 255);
    static void DrawSwitch(Graphics& g, float x, float y, bool on, bool hovered, bool enabled);
    void DrawPillButton(Graphics& g, float x, float y, float w, float h, const std::wstring& text, bool primary, bool hovered, bool enabled = true, float radius = 12.f);
};

static UiApp* g_app = nullptr;

// ===================== UiApp basics =====================
Font* UiApp::FontOf(float px, bool bold, const wchar_t* fam) {
    std::wstring key = WFormat(L"%s|%.2f|%d", fam, px, bold ? 1 : 0);
    auto it = fonts.find(key);
    if (it != fonts.end()) return it->second.get();
    Font* f = nullptr;
    try {
        f = new Font(fam, px, bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    } catch (...) { f = nullptr; }
    if (!f) return nullptr;
    if (f->GetLastStatus() != Gdiplus::Ok) { delete f; return nullptr; }
    fonts[key].reset(f);
    return f;
}
void UiApp::ShowToast(const std::wstring& s, int kind, DWORD ms) {
    toast = s; toastKind = kind; toastUntil = GetTickCount64() + ms; toastVisible = true;
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}
void UiApp::AddHit(const std::wstring& id, float x, float y, float w, float h) {
    hits.push_back(UiHit{ id, x, y, w, h });
}
std::wstring UiApp::HitTest(float x, float y) const {
    for (auto it = hits.rbegin(); it != hits.rend(); ++it) {
        if (PtIn(x, y, it->x, it->y, it->w, it->h)) return it->id;
    }
    return L"";
}
void UiApp::SaveCfg() {
    cfg.outDir = cfg.outDir.empty() ? GetVideosDir() : cfg.outDir;
    if (!SaveConfig(cfg)) ShowToast(L"设置没能保存到磁盘，请检查目录权限", 2);
}

void UiApp::RefreshWindows() {
    windows = EnumerateWindows(GetCurrentProcessId());
    if (selectedHwnd) {
        bool found = false;
        for (auto& w : windows) if (w.hwnd == selectedHwnd) { found = true; break; }
        if (!found) selectedHwnd = nullptr;
    }
    if (!selectedHwnd && !windows.empty()) selectedHwnd = windows[0].hwnd;
}
WindowInfo* UiApp::SelectedWindow() {
    for (auto& w : windows) if (w.hwnd == selectedHwnd) return &w;
    return nullptr;
}
void UiApp::UnregisterHotkeys() {
    if (!hwnd) return;
    UnregisterHotKey(hwnd, 0x5101);
    UnregisterHotKey(hwnd, 0x5102);
    hotToggleOk = hotPauseOk = false;
}
void UiApp::RegisterHotkeys() {
    if (!hwnd) return;
    UnregisterHotkeys();
    if (awaitHotkey) return;
    HotkeySpec ht{};
    if (ParseHotkey(cfg.toggleKey, ht) && ht.valid) {
        hotToggleOk = RegisterHotKey(hwnd, 0x5101, ht.mods | MOD_NOREPEAT, ht.vk) != FALSE;
    }
    HotkeySpec hp{};
    if (ParseHotkey(cfg.pauseKey, hp) && hp.valid) {
        hotPauseOk = RegisterHotKey(hwnd, 0x5102, hp.mods | MOD_NOREPEAT, hp.vk) != FALSE;
    }
    if (!hotToggleOk || !hotPauseOk) {
        std::wstring msg;
        if (!hotToggleOk && !hotPauseOk) msg = L"全局快捷键注册失败，可能被其他程序占用，请到偏好设置里修改";
        else if (!hotToggleOk) msg = L"开始/停止快捷键被占用，请到偏好设置里换一个";
        else msg = L"暂停/继续快捷键被占用，请到偏好设置里换一个";
        ShowToast(msg, 2, 4200);
    }
}
void UiApp::CommitDurationEdit(bool apply) {
    if (!durationEditing) return;
    durationEditing = false;
    if (apply && !durationEdit.empty()) {
        int v = _wtoi(durationEdit.c_str());
        if (v < 0) v = 0;
        if (v > 86400) v = 86400;
        if (v != cfg.durationSec) { cfg.durationSec = v; resultDismissed = true; SaveCfg(); }
    }
    durationEdit.clear();
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}
void UiApp::BeginHotkeyCapture(int which) {
    UnregisterHotkeys();
    awaitHotkey = which;
    toastVisible = false; toastUntil = 0;
    SetFocus(hwnd);
    InvalidateRect(hwnd, nullptr, FALSE);
}
void UiApp::CancelHotkeyCapture() {
    if (!awaitHotkey) return;
    awaitHotkey = 0;
    RegisterHotkeys();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::StartRecording() {
    if (IsRecBusyState(recSnap.state) || rec.IsActive()) return;
    if (IsCompBusyState(compSnap.state)) {
        ShowToast(L"压缩正在进行，请等它完成或取消后再录制，免得电脑太累", 2, 3400);
        return;
    }
    CommitDurationEdit(true);
    comboOpen = false;
    if (cfg.mode == (int)RecMode::Window) {
        RefreshWindows();
        WindowInfo* wi = SelectedWindow();
        if (!wi) { ShowToast(L"没有找到可录制的窗口，请先打开要录制的程序", 3); return; }
        if (wi->minimized) { ShowToast(L"这个窗口目前最小化了，请先把它恢复出来再录制", 2, 3400); return; }
    } else if (cfg.mode == (int)RecMode::Region) {
        if (!cfg.region.valid || cfg.region.w < 2 || cfg.region.h < 2) { ShowToast(L"还没有框选录制区域，请先点“框选区域”", 2); return; }
    }
    std::wstring dir = cfg.outDir.empty() ? GetVideosDir() : cfg.outDir;
    if (!EnsureDirectory(dir) || !IsDirectoryWritable(dir)) {
        ShowToast(L"保存目录不可写，请在左侧“保存到”里换一个文件夹", 3, 3600);
        return;
    }
    cfg.outDir = dir;
    SaveCfg();
    SYSTEMTIME st{}; GetLocalTime(&st);
    const FormatInfo& fi = GetFormatInfo((VideoFormat)cfg.format);
    std::wstring name = L"录屏_" + FormatFileTimeForName(st) + L"." + fi.id;
    std::wstring outPath = JoinPath(dir, name);
    RecordRequest req;
    req.mode = cfg.mode;
    req.hwnd = selectedHwnd;
    req.region = RECT{ cfg.region.x, cfg.region.y, cfg.region.x + cfg.region.w, cfg.region.y + cfg.region.h };
    req.fps = cfg.fps;
    req.durationSec = cfg.durationSec;
    req.sysAudio = cfg.sysAudio;
    req.mic = cfg.mic;
    req.format = cfg.format;
    req.quality = cfg.quality;
    req.outPath = outPath;
    resultDismissed = false;
    if (!rec.Start(req)) {
        ShowToast(L"启动录制失败，请稍后再试", 3);
        return;
    }
    recLive = true;
    recSnap = rec.Snapshot();
    if (recSnap.state == RecState::Idle) recSnap.state = RecState::Preparing;
    tab = 0;
    hover.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::OpenVideoDialog() {
    if (IsCompBusyState(compSnap.state)) return;
    CommitDurationEdit(true);
    std::vector<wchar_t> buf(32768, 0);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"视频文件\0*.mp4;*.mkv;*.mov;*.webm;*.avi;*.m4v;*.flv;*.ts;*.wmv;*.mpg;*.mpeg\0所有文件\0*.*\0\0";
    ofn.lpstrFile = buf.data();
    ofn.nMaxFile = (DWORD)buf.size();
    ofn.lpstrTitle = L"选择要压缩的视频";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_EXPLORER | OFN_NOCHANGEDIR;
    ofn.lpstrDefExt = L"mp4";
    if (!GetOpenFileNameW(&ofn)) return;
    std::wstring path = buf.data();
    if (path.empty() || !FileExists(path)) { ShowToast(L"这个文件好像读不到，请重新选择", 3); return; }
    compInput = path;
    compSnap = CompressStatus{};
    compSnap.state = CompressState::Idle;
    compSnap.input = path;
    compSnap.inBytes = GetFileSizeU64(path);
    hover.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::StartCompress() {
    if (IsCompBusyState(compSnap.state) || comp.IsActive()) return;
    CommitDurationEdit(true);
    if (compInput.empty()) { ShowToast(L"请先选择一个要压缩的视频", 2); return; }
    if (!FileExists(compInput)) { ShowToast(L"找不到输入文件，它可能被移动或删除了", 3); return; }
    if (compPreset < 0) compPreset = 0;
    if (compPreset >= kCompressPresetCount) compPreset = kCompressPresetCount - 1;
    std::wstring dir = DirNameOf(compInput);
    std::wstring out = JoinPath(dir, StemOf(compInput) + L"_压缩.mp4");
    CompressRequest req;
    req.input = compInput;
    req.output = out;
    req.preset = compPreset;
    compSnap = CompressStatus{};
    compSnap.state = CompressState::Probing;
    compSnap.input = compInput;
    compSnap.output = out;
    compSnap.inBytes = GetFileSizeU64(compInput);
    compSnap.message = L"正在分析视频…";
    if (!comp.Start(req)) {
        compSnap.state = CompressState::Idle;
        ShowToast(L"启动压缩失败，请稍后再试", 3);
        return;
    }
    compLive = true;
    hover.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::ChooseOutputDir() {
    CommitDurationEdit(true);
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg));
    if (FAILED(hr) || !dlg) { ShowToast(L"暂时打不开文件夹选择器", 3); return; }
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    dlg->SetTitle(L"选择录屏文件的保存文件夹");
    if (!cfg.outDir.empty()) {
        IShellItem* folder = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(cfg.outDir.c_str(), nullptr, IID_PPV_ARGS(&folder))) && folder) {
            dlg->SetFolder(folder);
            folder->Release();
        }
    }
    if (SUCCEEDED(dlg->Show(hwnd))) {
        IShellItem* res = nullptr;
        if (SUCCEEDED(dlg->GetResult(&res)) && res) {
            PWSTR p = nullptr;
            if (SUCCEEDED(res->GetDisplayName(SIGDN_FILESYSPATH, &p)) && p) {
                cfg.outDir = p;
                CoTaskMemFree(p);
                if (EnsureDirectory(cfg.outDir) && IsDirectoryWritable(cfg.outDir)) {
                    resultDismissed = true;
                    SaveCfg();
                    ShowToast(L"保存位置已经换好啦", 1);
                } else {
                    ShowToast(L"这个文件夹不可写，请换一个", 3);
                }
            }
            res->Release();
        }
    }
    dlg->Release();
    hover.clear();
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::OnTimer() {
    bool dirty = false;
    uint64_t now = GetTickCount64();
    if (recLive) {
        RecordStatus rs = rec.Snapshot();
        if (rs.state != recSnap.state && IsRecTerminal(rs.state)) resultDismissed = false;
        recSnap = rs;
        dirty = true;
        if (IsRecTerminal(rs.state)) {
            recLive = false;
            if (rs.state == RecState::Completed) ShowToast(L"录制完成，视频已经保存好啦", 1, 2800);
        }
    }
    if (compLive) {
        CompressStatus cs = comp.Snapshot();
        compSnap = cs;
        dirty = true;
        if (IsCompTerminal(cs.state)) {
            compLive = false;
            if (cs.state == CompressState::Completed) ShowToast(L"压缩完成，大块头变轻巧啦", 1, 2800);
        }
    }
    bool vis = (toastUntil != 0 && now < toastUntil);
    if (vis != toastVisible) {
        toastVisible = vis;
        if (!vis) toastUntil = 0;
        dirty = true;
    }
    if (dirty) InvalidateRect(hwnd, nullptr, FALSE);
}

void UiApp::OnMouseMove(float x, float y) {
    std::wstring h = HitTest(x, y);
    // While combo is open, only controls inside the popup (or the combo itself) should light up.
    if (comboOpen) {
        if (h.rfind(L"WinItem_", 0) != 0) h = PtIn(x, y, kCX, 420, kLeftW, 300) ? L"" : L"";
    }
    if (h != hover) {
        hover = h;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    if (!trackingMouse) {
        TRACKMOUSEEVENT tme{}; tme.cbSize = sizeof(tme); tme.dwFlags = TME_LEAVE; tme.hwndTrack = hwnd;
        if (TrackMouseEvent(&tme)) trackingMouse = true;
    }
}

void UiApp::OnKeyDown(UINT vk, bool sys) {
    if (awaitHotkey) {
        if (vk == VK_ESCAPE) { CancelHotkeyCapture(); return; }
        if (vk == VK_CONTROL || vk == VK_MENU || vk == VK_SHIFT || vk == VK_LWIN || vk == VK_RWIN) return;
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        bool win = ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) != 0;
        UINT mods = (ctrl ? MOD_CONTROL : 0) | (alt ? MOD_ALT : 0) | (shift ? MOD_SHIFT : 0) | (win ? MOD_WIN : 0);
        bool fn = (vk >= VK_F1 && vk <= VK_F24);
        bool okVk = fn || (vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9') ||
                    vk == VK_SPACE || vk == VK_PAUSE || vk == VK_SNAPSHOT || vk == VK_INSERT ||
                    vk == VK_HOME || vk == VK_END || vk == VK_PRIOR || vk == VK_NEXT;
        if (!okVk) {
            ShowToast(L"这个按键不支持，请用字母、数字、F1–F12 或功能键搭配修饰键", 2, 3200);
            return;
        }
        if (!fn && mods == 0) {
            ShowToast(L"普通按键容易误触，请搭配 Ctrl / Alt / Shift / Win 使用", 2, 3200);
            return;
        }
        std::wstring key = FormatHotkey(mods, vk);
        HotkeySpec test{};
        if (!ParseHotkey(key, test) || !test.valid) {
            ShowToast(L"这个按键组合暂不支持，请换一个试试", 2, 3000);
            return;
        }
        if (awaitHotkey == 1) {
            std::wstring other = CanonicalHotkey(cfg.pauseKey);
            if (key == other) { ShowToast(L"开始/停止和暂停/继续不能是同一个快捷键哦", 2, 3000); return; }
            cfg.toggleKey = key;
        } else {
            std::wstring other = CanonicalHotkey(cfg.toggleKey);
            if (key == other) { ShowToast(L"开始/停止和暂停/继续不能是同一个快捷键哦", 2, 3000); return; }
            cfg.pauseKey = key;
        }
        awaitHotkey = 0;
        SaveCfg();
        RegisterHotkeys();
        ShowToast(L"快捷键已更新为 " + key, 1, 2600);
        return;
    }
    if (durationEditing) {
        if (vk == VK_RETURN) { CommitDurationEdit(true); return; }
        if (vk == VK_ESCAPE) { CommitDurationEdit(false); return; }
        return;
    }
    if (sys) return;
    // Tab focus is not used for keyboard navigation; keep keys harmless.
}

void UiApp::OnChar(wchar_t ch) {
    if (awaitHotkey) return;
    if (!durationEditing) return;
    if (ch >= L'0' && ch <= L'9') {
        if (durationEdit.size() < 6) durationEdit.push_back(ch);
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (ch == 8) {
        if (!durationEdit.empty()) durationEdit.pop_back();
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (ch == 13) {
        CommitDurationEdit(true);
    } else if (ch == 27) {
        CommitDurationEdit(false);
    }
}

void UiApp::OnDrop(HDROP drop) {
    UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
    if (count == 0) return;
    wchar_t buf[32768];
    if (DragQueryFileW(drop, 0, buf, 32768) == 0) return;
    std::wstring path = buf;
    if (IsCompBusyState(compSnap.state)) { ShowToast(L"正在压缩中，等这一条完成后再换视频吧", 2); return; }
    if (!FileExists(path)) { ShowToast(L"只能拖入视频文件，不支持文件夹", 2); return; }
    if (!IsVideoFileExt(path)) { ShowToast(L"这个文件看起来不是视频，请换一个常见视频格式", 2); return; }
    CommitDurationEdit(true);
    comboOpen = false;
    compInput = path;
    compSnap = CompressStatus{};
    compSnap.state = CompressState::Idle;
    compSnap.input = path;
    compSnap.inBytes = GetFileSizeU64(path);
    tab = 1;
    hover.clear();
    if (count > 1) ShowToast(L"一次压一个更稳，已经帮你选好第一个视频", 0, 2800);
    InvalidateRect(hwnd, nullptr, FALSE);
    UpdateWindow(hwnd);
}

void UiApp::OnClose() {
    if (IsRecBusyState(recSnap.state) || rec.IsActive()) {
        if (MessageBoxW(hwnd, L"正在录制中，要停止录制并保存视频后退出吗？", L"大肥鱼录屏", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        rec.RequestStop();
        rec.WaitForFinished();
    }
    if (IsCompBusyState(compSnap.state) || comp.IsActive()) {
        if (MessageBoxW(hwnd, L"视频压缩还在进行，退出会取消本次压缩，确定要退出吗？", L"大肥鱼录屏", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
        comp.Cancel();
        comp.WaitForFinished();
    }
    DestroyWindow(hwnd);
}

void UiApp::OnClick(float x, float y) {
    std::wstring id = HitTest(x, y);
    if (comboOpen) {
        if (id.rfind(L"WinItem_", 0) == 0) {
            int idx = _wtoi(id.substr(8).c_str());
            if (idx >= 0 && idx < (int)windows.size()) {
                selectedHwnd = windows[idx].hwnd;
                resultDismissed = true;
                cfg.mode = (int)RecMode::Window;
                SaveCfg();
            }
            comboOpen = false;
            hover.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
        } else {
            comboOpen = false;
            hover.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return;
    }
    if (durationEditing && id != L"DurationField") CommitDurationEdit(true);
    if (awaitHotkey && id != L"HotkeyToggle" && id != L"HotkeyPause") CancelHotkeyCapture();
    if (id.empty()) return;
    hover.clear();
    OnCommand(id);
    InvalidateRect(hwnd, nullptr, FALSE);
}

static void SetCompInputFromPath(UiApp* app, const std::wstring& path);

void UiApp::OnCommand(const std::wstring& id) {
    if (id == L"NavRecord") { tab = 0; comboOpen = false; return; }
    if (id == L"NavCompress") { tab = 1; comboOpen = false; return; }
    if (id == L"NavSettings") { tab = 2; comboOpen = false; return; }

    // ---------- record page ----------
    if (id == L"WindowCombo") {
        if (IsRecBusyState(recSnap.state)) return;
        RefreshWindows();
        comboOpen = !comboOpen;
        comboScroll = 0;
        return;
    }
    if (id == L"WindowRefresh") {
        if (IsRecBusyState(recSnap.state)) return;
        RefreshWindows();
        ShowToast(L"窗口列表已经刷新好啦", 0, 1900);
        return;
    }
    if (id.rfind(L"WinItem_", 0) == 0) {
        int idx = _wtoi(id.substr(8).c_str());
        if (idx >= 0 && idx < (int)windows.size()) {
            selectedHwnd = windows[idx].hwnd;
            resultDismissed = true;
            cfg.mode = (int)RecMode::Window;
            SaveCfg();
        }
        comboOpen = false;
        return;
    }
    if (id == L"PickRegion") { if (!IsRecBusyState(recSnap.state)) PickRegion(); return; }
    if (id == L"Mode0" || id == L"Mode1" || id == L"Mode2") {
        if (IsRecBusyState(recSnap.state)) return;
        cfg.mode = id == L"Mode0" ? 0 : (id == L"Mode1" ? 1 : 2);
        comboOpen = false;
        resultDismissed = true;
        SaveCfg();
        return;
    }
    if (id.rfind(L"Format_", 0) == 0) {
        if (IsRecBusyState(recSnap.state)) return;
        int i = _wtoi(id.substr(7).c_str());
        if (i >= 0 && i < FormatCount()) { cfg.format = i; resultDismissed = true; SaveCfg(); }
        return;
    }
    if (id.rfind(L"Quality_", 0) == 0) {
        if (IsRecBusyState(recSnap.state)) return;
        int i = _wtoi(id.substr(8).c_str());
        if (i >= 0 && i < 4) { cfg.quality = i; resultDismissed = true; SaveCfg(); }
        return;
    }
    if (id.rfind(L"Fps_", 0) == 0) {
        if (IsRecBusyState(recSnap.state)) return;
        int i = _wtoi(id.substr(4).c_str());
        if (i >= 0 && i < 4) { cfg.fps = kFpsOptions[i]; resultDismissed = true; SaveCfg(); }
        return;
    }
    if (id == L"AudioSys") {
        if (IsRecBusyState(recSnap.state)) return;
        cfg.sysAudio = !cfg.sysAudio; resultDismissed = true; SaveCfg(); return;
    }
    if (id == L"AudioMic") {
        if (IsRecBusyState(recSnap.state)) return;
        cfg.mic = !cfg.mic; resultDismissed = true; SaveCfg(); return;
    }
    if (id == L"DurMinus" || id == L"DurPlus") {
        if (IsRecBusyState(recSnap.state)) return;
        if (id == L"DurPlus") cfg.durationSec = std::min(86400, cfg.durationSec + 5);
        else cfg.durationSec = cfg.durationSec <= 5 ? 0 : cfg.durationSec - 5;
        resultDismissed = true; SaveCfg(); return;
    }
    if (id.rfind(L"DurPreset_", 0) == 0) {
        if (IsRecBusyState(recSnap.state)) return;
        int v = _wtoi(id.substr(10).c_str());
        cfg.durationSec = v < 0 ? 0 : v;
        resultDismissed = true; SaveCfg(); return;
    }
    if (id == L"DurationField") {
        if (IsRecBusyState(recSnap.state)) return;
        durationEditing = true;
        durationEdit.clear();
        SetFocus(hwnd);
        return;
    }
    if (id == L"SaveDirChange") { ChooseOutputDir(); return; }
    if (id == L"SaveDirOpen") {
        if (cfg.outDir.empty()) cfg.outDir = GetVideosDir();
        EnsureDirectory(cfg.outDir);
        ShellOpenPath(cfg.outDir);
        return;
    }
    if (id == L"RecordMain") { StartRecording(); return; }
    if (id == L"PauseBtn") {
        if (recSnap.state == RecState::Recording) rec.SetPaused(true);
        else if (recSnap.state == RecState::Paused) rec.SetPaused(false);
        return;
    }
    if (id == L"StopBtn") { rec.RequestStop(); return; }
    if (id == L"ResultOpenFile") { ShellOpenPath(recSnap.outPath); return; }
    if (id == L"ResultOpenFolder") { ShellShowInFolder(recSnap.outPath); return; }
    if (id == L"ResultRetry") {
        if (rec.IsActive()) return;
        resultDismissed = false;
        StartRecording();
        return;
    }
    if (id == L"ResultDismiss") { resultDismissed = true; return; }

    // ---------- compress page ----------
    if (id == L"CompPickFile") { OpenVideoDialog(); return; }
    if (id.rfind(L"CompPreset_", 0) == 0) {
        if (IsCompBusyState(compSnap.state)) return;
        int i = _wtoi(id.substr(11).c_str());
        if (i >= 0 && i < kCompressPresetCount) compPreset = i;
        return;
    }
    if (id == L"CompStart") { StartCompress(); return; }
    if (id == L"CompCancel") { comp.Cancel(); return; }
    if (id == L"CompOpenFile") { ShellOpenPath(compSnap.output); return; }
    if (id == L"CompOpenFolder") { ShellShowInFolder(compSnap.output); return; }

    // ---------- settings page ----------
    if (id == L"HotkeyToggle") { BeginHotkeyCapture(awaitHotkey == 1 ? 0 : 1); return; }
    if (id == L"HotkeyPause") { BeginHotkeyCapture(awaitHotkey == 2 ? 0 : 2); return; }
    if (id == L"SettingsReset") {
        if (MessageBoxW(hwnd, L"要将所有录制、压缩和快捷键设置恢复为默认值吗？", L"恢复默认设置", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
        std::wstring keepDir = cfg.outDir;
        FillDefaultConfig(cfg);
        if (keepDir.empty()) cfg.outDir = GetVideosDir();
        compPreset = 1;
        resultDismissed = true;
        durationEditing = false;
        awaitHotkey = 0;
        SaveCfg();
        RegisterHotkeys();
        ShowToast(L"已经恢复默认设置", 1);
        return;
    }
    if (id == L"SettingsOpenConfig") {
        std::wstring p = GetSettingsFilePath(true);
        ShellShowInFolder(p);
        return;
    }
}
static void SetCompInputFromPath(UiApp* app, const std::wstring& path) {
    if (!app) return;
    app->compInput = path;
    app->compSnap = CompressStatus{};
    app->compSnap.state = CompressState::Idle;
    app->compSnap.input = path;
    app->compSnap.inBytes = FileExists(path) ? GetFileSizeU64(path) : 0;
}

// ===================== shared visual widgets =====================
void UiApp::DrawNavIcon(Graphics& g, int kind, float cx, float cy, const Color& c) {
    if (kind == 0) {
        Pen pen(c, 2.1f); g.DrawEllipse(&pen, cx - 9.f, cy - 9.f, 18.f, 18.f);
        SolidBrush b(c); g.FillEllipse(&b, cx - 4.2f, cy - 4.2f, 8.4f, 8.4f);
    } else if (kind == 1) {
        Pen pen(c, 2.0f); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
        g.DrawLine(&pen, cx, cy - 10.f, cx, cy - 2.f);
        g.DrawLine(&pen, cx - 5.5f, cy - 6.f, cx, cy - 1.5f);
        g.DrawLine(&pen, cx + 5.5f, cy - 6.f, cx, cy - 1.5f);
        g.DrawLine(&pen, cx, cy + 10.f, cx, cy + 2.f);
        g.DrawLine(&pen, cx - 5.5f, cy + 6.f, cx, cy + 1.5f);
        g.DrawLine(&pen, cx + 5.5f, cy + 6.f, cx, cy + 1.5f);
    } else {
        Pen pen(c, 2.0f); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
        g.DrawLine(&pen, cx - 9.f, cy - 6.f, cx + 9.f, cy - 6.f);
        g.DrawLine(&pen, cx - 9.f, cy, cx + 9.f, cy);
        g.DrawLine(&pen, cx - 9.f, cy + 6.f, cx + 9.f, cy + 6.f);
        SolidBrush b(c);
        g.FillEllipse(&b, cx - 4.5f - 3.2f, cy - 6.f - 3.2f, 6.4f, 6.4f);
        g.FillEllipse(&b, cx + 4.0f - 3.2f, cy - 3.2f, 6.4f, 6.4f);
        g.FillEllipse(&b, cx - 1.5f - 3.2f, cy + 6.f - 3.2f, 6.4f, 6.4f);
    }
}
void UiApp::DrawMediaIcon(Graphics& g, float cx, float cy, uint32_t rgb, BYTE a) {
    Pen pen(Col(rgb, a), 2.2f);
    GraphicsPath p; AddRoundPath(p, cx - 18.f, cy - 13.f, 29.f, 26.f, 6.f); g.DrawPath(&pen, &p);
    SolidBrush b(Col(rgb, a));
    Gdiplus::PointF pts[3] = { PointF(cx - 11.f, cy - 7.f), PointF(cx - 11.f, cy + 7.f), PointF(cx - 1.f, cy) };
    g.FillPolygon(&b, pts, 3);
    // side lens
    Gdiplus::PointF lens[4] = { PointF(cx + 11.f, cy - 3.f), PointF(cx + 18.f, cy - 8.f), PointF(cx + 18.f, cy + 8.f), PointF(cx + 11.f, cy + 3.f) };
    g.FillPolygon(&b, lens, 4);
}
void UiApp::DrawSwitch(Graphics& g, float x, float y, bool on, bool hovered, bool enabled) {
    BYTE a = enabled ? 255 : 120;
    uint32_t track = on ? (hovered ? 0xFF8A78 : 0xFF6F5F) : (hovered ? 0xE8D9D5 : 0xDCCDCB);
    FillRound(g, x, y, 44.f, 24.f, 12.f, track, a);
    float kx = on ? x + 44.f - 19.f : x + 7.f;
    FillCircle(g, kx + 9.f, y + 13.f, 9.f, 0x9A5C50, 38);
    FillCircle(g, kx + 9.f, y + 12.f, 9.f, 0xFFFFFF, a);
}
void UiApp::DrawPillButton(Graphics& g, float x, float y, float w, float h, const std::wstring& text, bool primary, bool hovered, bool enabled, float radius) {
    Font* f = FontOf(14.f, true);
    if (primary) {
        if (!enabled) {
            FillRoundGradient(g, x, y, w, h, radius, 0xFFD9CD, 0xFFCAC0, 190);
            DrawTextC(g, text, f, Col(0xFFFFFF, 230), x, y + (h - 22.f) * 0.5f, w, 22.f);
        } else if (hovered) {
            FillRoundGradient(g, x, y, w, h, radius, 0xFF8B72, 0xFA6463);
            DrawTextC(g, text, f, Col(0xFFFFFF), x, y + (h - 22.f) * 0.5f, w, 22.f);
        } else {
            FillRoundGradient(g, x, y, w, h, radius, 0xFF7A61, 0xF2555E);
            DrawTextC(g, text, f, Col(0xFFFFFF), x, y + (h - 22.f) * 0.5f, w, 22.f);
        }
    } else {
        FillRound(g, x, y, w, h, radius, hovered ? 0xFFFFF5EE : 0xFFFFFF, enabled ? 255 : 140);
        StrokeRound(g, x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, radius, 0xF2D8CA, 255, 1.2f);
        DrawTextC(g, text, f, Col(0x7B6166, enabled ? 255 : 130), x, y + (h - 22.f) * 0.5f, w, 22.f);
    }
}

// ===================== sidebar & header =====================
void UiApp::RenderSidebar(Graphics& g) {
    FillRectGradient(g, 0, 0, kSideW, kWinH, 0xFFFFFF, 0xFFF8F4);
    HLine(g, kSideW - 0.5f, kSideW - 0.5f, 0.f, 0xF4E5DC); // harmless point
    Pen edge(Col(0xF4E5DC), 1.f); g.DrawLine(&edge, kSideW - 0.5f, 0.f, kSideW - 0.5f, kWinH);

    if (iconBmp) {
        g.DrawImage(iconBmp.get(), RectF(22.f, 28.f, 48.f, 48.f));
    } else {
        FillRoundGradient(g, 23.f, 29.f, 46.f, 46.f, 14.f, 0xFF9A7A, 0xF66464);
        FillCircle(g, 40.f, 52.f, 4.f, 0xFFFFFF);
    }
    DrawText(g, L"大肥鱼录屏", FontOf(20.f, true), Col(0x2D2530), 82.f, 32.f, 128.f, 28.f);
    DrawText(g, L"简单录屏，交给大肥鱼", FontOf(11.5f), Col(0x9A8388), 83.f, 60.f, 130.f, 18.f);
    HLine(g, 28.f, 196.f, 108.f, 0xF2E4DB);
    DrawText(g, L"工作台", FontOf(11.5f, true), Col(0xB0959A), 34.f, 128.f, 120.f, 18.f);

    const wchar_t* labels[3] = { L"录制屏幕", L"压缩视频", L"偏好设置" };
    for (int i = 0; i < 3; ++i) {
        float y = 158.f + i * 60.f;
        bool sel = (tab == i);
        std::wstring hid = i == 0 ? L"NavRecord" : (i == 1 ? L"NavCompress" : L"NavSettings");
        bool hov = (hover == hid);
        if (sel) {
            FillRound(g, 14.f, y, 196.f, 50.f, 15.f, 0xFFE9DE);
            FillRound(g, 13.f, y + 16.f, 4.f, 18.f, 2.f, 0xF35B47);
        } else if (hov) {
            FillRound(g, 14.f, y, 196.f, 50.f, 15.f, 0xFFF3EC);
        }
        Color ic = sel ? Col(0xEA543D) : Col(0x8A7378);
        DrawNavIcon(g, i, 44.f, y + 25.f, ic);
        DrawText(g, labels[i], FontOf(14.5f, sel), sel ? Col(0xE24F38) : Col(0x65525B), 68.f, y + 14.f, 132.f, 24.f);
        AddHit(hid, 14.f, y, 196.f, 50.f);
    }

    // Global hotkeys card
    float cy = kWinH - 198.f;
    FillRound(g, 16.f, cy, 192.f, 126.f, 18.f, 0xFFF4EC);
    StrokeRound(g, 16.5f, cy + 0.5f, 191.f, 125.f, 18.f, 0xFFDDCC, 200, 1.f);
    DrawText(g, L"全局快捷键", FontOf(11.5f, true), Col(0x9A7C78), 31.f, cy + 13.f, 150.f, 18.f);
    Font* kf = FontOf(10.5f, true, kNumFamily);
    Font* lf = FontOf(11.5f);
    auto drawKeyRow = [&](float ry, const std::wstring& key, const std::wstring& action) {
        float kw = std::min(118.f, std::max(34.f, key.size() * 6.6f + 18.f));
        FillRound(g, 31.f, ry, kw, 23.f, 7.f, 0xFFFFFF);
        StrokeRound(g, 31.5f, ry + 0.5f, kw - 1.f, 22.f, 7.f, 0xFFD1BD, 230, 1.f);
        DrawTextC(g, key, kf, Col(0xD8523C), 31.f, ry + 4.f, kw, 16.f);
        DrawText(g, action, lf, Col(0x7F686D), 31.f + kw + 8.f, ry + 3.f, 190.f - kw - 8.f, 18.f, StringAlignmentNear, true);
    };
    drawKeyRow(cy + 40.f, cfg.toggleKey, L"开始 / 停止");
    drawKeyRow(cy + 74.f, cfg.pauseKey, L"暂停 / 继续");
    DrawText(g, L"v1.0.1 · 绿色单文件版", FontOf(11.f), Col(0xAA9395), 31.f, kWinH - 46.f, 180.f, 18.f);
}

void UiApp::RenderHeader(Graphics& g) {
    const wchar_t* titles[3] = { L"开始录制", L"压缩视频", L"偏好设置" };
    const wchar_t* subs[3] = {
        L"选择想记录的画面，大肥鱼帮你稳稳保存下来",
        L"保留清晰画面，把大块头视频压成小可爱",
        L"保存位置和全局快捷键，设置会自动记住"
    };
    DrawText(g, titles[tab], FontOf(28.f, true), Col(0x2D2530), kCX, 20.f, 520.f, 40.f);
    DrawText(g, subs[tab], FontOf(13.f), Col(0x938087), kCX, 61.f, 620.f, 20.f);

    std::wstring label = L"就绪"; uint32_t bg = 0xEAF7F1, tx = 0x168A64, dot = 0x26B07F;
    bool pulse = false;
    if (tab == 1) {
        // The top pill describes the page the user is looking at.
        CompressState cs = compSnap.state;
        if (cs == CompressState::Probing || cs == CompressState::Running || cs == CompressState::Finalizing) {
            label = L"压缩中"; bg = 0xE6F7F0; tx = 0x118A78; dot = 0x22AE82; pulse = true;
        } else if (cs == CompressState::Completed) {
            if (compSnap.inBytes > 0 && compSnap.outBytes >= compSnap.inBytes) { label = L"已重编码"; bg = 0xFFF0DB; tx = 0x9A6415; dot = 0xD28B24; }
            else { label = L"压缩完成"; bg = 0xE6F7F0; tx = 0x168C68; dot = 0x22AE82; }
        } else if (cs == CompressState::Failed) { label = L"压缩未完成"; bg = 0xFFE9E8; tx = 0xC44049; dot = 0xDF5A64; }
        else if (cs == CompressState::Cancelled) { label = L"已取消压缩"; bg = 0xF1ECEF; tx = 0x7C6B75; dot = 0x9A8A93; }
    } else {
        RecState s = recSnap.state;
        if (s == RecState::Preparing) { label = L"正在准备"; bg = 0xEAF3FF; tx = 0x2E72C6; dot = 0x3D8BE0; }
        else if (s == RecState::Recording) { label = L"录制中"; bg = 0xFFE7E5; tx = 0xD73E4D; dot = 0xEE4B58; pulse = true; }
        else if (s == RecState::Paused) { label = L"已暂停"; bg = 0xFFF0DB; tx = 0xC47716; dot = 0xF09A2E; }
        else if (s == RecState::Finalizing) { label = L"正在保存"; bg = 0xFFE7E5; tx = 0xD73E4D; dot = 0xEE4B58; pulse = true; }
        else if (s == RecState::Completed) { label = L"录制完成"; bg = 0xE6F7F0; tx = 0x168C68; dot = 0x22AE82; }
        else if (s == RecState::Failed) { label = L"录制未完成"; bg = 0xFFE9E8; tx = 0xC44049; dot = 0xDF5A64; }
        else if (s == RecState::Cancelled) { label = L"已取消"; bg = 0xF1ECEF; tx = 0x7C6B75; dot = 0x9A8A93; }
    }
    float bw = 124.f, bh = 32.f, bx = kCX + kCW - bw, by = 26.f;
    FillRound(g, bx, by, bw, bh, 16.f, bg);
    if (pulse) FillCircle(g, bx + 19.f, by + 16.f, 7.f, dot, 55);
    FillCircle(g, bx + 19.f, by + 16.f, 4.f, dot);
    DrawText(g, label, FontOf(12.5f, true), Col(tx), bx + 31.f, by + 7.f, bw - 40.f, 20.f);
}

// ===================== record page =====================
void UiApp::RenderRecordPage(Graphics& g) {
    bool busy = IsRecBusyState(recSnap.state);
    // Mode segmented control
    float my = 104.f, mh = 44.f;
    FillRound(g, kCX, my, kCW, mh, 16.f, 0xFFFFFF);
    StrokeRound(g, kCX + 0.5f, my + 0.5f, kCW - 1.f, mh - 1.f, 16.f, 0xF3E5DC, 255, 1.1f);
    const wchar_t* modes[3] = { L"窗口录制", L"区域录制", L"全屏录制" };
    float segW = kCW / 3.f;
    for (int i = 0; i < 3; ++i) {
        float sx = kCX + i * segW + 4.f, sy = my + 4.f, sw = segW - 8.f, sh = mh - 8.f;
        std::wstring hid = WFormat(L"Mode%d", i);
        bool sel = (cfg.mode == i);
        bool hov = !busy && hover == hid;
        if (sel) FillRound(g, sx, sy, sw, sh, 13.f, 0xFFE9DF);
        else if (hov) FillRound(g, sx, sy, sw, sh, 13.f, 0xFFF4EE);
        DrawTextC(g, modes[i], FontOf(14.f, sel), sel ? Col(0xE15038) : Col(0x76636A), sx, sy + 7.f, sw, 22.f);
        if (!busy) AddHit(hid, kCX + i * segW, my, segW, mh);
    }
    RenderSourceCard(g, kCX, 166.f, kLeftW, 232.f, busy);
    RenderSettingsCard(g, kCX, 412.f, kLeftW, 286.f, busy);
    RenderRightPanel(g, kRightX, 166.f, kRightW, 550.f);
    RenderSaveBar(g, kCX, 716.f, kLeftW, 48.f, busy);
    if (comboOpen) RenderComboPopup(g);
}

void UiApp::RenderSourceCard(Graphics& g, float x, float y, float w, float h, bool busy) {
    FillRound(g, x, y + 2.f, w, h, 20.f, 0x6E3B2E, 12);
    FillRound(g, x, y, w, h, 20.f, 0xFFFFFF);
    StrokeRound(g, x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
    DrawText(g, L"录制来源", FontOf(13.f, true), Col(0x8B6A72), x + 20.f, y + 15.f, 120.f, 20.f);
    std::wstring corner = cfg.mode == (int)RecMode::Window ? L"可录被遮挡的后台窗口" :
                          (cfg.mode == (int)RecMode::Region ? L"鼠标拖拽框选区域" : L"录制主屏幕的完整画面");
    DrawTextR(g, corner, FontOf(11.5f), Col(0xB39A9B), x + w - 220.f - 20.f, y + 17.f, 220.f, 18.f);

    if (cfg.mode == (int)RecMode::Window) {
        float bx = x + 20.f, by = y + 44.f, bh = 46.f, bw = w - 40.f - 42.f;
        std::wstring cid = L"WindowCombo";
        bool chov = !busy && hover == cid;
        FillRound(g, bx, by, bw, bh, 12.f, comboOpen ? 0xFFFAF7 : (chov ? 0xFFFBF8 : 0xFFFCFA));
        StrokeRound(g, bx + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, 12.f, comboOpen ? 0xFFAF98 : (chov ? 0xFFBDA9 : 0xF0D9D0), 255, comboOpen ? 1.6f : 1.2f);
        WindowInfo* wi = SelectedWindow();
        std::wstring title = wi ? wi->title : (windows.empty() ? L"没有找到可录制的窗口" : L"请选择要录制的窗口");
        DrawText(g, title, FontOf(14.5f, wi != nullptr), wi ? Col(0x382D35) : Col(0xA89398), bx + 16.f, by + 11.f, bw - 48.f, 24.f, StringAlignmentNear, true);
        // chevron
        float cx = bx + bw - 22.f, cy = by + 23.f;
        Pen pen(Col(0x9B7C80), 1.8f); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
        if (comboOpen) { g.DrawLine(&pen, cx - 5.f, cy + 2.5f, cx, cy - 2.5f); g.DrawLine(&pen, cx, cy - 2.5f, cx + 5.f, cy + 2.5f); }
        else { g.DrawLine(&pen, cx - 5.f, cy - 2.5f, cx, cy + 2.5f); g.DrawLine(&pen, cx, cy + 2.5f, cx + 5.f, cy - 2.5f); }
        if (!busy) AddHit(cid, bx, by, bw, bh);

        // refresh button
        float rx = bx + bw + 8.f, rw = 34.f;
        bool rhov = !busy && hover == L"WindowRefresh";
        FillRound(g, rx, by, rw, bh, 12.f, rhov ? 0xFFFFF0E8 : 0xFFFFFF);
        StrokeRound(g, rx + 0.5f, by + 0.5f, rw - 1.f, bh - 1.f, 12.f, rhov ? 0xFFA68F : 0xF0D9D0, 255, rhov ? 1.5f : 1.2f);
        float rcx = rx + rw * 0.5f, rcy = by + bh * 0.5f;
        Pen rp(Col(rhov ? 0xE8543E : 0x9B7C80, busy ? 160 : 255), 1.9f); rp.SetStartCap(LineCapRound); rp.SetEndCap(LineCapRound);
        g.DrawArc(&rp, rcx - 6.f, rcy - 6.f, 12.f, 12.f, 35.f, 280.f);
        g.DrawLine(&rp, rcx + 1.f, rcy - 8.2f, rcx + 5.0f, rcy - 6.4f);
        g.DrawLine(&rp, rcx + 5.0f, rcy - 6.4f, rcx + 5.2f, rcy - 2.2f);
        if (!busy) AddHit(L"WindowRefresh", rx, by, rw, bh);

        std::wstring info; uint32_t infoColor = 0x927D83;
        if (wi) {
            int ww = 0, wh = 0;
            bool ok = GetWindowCaptureSize(wi->hwnd, ww, wh);
            if (wi->minimized) { info = L"窗口已最小化，请先恢复窗口后再开始录制"; infoColor = 0xCC7D1C; }
            else if (ok && ww > 0 && wh > 0) info = WFormat(L"%d × %d  ·  可录被遮挡或后台正常绘制的窗口", ww, wh);
            else info = L"可录被遮挡或后台正常绘制的窗口";
        } else {
            info = windows.empty() ? L"请先打开想录制的程序，再回来刷新列表" : L"从上面的列表里挑一个窗口";
        }
        DrawText(g, info, FontOf(11.8f), Col(infoColor), x + 22.f, y + 102.f, w - 44.f, 20.f, StringAlignmentNear, true);
    } else if (cfg.mode == (int)RecMode::Region) {
        bool valid = cfg.region.valid && cfg.region.w > 1 && cfg.region.h > 1;
        float bx = x + 20.f, by = y + 44.f, bh = 46.f;
        FillRound(g, bx, by, 164.f, bh, 12.f, valid ? 0xFFF7F1 : 0xFFFFF4EF);
        StrokeRound(g, bx + 0.5f, by + 0.5f, 163.f, bh - 1.f, 12.f, valid ? 0xF0D9D0 : 0xFFC3AE, 255, 1.2f);
        // region icon: dashed rectangle with plus
        float icx = bx + 25.f, icy = by + 23.f;
        Pen dp(Col(0xEB5B45), 1.7f); dp.SetDashStyle(DashStyleDash);
        GraphicsPath rp; AddRoundPath(rp, icx - 10.f, icy - 8.f, 20.f, 16.f, 2.f); g.DrawPath(&dp, &rp);
        DrawText(g, valid ? WFormat(L"%d × %d", cfg.region.w, cfg.region.h) : L"尚未框选区域", FontOf(13.5f, valid), valid ? Col(0x3A2D35) : Col(0xB08881), bx + 44.f, by + 12.f, 116.f, 22.f, StringAlignmentNear, true);
        std::wstring pid = L"PickRegion";
        bool phov = !busy && hover == pid;
        float px = bx + 176.f, pw = 156.f;
        FillRoundGradient(g, px, by, pw, bh, 12.f, phov ? 0xFF8B72 : 0xFF7C63, phov ? 0xFA6665 : 0xF45A5C, busy ? 170 : 255);
        DrawTextC(g, valid ? L"重新框选" : L"框选区域", FontOf(13.5f, true), Col(0xFFFFFF), px, by + 12.f, pw, 22.f);
        if (!busy) AddHit(pid, px, by, pw, bh);
        // small screenshot-like guide on right
        float gx = x + w - 128.f, gy = y + 62.f;
        Pen gp(Col(0xF2B2A4), 1.5f);
        float gs = 12.f;
        // four corner brackets
        g.DrawLine(&gp, gx, gy, gx + gs, gy); g.DrawLine(&gp, gx, gy, gx, gy + gs);
        g.DrawLine(&gp, gx + 34.f, gy, gx + 34.f - gs, gy); g.DrawLine(&gp, gx + 34.f, gy, gx + 34.f, gy + gs);
        g.DrawLine(&gp, gx, gy + 26.f, gx + gs, gy + 26.f); g.DrawLine(&gp, gx, gy + 26.f, gx, gy + 26.f - gs);
        g.DrawLine(&gp, gx + 34.f, gy + 26.f, gx + 34.f - gs, gy + 26.f); g.DrawLine(&gp, gx + 34.f, gy + 26.f, gx + 34.f, gy + 26.f - gs);
        FillCircle(g, gx + 17.f, gy + 13.f, 3.f, 0xF58D78, 180);
        DrawTextR(g, L"框选后只录这一小块", FontOf(11.5f), Col(0xA68E90), gx - 72.f, gy + 40.f, 112.f, 18.f);
        std::wstring info = valid ? WFormat(L"区域位置 (%d, %d) · 按物理像素 1:1 捕获；点击主按钮或按 %s 开始", cfg.region.x, cfg.region.y, cfg.toggleKey.c_str())
                                  : L"点击“框选区域”，在桌面上按住鼠标左键拖出要录制的范围";
        DrawText(g, info, FontOf(11.8f), Col(0x927D83), x + 22.f, y + 102.f, w - 44.f, 20.f, StringAlignmentNear, true);
    } else {
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        DrawText(g, WFormat(L"%d × %d", sw, sh), FontOf(18.f, true, kNumFamily), Col(0xE15038), x + 22.f, y + 46.f, 260.f, 28.f);
        DrawText(g, L"主屏幕 · 全屏桌面", FontOf(12.5f, true), Col(0x4D3D44), x + 22.f, y + 76.f, 280.f, 20.f);
        DrawText(g, L"画面完整收录，适合演示、网课和游戏过程", FontOf(11.8f), Col(0x927D83), x + 22.f, y + 102.f, w - 44.f, 20.f);
        // simple monitor illustration right
        float mx = x + w - 134.f, my = y + 46.f;
        Pen mp(Col(0xF2B2A4), 2.f); GraphicsPath mpth; AddRoundPath(mpth, mx, my, 66.f, 40.f, 6.f); g.DrawPath(&mp, &mpth);
        g.DrawLine(&mp, mx + 33.f, my + 40.f, mx + 33.f, my + 50.f);
        g.DrawLine(&mp, mx + 18.f, my + 50.f, mx + 48.f, my + 50.f);
        Pen play(Col(0xF89682), 2.f); Gdiplus::PointF pp[3] = { PointF(mx + 27.f, my + 12.f), PointF(mx + 27.f, my + 28.f), PointF(mx + 42.f, my + 20.f) }; g.DrawPolygon(&play, pp, 3);
    }
}

void UiApp::RenderComboPopup(Graphics& g) {
    float x = kCX + 20.f, y = 166.f + 98.f, w = kLeftW - 40.f - 42.f;
    int n = (int)windows.size();
    const int maxVis = 7;
    int visible = std::min(n, maxVis);
    int maxScroll = std::max(0, n - maxVis);
    if (comboScroll < 0) comboScroll = 0;
    if (comboScroll > maxScroll) comboScroll = maxScroll;
    const float pad = 6.f, rowH = 39.f;
    float listH = n == 0 ? 58.f : pad * 2.f + visible * rowH;
    comboListRect = RectF(x, y, w, listH);
    FillRound(g, x, y + 4.f, w, listH, 15.f, 0x6A3A2C, 22);
    FillRound(g, x, y, w, listH, 15.f, 0xFFFFFF);
    StrokeRound(g, x + 0.5f, y + 0.5f, w - 1.f, listH - 1.f, 15.f, 0xF0D5C8, 255, 1.2f);
    if (n == 0) {
        DrawTextC(g, L"没有找到可录制的窗口", FontOf(12.5f), Col(0xA28D92), x, y + 18.f, w, 22.f);
        return;
    }
    for (int r = 0; r < visible; ++r) {
        int idx = comboScroll + r;
        if (idx < 0 || idx >= n) break;
        const WindowInfo& wi = windows[idx];
        float rx = x + pad, ry = y + pad + r * rowH, rw = w - pad * 2.f - (n > maxVis ? 10.f : 0.f), rh = rowH - 2.f;
        std::wstring hid = WFormat(L"WinItem_%d", idx);
        bool sel = wi.hwnd == selectedHwnd;
        bool hov = hover == hid;
        if (sel) FillRound(g, rx, ry, rw, rh, 9.f, 0xFFE9DE);
        else if (hov) FillRound(g, rx, ry, rw, rh, 9.f, 0xFFF4EE);
        FillCircle(g, rx + 15.f, ry + rh * 0.5f, 3.3f, sel ? 0xF06049 : 0xD9BFBA);
        Color tc = wi.minimized ? Col(0xAA959A) : (sel ? Col(0xC94B36) : Col(0x3C3038));
        DrawText(g, wi.title, FontOf(13.5f, sel), tc, rx + 28.f, ry + 10.f, rw - 28.f - (wi.minimized ? 76.f : 10.f), 21.f, StringAlignmentNear, true);
        if (wi.minimized) DrawTextR(g, L"已最小化", FontOf(11.f), Col(0xCC8220), rx + rw - 74.f, ry + 11.f, 62.f, 18.f);
        AddHit(hid, rx, ry, rw, rowH);
    }
    if (n > maxVis) {
        float tx = x + w - 10.f, ty = y + pad + 2.f, th = visible * rowH - 6.f;
        FillRound(g, tx, ty, 3.5f, th, 1.8f, 0xF5E2D8);
        float thumbH = std::max(22.f, th * visible / (float)n);
        float pos = maxScroll > 0 ? (th - thumbH) * comboScroll / (float)maxScroll : 0.f;
        FillRound(g, tx, ty + pos, 3.5f, thumbH, 1.8f, 0xF1A28F);
    }
}

void UiApp::RenderSaveBar(Graphics& g, float x, float y, float w, float h, bool busy) {
    bool hovChange = !busy && hover == L"SaveDirChange";
    bool hovOpen = !busy && hover == L"SaveDirOpen";
    FillRound(g, x, y + 1.f, w, h, 14.f, 0x6B3B2D, 10);
    FillRound(g, x, y, w, h, 14.f, busy ? 0xFFFCFA : 0xFFFFFF);
    StrokeRound(g, x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, 14.f, 0xF0DFD5, 255, 1.1f);
    // folder icon
    float ix = x + 19.f, iy = y + h * 0.5f;
    Pen fp(Col(busy ? 0xD7C7C4 : 0xEB6C54), 1.7f); fp.SetLineJoin(Gdiplus::LineJoinRound);
    GraphicsPath fld; fld.AddLine(ix - 9.f, iy - 6.5f, ix - 3.f, iy - 6.5f); fld.AddLine(ix - 3.f, iy - 6.5f, ix - 1.f, iy - 4.f);
    fld.AddLine(ix - 1.f, iy - 4.f, ix + 9.f, iy - 4.f); fld.AddLine(ix + 9.f, iy - 4.f, ix + 9.f, iy + 6.5f);
    fld.AddLine(ix + 9.f, iy + 6.5f, ix - 9.f, iy + 6.5f); fld.CloseFigure(); g.DrawPath(&fp, &fld);
    DrawText(g, L"保存到", FontOf(12.f, true), Col(busy ? 0xC8B5B5 : 0x8B6A72), x + 36.f, y + 14.f, 52.f, 20.f);
    DrawText(g, cfg.outDir.empty() ? GetVideosDir() : cfg.outDir, FontOf(12.5f), Col(busy ? 0xC4B3B5 : 0x5E4B53), x + 88.f, y + 14.f, w - 88.f - 118.f, 20.f, StringAlignmentNear, true);
    float bx = x + w - 108.f;
    DrawText(g, L"更改", FontOf(12.5f, true), Col(busy ? 0xCDB9B8 : (hovChange ? 0xD93E2A : 0xE9583F)), bx, y + 14.f, 38.f, 20.f, StringAlignmentCenter, false);
    Pen sep(Col(0xEFDED5), 1.f); g.DrawLine(&sep, bx + 46.f, y + 15.f, bx + 46.f, y + h - 15.f);
    DrawText(g, L"打开", FontOf(12.5f, true), Col(busy ? 0xCDB9B8 : (hovOpen ? 0x62515A : 0x8B747A)), bx + 52.f, y + 14.f, 44.f, 20.f, StringAlignmentCenter, false);
    if (!busy) {
        AddHit(L"SaveDirChange", bx - 6.f, y + 6.f, 50.f, h - 12.f);
        AddHit(L"SaveDirOpen", bx + 48.f, y + 6.f, 52.f, h - 12.f);
    }
}

// ===================== record settings card =====================
void UiApp::RenderSettingsCard(Graphics& g, float x, float y, float w, float h, bool busy) {
    FillRound(g, x, y + 2.f, w, h, 20.f, 0x6E3B2E, 12);
    FillRound(g, x, y, w, h, 20.f, 0xFFFFFF);
    StrokeRound(g, x + 0.5f, y + 0.5f, w - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
    DrawText(g, L"录制设置", FontOf(13.f, true), Col(0x8B6A72), x + 20.f, y + 14.f, 120.f, 20.f);
    DrawTextR(g, busy ? L"录制进行中，暂时锁定设置" : L"修改后自动保存", FontOf(11.5f), Col(busy ? 0xD08A60 : 0xB39A9B), x + w - 240.f, y + 16.f, 220.f, 18.f);

    const FormatInfo& fi = GetFormatInfo((VideoFormat)cfg.format);
    DrawText(g, L"视频格式", FontOf(12.5f, true), Col(0x806970), x + 20.f, y + 41.f, 68.f, 18.f);
    DrawText(g, fi.desc ? fi.desc : L"", FontOf(11.5f), Col(0xA89296), x + 91.f, y + 42.f, w - 111.f, 18.f, StringAlignmentNear, true);
    int fc = FormatCount();
    float gap = 8.f, fw = (w - 40.f - gap * (fc - 1)) / (float)fc;
    for (int i = 0; i < fc; ++i) {
        float bx = x + 20.f + i * (fw + gap), by = y + 61.f, bh = 34.f;
        std::wstring id = WFormat(L"Format_%d", i);
        bool sel = cfg.format == i;
        bool hov = !busy && hover == id;
        if (sel) FillRound(g, bx, by, fw, bh, 10.f, 0xFFE8DD);
        else {
            FillRound(g, bx, by, fw, bh, 10.f, hov ? 0xFFF9F5 : 0xFFFEFD);
            StrokeRound(g, bx + 0.5f, by + 0.5f, fw - 1.f, bh - 1.f, 10.f, hov ? 0xFBC9B4 : 0xF2E3DA, 255, hov ? 1.4f : 1.1f);
        }
        DrawTextC(g, GetFormatInfo((VideoFormat)i).label, FontOf(12.5f, sel), sel ? Col(0xE15138) : Col(0x7B6870, busy ? 165 : 255), bx, by + 8.f, fw, 20.f);
        if (!busy) AddHit(id, bx, by, fw, bh);
    }

    DrawText(g, L"录制画质", FontOf(12.5f, true), Col(0x806970), x + 20.f, y + 103.f, 120.f, 18.f);
    float qw = (w - 40.f - 24.f) / 4.f;
    for (int i = 0; i < 4; ++i) {
        float bx = x + 20.f + i * (qw + 8.f), by = y + 123.f, bh = 34.f;
        std::wstring id = WFormat(L"Quality_%d", i);
        bool sel = cfg.quality == i;
        bool hov = !busy && hover == id;
        if (sel) FillRound(g, bx, by, qw, bh, 10.f, 0xFFE8DD);
        else {
            FillRound(g, bx, by, qw, bh, 10.f, hov ? 0xFFF9F5 : 0xFFFEFD);
            StrokeRound(g, bx + 0.5f, by + 0.5f, qw - 1.f, bh - 1.f, 10.f, hov ? 0xFBC9B4 : 0xF2E3DA, 255, hov ? 1.4f : 1.1f);
        }
        DrawTextC(g, kRecQualityNames[i], FontOf(12.3f, sel), sel ? Col(0xE15138) : Col(0x7B6870, busy ? 165 : 255), bx, by + 8.f, qw, 20.f);
        if (!busy) AddHit(id, bx, by, qw, bh);
    }

    // audio column
    DrawText(g, L"录制声音", FontOf(12.5f, true), Col(0x806970), x + 20.f, y + 170.f, 120.f, 18.f);
    bool hovSys = !busy && hover == L"AudioSys", hovMic = !busy && hover == L"AudioMic";
    DrawSwitch(g, x + 20.f, y + 193.f, cfg.sysAudio, hovSys, !busy);
    DrawText(g, L"系统声音", FontOf(12.5f), Col(0x5B4850, busy ? 175 : 255), x + 74.f, y + 196.f, 110.f, 20.f);
    DrawSwitch(g, x + 20.f, y + 222.f, cfg.mic, hovMic, !busy);
    DrawText(g, L"麦克风", FontOf(12.5f), Col(0x5B4850, busy ? 175 : 255), x + 74.f, y + 225.f, 110.f, 20.f);
    if (!busy) {
        AddHit(L"AudioSys", x + 14.f, y + 185.f, 180.f, 34.f);
        AddHit(L"AudioMic", x + 14.f, y + 214.f, 180.f, 34.f);
    }
    Pen vsep(Col(0xF1E2D9), 1.f); g.DrawLine(&vsep, x + 266.f, y + 172.f, x + 266.f, y + 252.f);

    // duration column
    float dx = x + 294.f;
    DrawText(g, L"录制时长", FontOf(12.5f, true), Col(0x806970), dx, y + 170.f, 130.f, 18.f);
    std::wstring saved = cfg.durationSec == 0 ? L"不限" : WFormat(L"%d 秒", cfg.durationSec);
    DrawTextR(g, saved, FontOf(11.5f), Col(0xB29390), dx + 100.f, y + 171.f, 108.f, 18.f);
    float cy = y + 193.f, ch = 32.f;
    bool hM = !busy && hover == L"DurMinus", hP = !busy && hover == L"DurPlus";
    FillRound(g, dx, cy, 32.f, ch, 10.f, hM ? 0xFFFFEADF : 0xFFF9F5, busy ? 150 : 255);
    StrokeRound(g, dx + 0.5f, cy + 0.5f, 31.f, ch - 1.f, 10.f, hM ? 0xF8BFAA : 0xF2DCCF, 255, 1.1f);
    Pen minusPen(Col(hM ? 0xD94C35 : 0xCB7B68, busy ? 150 : 255), 1.8f); minusPen.SetStartCap(LineCapRound); minusPen.SetEndCap(LineCapRound);
    g.DrawLine(&minusPen, dx + 11.f, cy + 16.f, dx + 21.f, cy + 16.f);
    if (!busy) AddHit(L"DurMinus", dx, cy, 32.f, ch);

    float fx = dx + 38.f, fw2 = 132.f;
    bool fhov = !busy && hover == L"DurationField";
    FillRound(g, fx, cy, fw2, ch, 10.f, durationEditing ? 0xFFFFFBF8 : 0xFFFFFF);
    StrokeRound(g, fx + 0.5f, cy + 0.5f, fw2 - 1.f, ch - 1.f, 10.f, durationEditing ? 0xFF9A82 : (fhov ? 0xFFBFA9 : 0xF0D9D0), 255, durationEditing ? 1.6f : 1.2f);
    if (durationEditing) {
        if (durationEdit.empty()) {
            DrawTextC(g, L"输入秒数", FontOf(11.5f), Col(0xB8A3A5), fx, cy + 8.f, fw2, 18.f);
            if ((GetTickCount64() / 530) % 2 == 0) {
                float cxp = fx + fw2 * 0.5f - 31.f;
                Pen cp(Col(0xEB5B45), 1.5f); g.DrawLine(&cp, cxp, cy + 8.f, cxp, cy + 24.f);
            }
        } else {
            Font* df = FontOf(14.5f, true, kNumFamily);
            DrawTextC(g, durationEdit, df, Col(0x332832), fx, cy + 6.f, fw2, 22.f);
            if ((GetTickCount64() / 530) % 2 == 0) {
                float tw = durationEdit.size() * 8.3f;
                float tx = fx + (fw2 - tw) * 0.5f + tw + 1.5f;
                Pen cp(Col(0xEB5B45), 1.5f); g.DrawLine(&cp, tx, cy + 7.f, tx, cy + 25.f);
            }
        }
    } else {
        DrawTextC(g, cfg.durationSec == 0 ? L"不限" : WFormat(L"%d 秒", cfg.durationSec), FontOf(13.5f, true), Col(cfg.durationSec == 0 ? 0xD25C42 : 0x3A2E36), fx, cy + 7.f, fw2, 20.f);
    }
    if (!busy) AddHit(L"DurationField", fx, cy, fw2, ch);

    float px = dx + 176.f;
    bool hPlus = !busy && hover == L"DurPlus";
    FillRound(g, px, cy, 32.f, ch, 10.f, hPlus ? 0xFFFFEADF : 0xFFF9F5, busy ? 150 : 255);
    StrokeRound(g, px + 0.5f, cy + 0.5f, 31.f, ch - 1.f, 10.f, hPlus ? 0xF8BFAA : 0xF2DCCF, 255, 1.1f);
    Pen plusPen(Col(hPlus ? 0xD94C35 : 0xCB7B68, busy ? 150 : 255), 1.8f); plusPen.SetStartCap(LineCapRound); plusPen.SetEndCap(LineCapRound);
    g.DrawLine(&plusPen, px + 11.f, cy + 16.f, px + 21.f, cy + 16.f);
    g.DrawLine(&plusPen, px + 16.f, cy + 11.f, px + 16.f, cy + 21.f);
    if (!busy) AddHit(L"DurPlus", px, cy, 32.f, ch);

    const int presets[4] = { 0, 15, 30, 60 };
    const wchar_t* plabels[4] = { L"不限", L"15秒", L"30秒", L"1分" };
    float chipW = (214.f - 18.f) / 4.f;
    for (int i = 0; i < 4; ++i) {
        float bx = dx + i * (chipW + 6.f), by = y + 235.f, bh = 26.f;
        std::wstring id = WFormat(L"DurPreset_%d", presets[i]);
        bool sel = cfg.durationSec == presets[i] && !durationEditing;
        bool hov = !busy && hover == id;
        if (sel) FillRound(g, bx, by, chipW, bh, 8.f, 0xFFE8DD);
        else {
            FillRound(g, bx, by, chipW, bh, 8.f, hov ? 0xFFFFF6F0 : 0xFFFFFF, busy ? 150 : 255);
            StrokeRound(g, bx + 0.5f, by + 0.5f, chipW - 1.f, bh - 1.f, 8.f, hov ? 0xFBC9B4 : 0xF2DFD5, 255, 1.f);
        }
        DrawTextC(g, plabels[i], FontOf(11.5f, sel), sel ? Col(0xE15138) : Col(0x8A7378, busy ? 165 : 255), bx, by + 5.f, chipW, 18.f);
        if (!busy) AddHit(id, bx, by, chipW, bh);
    }
}

// ===================== right hero panel =====================
void UiApp::RenderRightPanel(Graphics& g, float x, float y, float w, float h) {
    FillRound(g, x, y + 5.f, w, h, 24.f, 0x6A382A, 26);
    if (IsRecBusyState(recSnap.state)) RenderBusyHero(g, x, y, w, h);
    else if (IsRecTerminal(recSnap.state) && !resultDismissed) RenderResultHero(g, x, y, w, h);
    else RenderIdleHero(g, x, y, w, h);
}

void UiApp::RenderIdleHero(Graphics& g, float x, float y, float w, float h) {
    FillRoundGradient(g, x, y, w, h, 24.f, 0xFF8D6E, 0xFA5D68);
    Gdiplus::GraphicsState saved = g.Save();
    GraphicsPath clip; AddRoundPath(clip, x, y, w, h, 24.f); g.SetClip(&clip, Gdiplus::CombineModeIntersect);
    FillCircle(g, x + w - 24.f, y + 60.f, 52.f, 0xFFFFFF, 20);
    FillCircle(g, x + w - 82.f, y + 28.f, 18.f, 0xFFFFFF, 30);
    FillCircle(g, x + w - 106.f, y + 70.f, 6.f, 0xFFFFFF, 42);
    FillCircle(g, x + 42.f, y + 122.f, 7.f, 0xFFFFFF, 32);
    FillCircle(g, x + w - 12.f, y + 310.f, 42.f, 0xFFFFFF, 15);

    FillRound(g, x + 24.f, y + 24.f, 104.f, 30.f, 15.f, 0xFFFFFF, 46);
    FillCircle(g, x + 41.f, y + 39.f, 3.6f, 0xFFFFFF, 240);
    DrawText(g, L"一切就绪", FontOf(11.5f, true), Col(0xFFFFFF, 245), x + 51.f, y + 31.f, 72.f, 18.f);
    DrawText(g, L"大肥鱼准备好啦", FontOf(23.f, true), Col(0xFFFFFF), x + 24.f, y + 66.f, w - 48.f, 36.f);
    DrawText(g, L"选好对象，按一下就开始记录画面", FontOf(12.5f), Col(0xFFFFFF, 228), x + 24.f, y + 106.f, w - 40.f, 20.f);

    float cx0 = x + 22.f, cy0 = y + 140.f, cw = w - 44.f, ch = 198.f;
    FillRoundColor(g, cx0, cy0, cw, ch, 16.f, Col(0xFFFFFF, 38));
    StrokeRound(g, cx0 + 0.5f, cy0 + 0.5f, cw - 1.f, ch - 1.f, 16.f, 0xFFFFFF, 62, 1.f);

    // Describe target
    std::wstring title, sub; bool valid = true; bool warn = false;
    if (cfg.mode == (int)RecMode::Window) {
        WindowInfo* wi = SelectedWindow();
        if (!wi) { valid = false; title = L"还没有选择窗口"; sub = L"点击上方下拉框选择要录制的窗口"; }
        else {
            title = wi->title;
            if (wi->minimized) { warn = true; sub = L"窗口已最小化 · 请先恢复窗口"; }
            else {
                int ww = 0, wh = 0;
                if (GetWindowCaptureSize(wi->hwnd, ww, wh) && ww > 0 && wh > 0) sub = WFormat(L"%d × %d  ·  支持被遮挡的后台录制", ww, wh);
                else sub = L"支持被遮挡的后台录制";
            }
        }
    } else if (cfg.mode == (int)RecMode::Region) {
        if (cfg.region.valid && cfg.region.w > 1 && cfg.region.h > 1) {
            title = WFormat(L"%d × %d 屏幕区域", cfg.region.w, cfg.region.h);
            sub = WFormat(L"位置 (%d, %d)  ·  按物理像素捕获", cfg.region.x, cfg.region.y);
        } else { valid = false; title = L"还没有框选区域"; sub = L"点击左侧“框选区域”开始"; }
    } else {
        title = L"全屏桌面";
        sub = WFormat(L"%d × %d  ·  录制主屏幕", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
    }
    DrawText(g, L"当前录制对象", FontOf(11.5f), Col(0xFFFFFF, 202), cx0 + 16.f, cy0 + 13.f, cw - 32.f, 18.f);
    DrawText(g, title, FontOf(15.5f, true), Col(0xFFFFFF, valid ? 255 : 214), cx0 + 16.f, cy0 + 33.f, cw - 32.f, 44.f, StringAlignmentNear, true, true);
    DrawText(g, sub, FontOf(11.5f), Col(warn ? 0xFFF8D0 : 0xFFFFFF, warn ? 255 : 220), cx0 + 16.f, cy0 + 79.f, cw - 32.f, 18.f, StringAlignmentNear, true);
    HLine(g, cx0 + 16.f, cx0 + cw - 16.f, cy0 + 104.f, 0xFFFFFF, 48, 1.f);

    static const wchar_t* shortQual[4] = { L"原画", L"高清", L"标准", L"小体积" };
    const FormatInfo& fi = GetFormatInfo((VideoFormat)cfg.format);
    std::wstring spec = std::wstring(fi.label) + L"  ·  " + shortQual[std::max(0, std::min(3, cfg.quality))] + WFormat(L"  ·  %d FPS", cfg.fps);
    std::wstring audio;
    if (cfg.sysAudio && cfg.mic) audio = L"系统声音 + 麦克风";
    else if (cfg.sysAudio) audio = L"仅系统声音";
    else if (cfg.mic) audio = L"仅麦克风";
    else audio = L"静音 · 不录声音";
    DrawText(g, L"视频规格", FontOf(11.5f), Col(0xFFFFFF, 195), cx0 + 16.f, cy0 + 114.f, 72.f, 18.f);
    DrawText(g, spec, FontOf(11.8f, true), Col(0xFFFFFF, 242), cx0 + 88.f, cy0 + 114.f, cw - 104.f, 18.f, StringAlignmentNear, true);
    DrawText(g, L"录制声音", FontOf(11.5f), Col(0xFFFFFF, 195), cx0 + 16.f, cy0 + 140.f, 72.f, 18.f);
    DrawText(g, audio, FontOf(11.8f, true), Col(0xFFFFFF, 242), cx0 + 88.f, cy0 + 140.f, cw - 104.f, 18.f, StringAlignmentNear, true);
    // duration recap
    DrawText(g, L"录制时长", FontOf(11.5f), Col(0xFFFFFF, 195), cx0 + 16.f, cy0 + 164.f, 72.f, 18.f);
    DrawText(g, cfg.durationSec > 0 ? WFormat(L"%d 秒后自动停止", cfg.durationSec) : std::wstring(L"不限时 · 手动停止"), FontOf(11.8f, true), Col(0xFFFFFF, 242), cx0 + 88.f, cy0 + 164.f, cw - 104.f, 18.f, StringAlignmentNear, true);

    std::wstring tip = cfg.mode == (int)RecMode::Window ? L"切换窗口也不怕，被遮挡也能继续录" :
                       (cfg.mode == (int)RecMode::Region ? L"框选范围会按原始像素大小稳定录制" : L"完整记录主屏幕，适合演示和教学");
    DrawTextC(g, tip, FontOf(12.f), Col(0xFFFFFF, 228), x + 12.f, y + 352.f, w - 24.f, 20.f);

    bool hov = hover == L"RecordMain";
    FillRound(g, x + 22.f, y + 439.f, w - 44.f, 58.f, 17.f, 0x7A2A1A, 32);
    FillRound(g, x + 22.f, y + 434.f, w - 44.f, 58.f, 17.f, hov ? 0xFFF9F5 : 0xFFFFFF);
    FillCircle(g, x + 112.f, y + 463.f, 5.5f, hov ? 0xE8493B : 0xF05643);
    DrawText(g, L"开始录制", FontOf(17.f, true), Col(0xE5523D), x + 124.f, y + 450.f, 110.f, 26.f);
    AddHit(L"RecordMain", x + 22.f, y + 434.f, w - 44.f, 58.f);

    std::wstring foot = cfg.durationSec > 0 ? WFormat(L"将在 %s 后自动停止  ·  按 %s 开始/停止", FormatClock((uint64_t)cfg.durationSec * 1000ull).c_str(), cfg.toggleKey.c_str())
                                             : WFormat(L"不限时长  ·  按 %s 开始或停止", cfg.toggleKey.c_str());
    DrawTextC(g, foot, FontOf(11.5f), Col(0xFFFFFF, 224), x + 8.f, y + h - 35.f, w - 16.f, 18.f);
    g.Restore(saved);
}

void UiApp::RenderBusyHero(Graphics& g, float x, float y, float w, float h) {
    RecState s = recSnap.state;
    bool paused = s == RecState::Paused;
    if (paused) FillRoundGradient(g, x, y, w, h, 24.f, 0xF7A65A, 0xEC7A3F);
    else FillRoundGradient(g, x, y, w, h, 24.f, 0xFF786C, 0xEE4764);
    Gdiplus::GraphicsState saved = g.Save();
    GraphicsPath clip; AddRoundPath(clip, x, y, w, h, 24.f); g.SetClip(&clip, Gdiplus::CombineModeIntersect);
    FillCircle(g, x + w - 26.f, y + 56.f, 48.f, 0xFFFFFF, 20);
    FillCircle(g, x + w - 78.f, y + 28.f, 15.f, 0xFFFFFF, 28);
    FillCircle(g, x + 38.f, y + 120.f, 6.f, 0xFFFFFF, 28);
    FillCircle(g, x + w - 8.f, y + 318.f, 40.f, 0xFFFFFF, 14);
    uint64_t now = GetTickCount64();

    // top status pill
    FillRound(g, x + 24.f, y + 24.f, 112.f, 30.f, 15.f, 0xFFFFFF, 46);
    float dcx = x + 41.f, dcy = y + 39.f;
    if (s == RecState::Recording || s == RecState::Finalizing) {
        float ph = (float)((now / 40ull) % 25ull) / 25.f;
        FillCircle(g, dcx, dcy, 4.f + 4.5f * ph, 0xFFFFFF, (BYTE)(115.f * (1.f - ph)));
        FillCircle(g, dcx, dcy, 4.f, 0xFFFFFF, 250);
    } else if (paused) {
        FillRound(g, dcx - 4.f, dcy - 4.f, 3.f, 8.f, 1.f, 0xFFFFFF, 245);
        FillRound(g, dcx + 1.f, dcy - 4.f, 3.f, 8.f, 1.f, 0xFFFFFF, 245);
    } else {
        FillCircle(g, dcx, dcy, 4.f, 0xFFFFFF, 240);
    }
    const wchar_t* pillText = s == RecState::Preparing ? L"准备录制" : (s == RecState::Recording ? L"正在录制" : (s == RecState::Paused ? L"已暂停" : L"正在保存"));
    DrawText(g, pillText, FontOf(11.8f, true), Col(0xFFFFFF, 248), x + 52.f, y + 31.f, 78.f, 18.f);

    const wchar_t* title = s == RecState::Preparing ? L"大肥鱼正在热身…" : (s == RecState::Recording ? L"大肥鱼正在认真记录" : (s == RecState::Paused ? L"休息一下，画面已暂停" : L"正在收尾保存…"));
    DrawTextC(g, title, FontOf(19.5f, true), Col(0xFFFFFF), x + 14.f, y + 67.f, w - 28.f, 30.f);

    uint64_t elapsedMs = (uint64_t)llround(std::max(0.0, recSnap.elapsedSec) * 1000.0);
    uint64_t totalMs = (uint64_t)llround(std::max(0.0, recSnap.totalSec) * 1000.0);
    Font* tf = FontOf(elapsedMs >= 3600000ull ? 46.f : 56.f, true, kNumFamily);
    DrawTextC(g, FormatClock(elapsedMs), tf, Col(0xFFFFFF), x + 10.f, y + 112.f, w - 20.f, 72.f);
    int fw = recSnap.fps > 0 ? recSnap.fps : cfg.fps;
    std::wstring dims;
    if (recSnap.width > 0 && recSnap.height > 0) dims = WFormat(L"%d × %d  ·  %d FPS", recSnap.width, recSnap.height, fw);
    else dims = WFormat(L"%d FPS  ·  正在等待第一帧画面", fw);
    DrawTextC(g, dims, FontOf(12.f), Col(0xFFFFFF, 232), x + 12.f, y + 191.f, w - 24.f, 19.f);

    // progress track
    float tx = x + 24.f, ty = y + 230.f, tw = w - 48.f, th = 8.f;
    FillRound(g, tx, ty, tw, th, 4.f, 0xFFFFFF, 68);
    if (totalMs > 0) {
        double p = std::min(1.0, std::max(0.0, recSnap.elapsedSec / std::max(0.001, recSnap.totalSec)));
        if (p > 0.0) FillRound(g, tx, ty, std::max(8.f, (float)(tw * p)), th, 4.f, 0xFFFFFF, 245);
        uint64_t remMs = totalMs > elapsedMs ? totalMs - elapsedMs : 0;
        DrawText(g, L"已录制 " + FormatClock(elapsedMs), FontOf(11.5f), Col(0xFFFFFF, 228), tx, y + 247.f, 122.f, 18.f);
        DrawTextR(g, L"剩余 " + FormatClock(remMs), FontOf(11.5f), Col(0xFFFFFF, 228), tx + tw - 122.f, y + 247.f, 122.f, 18.f);
    } else {
        const float pw = 58.f;
        float pos = (float)((now % 1700ull)) / 1700.f;
        FillRound(g, tx + pos * (tw - pw), ty, pw, th, 4.f, 0xFFFFFF, 230);
        DrawTextC(g, L"不限时长  ·  按 " + cfg.toggleKey + L" 停止并保存", FontOf(11.5f), Col(0xFFFFFF, 228), tx, y + 247.f, tw, 18.f);
    }

    // info card
    float cx0 = x + 22.f, cy0 = y + 276.f, cw = w - 44.f, ch = 94.f;
    FillRoundColor(g, cx0, cy0, cw, ch, 15.f, Col(0xFFFFFF, 36));
    StrokeRound(g, cx0 + 0.5f, cy0 + 0.5f, cw - 1.f, ch - 1.f, 15.f, 0xFFFFFF, 58, 1.f);
    std::wstring msg;
    if (paused) msg = L"已暂停录制，休息一下再继续";
    else if (!recSnap.message.empty()) msg = recSnap.message;
    else msg = s == RecState::Preparing ? L"正在准备录制环境…" : (s == RecState::Finalizing ? L"正在保存视频，马上就好…" : L"正在录制画面…");
    if (s == RecState::Recording && msg.empty()) msg = L"正在录制画面…";
    DrawText(g, msg, FontOf(12.3f, true), Col(0xFFFFFF, 246), cx0 + 14.f, cy0 + 12.f, cw - 28.f, 20.f, StringAlignmentNear, true);
    std::wstring fn = recSnap.outPath.empty() ? std::wstring(L"正在准备输出文件…") : FileNameOf(recSnap.outPath);
    DrawText(g, fn, FontOf(11.5f), Col(0xFFFFFF, 222), cx0 + 14.f, cy0 + 35.f, cw - 28.f, 18.f, StringAlignmentNear, true);
    std::wstring stats;
    if (s == RecState::Preparing) stats = WFormat(L"%d FPS  ·  等待第一帧", fw);
    else if (s == RecState::Finalizing) stats = WFormat(L"%llu 帧已写入  ·  正在封装文件", (unsigned long long)recSnap.frames);
    else stats = WFormat(L"%llu 帧  ·  %s", (unsigned long long)recSnap.frames, FormatBytes(recSnap.fileBytes).c_str());
    DrawText(g, stats, FontOf(11.3f), Col(0xFFFFFF, 218), cx0 + 14.f, cy0 + 60.f, cw - 28.f, 18.f, StringAlignmentNear, true);

    std::wstring tip = paused ? L"暂停期间不计时，继续后无缝接着录" : (recSnap.totalSec > 0.001 ? L"到达设定时长会自动停止并保存" : L"随时按下停止，已录内容都会完整保存");
    DrawTextC(g, tip, FontOf(12.f), Col(0xFFFFFF, 224), x + 10.f, y + 387.f, w - 20.f, 19.f);

    // buttons
    bool canPause = s == RecState::Recording || s == RecState::Paused;
    bool canStop = s == RecState::Preparing || s == RecState::Recording || s == RecState::Paused;
    float pbx = x + 22.f, sbx = x + 156.f, by = y + 434.f, bw = 122.f, bh = 52.f;
    bool hovP = paused ? (hover == L"PauseBtn" && canPause) : false; // styling handled explicitly
    bool pHover = canPause && hover == L"PauseBtn";
    if (paused) {
        FillRound(g, pbx, by, bw, bh, 14.f, pHover ? 0xFFF9EE : 0xFFFFFF);
        DrawTextC(g, L"继续录制", FontOf(14.5f, true), Col(0xD57426), pbx, by + 15.f, bw, 22.f);
    } else {
        FillRound(g, pbx, by, bw, bh, 14.f, 0xFFFFFF, !canPause ? 26 : (pHover ? 78 : 46));
        StrokeRound(g, pbx + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, 14.f, 0xFFFFFF, !canPause ? 45 : (pHover ? 185 : 120), 1.2f);
        DrawTextC(g, L"暂停录制", FontOf(14.f, true), Col(0xFFFFFF, canPause ? 250 : 135), pbx, by + 15.f, bw, 22.f);
    }
    if (canPause) AddHit(L"PauseBtn", pbx, by, bw, bh);
    bool sHover = canStop && hover == L"StopBtn";
    if (canStop) FillRound(g, sbx, by, bw, bh, 14.f, sHover ? 0xFFF1E8 : 0xFFFFFF);
    else FillRound(g, sbx, by, bw, bh, 14.f, 0xFFFFFF, 50);
    DrawTextC(g, L"停止并保存", FontOf(14.5f, true), Col(paused ? 0xD26A26 : 0xDB4550, canStop ? 255 : 150), sbx, by + 15.f, bw, 22.f);
    if (canStop) AddHit(L"StopBtn", sbx, by, bw, bh);

    DrawTextC(g, cfg.toggleKey + L" 停止保存  ·  " + cfg.pauseKey + L" 暂停或继续", FontOf(11.5f), Col(0xFFFFFF, 225), x + 8.f, y + h - 35.f, w - 16.f, 18.f);
    g.Restore(saved);
}

void UiApp::RenderResultHero(Graphics& g, float x, float y, float w, float h) {
    RecState s = recSnap.state;
    bool ok = s == RecState::Completed;
    bool failed = s == RecState::Failed;
    if (ok) FillRoundGradient(g, x, y, w, h, 24.f, 0x33BE9A, 0x178D85);
    else if (failed) FillRoundGradient(g, x, y, w, h, 24.f, 0xD7726D, 0xB94D69);
    else FillRoundGradient(g, x, y, w, h, 24.f, 0x9A8D99, 0x796C82);
    Gdiplus::GraphicsState saved = g.Save();
    GraphicsPath clip; AddRoundPath(clip, x, y, w, h, 24.f); g.SetClip(&clip, Gdiplus::CombineModeIntersect);
    FillCircle(g, x + w - 26.f, y + 56.f, 50.f, 0xFFFFFF, 20);
    FillCircle(g, x + w - 80.f, y + 28.f, 16.f, 0xFFFFFF, 28);
    FillCircle(g, x + 38.f, y + 122.f, 6.f, 0xFFFFFF, 30);
    FillCircle(g, x + w - 10.f, y + 320.f, 42.f, 0xFFFFFF, 14);

    // pill + vector glyph
    float pillW = ok ? 112.f : (failed ? 126.f : 112.f);
    FillRound(g, x + 24.f, y + 24.f, pillW, 30.f, 15.f, 0xFFFFFF, 44);
    Pen gp(Col(0xFFFFFF, 246), 2.0f); gp.SetStartCap(LineCapRound); gp.SetEndCap(LineCapRound);
    float gx = x + 41.f, gy = y + 39.f;
    if (ok) {
        g.DrawLine(&gp, gx - 5.f, gy, gx - 1.f, gy + 4.f);
        g.DrawLine(&gp, gx - 1.f, gy + 4.f, gx + 6.f, gy - 4.f);
    } else if (failed) {
        g.DrawLine(&gp, gx - 4.f, gy - 4.f, gx + 4.f, gy + 4.f);
        g.DrawLine(&gp, gx + 4.f, gy - 4.f, gx - 4.f, gy + 4.f);
    } else {
        g.DrawLine(&gp, gx - 5.f, gy, gx + 5.f, gy);
    }
    const wchar_t* pillText = ok ? L"录制完成" : (failed ? L"录制未完成" : L"已取消录制");
    DrawText(g, pillText, FontOf(11.8f, true), Col(0xFFFFFF, 248), x + 53.f, y + 31.f, pillW - 60.f, 18.f);

    const wchar_t* title = ok ? L"录好啦，快看看！" : (failed ? L"这次没录成…" : L"已取消这次录制");
    DrawText(g, title, FontOf(23.f, true), Col(0xFFFFFF), x + 24.f, y + 67.f, w - 48.f, 36.f);
    std::wstring sub;
    if (ok) sub = recSnap.message.empty() ? L"视频已经安全保存到本地" : recSnap.message;
    else if (failed) sub = L"别担心，看看下面的原因再试一次";
    else sub = L"这次没有保存文件，随时可以重新开始";
    DrawText(g, sub, FontOf(12.2f), Col(0xFFFFFF, 232), x + 24.f, y + 108.f, w - 46.f, 20.f, StringAlignmentNear, true);

    float cx0 = x + 22.f, cw = w - 44.f;
    if (ok) {
        float cy0 = y + 136.f, ch = 176.f;
        FillRoundColor(g, cx0, cy0, cw, ch, 16.f, Col(0xFFFFFF, 36));
        StrokeRound(g, cx0 + 0.5f, cy0 + 0.5f, cw - 1.f, ch - 1.f, 16.f, 0xFFFFFF, 60, 1.f);
        DrawText(g, L"已保存的视频", FontOf(11.5f), Col(0xFFFFFF, 205), cx0 + 16.f, cy0 + 14.f, cw - 32.f, 18.f);
        DrawText(g, recSnap.outPath.empty() ? std::wstring(L"录制文件") : FileNameOf(recSnap.outPath), FontOf(14.5f, true), Col(0xFFFFFF), cx0 + 16.f, cy0 + 35.f, cw - 32.f, 44.f, StringAlignmentNear, true, true);
        HLine(g, cx0 + 16.f, cx0 + cw - 16.f, cy0 + 86.f, 0xFFFFFF, 46, 1.f);
        uint64_t ms = (uint64_t)llround(std::max(0.0, recSnap.elapsedSec) * 1000.0);
        int fps = recSnap.fps > 0 ? recSnap.fps : cfg.fps;
        DrawText(g, WFormat(L"时长 %s  ·  %d × %d", FormatClock(ms).c_str(), recSnap.width, recSnap.height), FontOf(11.8f), Col(0xFFFFFF, 232), cx0 + 16.f, cy0 + 96.f, cw - 32.f, 18.f, StringAlignmentNear, true);
        DrawText(g, WFormat(L"%d FPS  ·  %llu 帧", fps, (unsigned long long)recSnap.frames), FontOf(11.8f), Col(0xFFFFFF, 228), cx0 + 16.f, cy0 + 118.f, cw - 32.f, 18.f, StringAlignmentNear, true);
        DrawText(g, L"文件大小 " + FormatBytes(recSnap.fileBytes), FontOf(11.8f), Col(0xFFFFFF, 228), cx0 + 16.f, cy0 + 140.f, cw - 32.f, 18.f, StringAlignmentNear, true);
        std::wstring tip = L"视频已完整保存，可以放心打开查看";
        if (recSnap.reason == RecStopReason::DurationReached) tip = L"到了设定时长，自动帮你收好啦";
        else if (recSnap.reason == RecStopReason::UserStopped) tip = L"完整保存了每一帧，去看看效果吧";
        else if (recSnap.reason == RecStopReason::SourceEnded) tip = L"录制来源结束了，已自动保存已有画面";
        DrawTextC(g, tip, FontOf(12.f), Col(0xFFFFFF, 228), x + 12.f, y + 337.f, w - 24.f, 19.f);

        bool h1 = hover == L"ResultOpenFile", h2 = hover == L"ResultOpenFolder";
        FillRound(g, x + 22.f, y + 439.f, 122.f, 52.f, 14.f, 0x0B5D54, 28);
        FillRound(g, x + 22.f, y + 436.f, 122.f, 52.f, 14.f, h1 ? 0xF1FFF9 : 0xFFFFFF);
        DrawTextC(g, L"打开视频", FontOf(14.5f, true), Col(0x158A72), x + 22.f, y + 451.f, 122.f, 22.f);
        AddHit(L"ResultOpenFile", x + 22.f, y + 436.f, 122.f, 52.f);
        FillRound(g, x + 156.f, y + 436.f, 122.f, 52.f, 14.f, 0xFFFFFF, h2 ? 76 : 44);
        StrokeRound(g, x + 156.5f, y + 436.5f, 121.f, 51.f, 14.f, 0xFFFFFF, h2 ? 190 : 120, 1.2f);
        DrawTextC(g, L"打开文件夹", FontOf(14.f, true), Col(0xFFFFFF, 250), x + 156.f, y + 451.f, 122.f, 22.f);
        AddHit(L"ResultOpenFolder", x + 156.f, y + 436.f, 122.f, 52.f);
        DrawTextC(g, L"按 " + cfg.toggleKey + L" 再录一个", FontOf(11.5f), Col(0xFFFFFF, 225), x + 8.f, y + h - 35.f, w - 16.f, 18.f);
    } else if (failed) {
        float cy0 = y + 136.f, ch = 244.f;
        FillRoundColor(g, cx0, cy0, cw, ch, 16.f, Col(0xFFFFFF, 34));
        StrokeRound(g, cx0 + 0.5f, cy0 + 0.5f, cw - 1.f, ch - 1.f, 16.f, 0xFFFFFF, 58, 1.f);
        DrawText(g, L"问题详情", FontOf(11.5f), Col(0xFFFFFF, 205), cx0 + 16.f, cy0 + 14.f, cw - 32.f, 18.f);
        std::wstring msg = recSnap.message.empty() ? std::wstring(L"录制过程中出现了未知问题，请查看日志后再试。") : recSnap.message;
        if (msg.size() > 1500) msg = msg.substr(0, 1500) + L"…";
        DrawText(g, msg, FontOf(11.5f), Col(0xFFFFFF, 242), cx0 + 16.f, cy0 + 37.f, cw - 32.f, ch - 52.f, StringAlignmentNear, true, true);

        bool h1 = hover == L"ResultRetry", h2 = hover == L"ResultDismiss";
        FillRound(g, x + 22.f, y + 438.f, 122.f, 52.f, 14.f, 0x7D2138, 30);
        FillRound(g, x + 22.f, y + 436.f, 122.f, 52.f, 14.f, h1 ? 0xFFF2F3 : 0xFFFFFF);
        DrawTextC(g, L"再试一次", FontOf(14.5f, true), Col(0xC1465A), x + 22.f, y + 451.f, 122.f, 22.f);
        AddHit(L"ResultRetry", x + 22.f, y + 436.f, 122.f, 52.f);
        FillRound(g, x + 156.f, y + 436.f, 122.f, 52.f, 14.f, 0xFFFFFF, h2 ? 76 : 44);
        StrokeRound(g, x + 156.5f, y + 436.5f, 121.f, 51.f, 14.f, 0xFFFFFF, h2 ? 190 : 120, 1.2f);
        DrawTextC(g, L"返回", FontOf(14.f, true), Col(0xFFFFFF, 250), x + 156.f, y + 451.f, 122.f, 22.f);
        AddHit(L"ResultDismiss", x + 156.f, y + 436.f, 122.f, 52.f);
        DrawTextC(g, L"返回后会保留刚才的设置", FontOf(11.5f), Col(0xFFFFFF, 222), x + 8.f, y + h - 35.f, w - 16.f, 18.f);
    } else {
        float cy0 = y + 136.f, ch = 150.f;
        FillRoundColor(g, cx0, cy0, cw, ch, 16.f, Col(0xFFFFFF, 34));
        StrokeRound(g, cx0 + 0.5f, cy0 + 0.5f, cw - 1.f, ch - 1.f, 16.f, 0xFFFFFF, 58, 1.f);
        DrawText(g, L"没有生成任何文件", FontOf(11.5f), Col(0xFFFFFF, 205), cx0 + 16.f, cy0 + 14.f, cw - 32.f, 18.f);
        std::wstring msg = recSnap.message.empty() ? std::wstring(L"本次录制已取消，不会占用磁盘空间。") : recSnap.message;
        if (msg.size() > 400) msg = msg.substr(0, 400) + L"…";
        DrawText(g, msg, FontOf(12.f), Col(0xFFFFFF, 238), cx0 + 16.f, cy0 + 39.f, cw - 32.f, 96.f, StringAlignmentNear, true, true);
        bool hb = hover == L"ResultDismiss";
        FillRound(g, x + 22.f, y + 439.f, w - 44.f, 52.f, 14.f, 0x4A3A57, 25);
        FillRound(g, x + 22.f, y + 436.f, w - 44.f, 52.f, 14.f, hb ? 0xFFFAFF : 0xFFFFFF);
        DrawTextC(g, L"返回录制", FontOf(14.5f, true), Col(0x796A82), x + 22.f, y + 451.f, w - 44.f, 22.f);
        AddHit(L"ResultDismiss", x + 22.f, y + 436.f, w - 44.f, 52.f);
        DrawTextC(g, L"调整好设置后，随时可以再出发", FontOf(11.5f), Col(0xFFFFFF, 222), x + 8.f, y + h - 35.f, w - 16.f, 18.f);
    }
    g.Restore(saved);
}

void UiApp::RenderToast(Graphics& g) {
    if (!toastVisible || toast.empty()) return;
    uint64_t now = GetTickCount64();
    if (toastUntil == 0 || now >= toastUntil) return;
    uint32_t bg = toastKind == 1 ? 0x168F72 : (toastKind == 2 ? 0xC27728 : (toastKind == 3 ? 0xC13F4E : 0x2D2431));
    float tw = std::min(660.f, std::max(260.f, toast.size() * 14.2f + 56.f));
    float tx = (kWinW - tw) * 0.5f, ty = kWinH - 66.f;
    FillRound(g, tx, ty + 2.f, tw, 40.f, 20.f, 0x000000, 34);
    FillRound(g, tx, ty, tw, 40.f, 20.f, bg, 250);
    DrawTextC(g, toast, FontOf(12.8f), Col(0xFFFFFF), tx + 20.f, ty + 10.f, tw - 40.f, 20.f);
}

// ===================== full-desktop region picker overlay =====================
struct RegionPicker {
    HWND hwnd = nullptr;
    int vsx = 0, vsy = 0, vsw = 0, vsh = 0;
    HBITMAP snapBmp = nullptr;
    HDC snapDc = nullptr;
    bool dragging = false;
    bool done = false;
    POINT start{ 0, 0 }, cur{ 0, 0 };
    Region result{};

    ~RegionPicker() {
        if (snapBmp) DeleteObject(snapBmp);
        if (snapDc) DeleteDC(snapDc);
    }
    bool Capture() {
        vsx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        vsy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        vsw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        vsh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        if (vsw < 16 || vsh < 16) return false;
        HDC scr = CreateDCW(L"DISPLAY", nullptr, nullptr, nullptr);
        if (!scr) return false;
        snapDc = CreateCompatibleDC(scr);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = vsw;
        bi.bmiHeader.biHeight = -vsh;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        snapBmp = CreateDIBSection(scr, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        bool ok = false;
        if (snapBmp && snapDc && bits) {
            HGDIOBJ old = SelectObject(snapDc, snapBmp);
            ok = BitBlt(snapDc, 0, 0, vsw, vsh, scr, vsx, vsy, SRCCOPY | CAPTUREBLT) != FALSE;
            SelectObject(snapDc, old);
            if (ok) {
                // GDI leaves the alpha channel zero; make the snapshot opaque for GDI+ drawing.
                unsigned char* p = (unsigned char*)bits;
                size_t n = (size_t)vsw * (size_t)vsh;
                for (size_t i = 0; i < n; ++i) p[i * 4 + 3] = 255;
            }
        }
        DeleteDC(scr);
        return ok;
    }

    RECT SelRect() const {
        int x1 = std::min(start.x, cur.x), y1 = std::min(start.y, cur.y);
        int x2 = std::max(start.x, cur.x), y2 = std::max(start.y, cur.y);
        RECT r{ std::max(0, x1), std::max(0, y1), std::min(vsw, x2), std::min(vsh, y2) };
        return r;
    }

    void Paint(HDC hdc) {
        RECT rc{}; GetClientRect(hwnd, &rc);
        int W = rc.right, H = rc.bottom;
        Graphics g(hdc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        if (snapBmp) {
            Bitmap bmp(snapBmp, nullptr);
            if (bmp.GetLastStatus() == Gdiplus::Ok) {
                g.DrawImage(&bmp, 0, 0, W, H);
                SolidBrush dim(Gdiplus::Color(142, 20, 14, 26));
                g.FillRectangle(&dim, 0, 0, W, H);
                RECT s = SelRect();
                int sw = s.right - s.left, sh = s.bottom - s.top;
                if (dragging && sw > 0 && sh > 0) {
                    g.DrawImage(&bmp, RectF((float)s.left, (float)s.top, (float)sw, (float)sh), (float)s.left, (float)s.top, (float)sw, (float)sh, Gdiplus::UnitPixel);
                }
            }
        } else {
            SolidBrush dark(Gdiplus::Color(225, 20, 16, 26));
            g.FillRectangle(&dark, 0, 0, W, H);
        }

        // top instruction pill
        std::wstring hint = L"拖动鼠标框选要录制的区域  ·  松开确认  ·  Esc 或右键取消";
        Font hf(kUiFamily, 15.f, FontStyleBold, UnitPixel);
        float hw = 492.f;
        float hx = (W - hw) * 0.5f, hy = 28.f;
        if (hy + 50.f < H) {
            FillRound(g, hx, hy, hw, 46.f, 23.f, 0x241B2A, 228);
            StrokeRound(g, hx + 0.5f, hy + 0.5f, hw - 1.f, 45.f, 23.f, 0xFFFFFF, 38, 1.f);
            DrawTextC(g, hint, &hf, Col(0xFFFFFF), hx + 12.f, hy + 13.f, hw - 24.f, 22.f);
        }

        RECT s = SelRect();
        int sw = s.right - s.left, sh = s.bottom - s.top;
        if (dragging && sw > 0 && sh > 0) {
            // guide lines
            Pen guide(Col(0xFFFFFF, 110), 1.f);
            guide.SetDashStyle(Gdiplus::DashStyleDash);
            g.DrawLine(&guide, (float)cur.x, 0.f, (float)cur.x, (float)H);
            g.DrawLine(&guide, 0.f, (float)cur.y, (float)W, (float)cur.y);
            Pen border(Col(0xFFF1EC), 4.6f);
            g.DrawRectangle(&border, (float)s.left - 2.f, (float)s.top - 2.f, (float)sw + 4.f, (float)sh + 4.f);
            Pen borderIn(Col(0xF65B4B), 2.0f);
            g.DrawRectangle(&borderIn, (float)s.left - 2.f, (float)s.top - 2.f, (float)sw + 4.f, (float)sh + 4.f);
            // corner handles
            const float hs = 9.f;
            float xs[4] = { (float)s.left, (float)s.right - hs, (float)s.left, (float)s.right - hs };
            float ys[4] = { (float)s.top, (float)s.top, (float)s.bottom - hs, (float)s.bottom - hs };
            for (int i = 0; i < 4; ++i) {
                FillRound(g, xs[i] - 1.f, ys[i] - 1.f, hs + 2.f, hs + 2.f, 2.5f, 0xF65B4B);
                FillRound(g, xs[i] + 1.f, ys[i] + 1.f, hs - 2.f, hs - 2.f, 1.5f, 0xFFFFFF);
            }
            // size badge
            std::wstring sz = WFormat(L"%d × %d", sw, sh);
            Font sf(kUiFamily, 15.f, FontStyleBold, UnitPixel);
            float tw = 34.f + sz.size() * 10.f + 34.f;
            float bx = (float)s.left;
            if (bx + tw > W - 8.f) bx = W - 8.f - tw;
            if (bx < 8.f) bx = 8.f;
            float by = (float)s.top - 46.f;
            if (by < 8.f) by = (float)s.top + 10.f;
            FillRound(g, bx + 1.f, by + 2.f, tw, 36.f, 11.f, 0x000000, 70);
            FillRound(g, bx, by, tw, 36.f, 11.f, 0x241B2A, 244);
            FillCircle(g, bx + 15.f, by + 18.f, 4.f, 0xFF6F5D);
            DrawText(g, sz, &sf, Col(0xFFFFFF), bx + 26.f, by + 8.f, tw - 34.f, 22.f);
        } else if (!dragging && !done) {
            // center callout
            float cw = 388.f, ch = 92.f;
            float cx = (W - cw) * 0.5f, cy = (H - ch) * 0.5f;
            FillRound(g, cx + 1.f, cy + 4.f, cw, ch, 20.f, 0x000000, 80);
            FillRound(g, cx, cy, cw, ch, 20.f, 0x241B2A, 236);
            StrokeRound(g, cx + 0.5f, cy + 0.5f, cw - 1.f, ch - 1.f, 20.f, 0xFFFFFF, 45, 1.2f);
            Font tf(kUiFamily, 18.f, FontStyleBold, UnitPixel);
            Font lf(kUiFamily, 13.5f, FontStyleRegular, UnitPixel);
            DrawTextC(g, L"选一块想录制的区域", &tf, Col(0xFFFFFF), cx, cy + 18.f, cw, 26.f);
            DrawTextC(g, L"按住鼠标左键拖出矩形，松开就选好啦", &lf, Col(0xFFE9E2), cx, cy + 52.f, cw, 20.f);
        }
    }

    static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        RegionPicker* p = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = (CREATESTRUCTW*)lp;
            p = (RegionPicker*)cs->lpCreateParams;
            SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)p);
            p->hwnd = h;
        } else p = (RegionPicker*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!p) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) { SetCursor(LoadCursorW(nullptr, IDC_CROSS)); return TRUE; }
            break;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{}; HDC dc = BeginPaint(h, &ps);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, p->vsw, p->vsh);
            if (mem && bmp) {
                HGDIOBJ old = SelectObject(mem, bmp);
                p->Paint(mem);
                BitBlt(dc, 0, 0, p->vsw, p->vsh, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
            }
            if (bmp) DeleteObject(bmp);
            if (mem) DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (!p->dragging && !p->done) {
                p->start.x = p->cur.x = (short)LOWORD(lp);
                p->start.y = p->cur.y = (short)HIWORD(lp);
                p->dragging = true;
                SetCapture(h);
                InvalidateRect(h, nullptr, FALSE);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (p->dragging) {
                int nx = (short)LOWORD(lp), ny = (short)HIWORD(lp);
                p->cur.x = std::max(0, std::min(p->vsw, nx));
                p->cur.y = std::max(0, std::min(p->vsh, ny));
                InvalidateRect(h, nullptr, FALSE);
                UpdateWindow(h);
            }
            return 0;
        case WM_LBUTTONUP:
            if (p->dragging) {
                p->dragging = false;
                ReleaseCapture();
                RECT s = p->SelRect();
                int sw = s.right - s.left, sh = s.bottom - s.top;
                if (sw >= 8 && sh >= 8) {
                    p->result.x = p->vsx + s.left;
                    p->result.y = p->vsy + s.top;
                    p->result.w = sw;
                    p->result.h = sh;
                    p->result.valid = true;
                }
                p->done = true;
                DestroyWindow(h);
            }
            return 0;
        case WM_RBUTTONUP:
            p->dragging = false;
            p->done = true;
            DestroyWindow(h);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE) { p->done = true; DestroyWindow(h); }
            return 0;
        case WM_DESTROY:
            if (GetCapture() == h) ReleaseCapture();
            p->hwnd = nullptr;
            return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }

    void Pick() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = WndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_CROSS);
        wc.lpszClassName = L"DaFeiYuRegionPicker";
        static bool reg = false;
        if (!reg) { RegisterClassExW(&wc); reg = true; }
        hwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, L"DaFeiYuRegionPicker", L"框选录制区域",
                               WS_POPUP, vsx, vsy, vsw, vsh, nullptr, nullptr, wc.hInstance, this);
        if (!hwnd) return;
        ShowWindow(hwnd, SW_SHOWNORMAL);
        UpdateWindow(hwnd);
        SetForegroundWindow(hwnd);
        SetFocus(hwnd);
        SetCursor(LoadCursorW(nullptr, IDC_CROSS));
        MSG m{};
        while (IsWindow(hwnd) && GetMessageW(&m, nullptr, 0, 0) > 0) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
};

static void SetCompInputFromPath(UiApp* app, const std::wstring& path);

void UiApp::PickRegion() {
    if (IsRecBusyState(recSnap.state)) return;
    CommitDurationEdit(true);
    comboOpen = false;
    CancelHotkeyCapture();
    HDC gdc = GetDC(hwnd);
    if (gdc) { ReleaseDC(hwnd, gdc); }
    RegionPicker picker;
    ShowWindow(hwnd, SW_HIDE);
    Sleep(120);
    bool capOk = picker.Capture();
    // Even if a desktop snapshot cannot be captured, the overlay still works on a dark canvas.
    if (!capOk) {
        picker.vsx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        picker.vsy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        picker.vsw = std::max(16, GetSystemMetrics(SM_CXVIRTUALSCREEN));
        picker.vsh = std::max(16, GetSystemMetrics(SM_CYVIRTUALSCREEN));
    }
    picker.Pick();
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    if (picker.result.valid) {
        cfg.mode = (int)RecMode::Region;
        cfg.region = picker.result;
        resultDismissed = true;
        SaveCfg();
        ShowToast(WFormat(L"区域已选好：%d × %d，按 %s 就能开录", cfg.region.w, cfg.region.h, cfg.toggleKey.c_str()), 1, 3000);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

// ===================== compress page =====================
void UiApp::RenderCompressPage(Graphics& g) {
    CompressState st = compSnap.state;
    bool busy = IsCompBusyState(st);
    const float px = kCX, pw = kCW;

    // ----- input card -----
    {
        float y = 104.f, h = 98.f;
        bool filled = !compInput.empty();
        bool hovPick = !busy && hover == L"CompPickFile";
        FillRound(g, px, y + 2.f, pw, h, 20.f, 0x6E3B2E, 12);
        FillRound(g, px, y, pw, h, 20.f, 0xFFFFFF);
        StrokeRound(g, px + 0.5f, y + 0.5f, pw - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
        // media tile
        FillRoundGradient(g, px + 20.f, y + 19.f, 60.f, 60.f, 16.f, filled ? 0xFFEDE3 : 0xFFF4EE, filled ? 0xFFD9CE : 0xFFE9DF);
        DrawMediaIcon(g, px + 50.f, y + 49.f, filled ? 0xEA5A45 : 0xD99688, busy ? 175 : 255);
        if (!filled) {
            DrawText(g, L"还没有选择视频", FontOf(16.f, true), Col(0x3A2E36), px + 98.f, y + 22.f, pw - 98.f - 174.f, 24.f);
            DrawText(g, L"点击右侧选择文件，或直接把视频拖到这个窗口里", FontOf(12.2f), Col(0x927D83), px + 98.f, y + 52.f, pw - 98.f - 170.f, 20.f);
        } else {
            std::wstring fn = FileNameOf(compInput);
            DrawText(g, fn, FontOf(15.5f, true), Col(0x342932), px + 98.f, y + 17.f, pw - 98.f - 172.f, 24.f, StringAlignmentNear, true);
            uint64_t inSz = compSnap.inBytes ? compSnap.inBytes : GetFileSizeU64(compInput);
            std::wstring sub = L"原视频  " + FormatBytes(inSz);
            if (compSnap.srcW > 0 && compSnap.srcH > 0)
                sub += WFormat(L"  ·  %d × %d  ·  %s", compSnap.srcW, compSnap.srcH, FormatClock((uint64_t)llround(std::max(0.0, compSnap.durationSec) * 1000.0)).c_str());
            else sub += L"  ·  已选好，等大肥鱼开动";
            DrawText(g, sub, FontOf(12.2f), Col(0x927D83), px + 98.f, y + 45.f, pw - 98.f - 172.f, 19.f, StringAlignmentNear, true);
            std::wstring tag = busy ? L"正在处理中，完成后会在下方显示结果" : L"源文件保持不变，新视频会另存到它旁边";
            DrawText(g, tag, FontOf(11.5f), Col(busy ? 0xD07A54 : 0xB39A9B), px + 98.f, y + 67.f, pw - 98.f - 172.f, 18.f, StringAlignmentNear, true);
        }
        if (st == CompressState::Completed && compSnap.outBytes > 0) {
            // small result chip inside the input card
            std::wstring chip = L"已完成压缩";
            float cw = 98.f; float cx = px + pw - 32.f - 150.f - cw - 10.f;
            FillRound(g, cx, y + 34.f, cw, 28.f, 14.f, 0xE5F7F0);
            FillCircle(g, cx + 15.f, y + 48.f, 3.2f, 0x1EA983);
            DrawText(g, chip, FontOf(11.8f, true), Col(0x168A68), cx + 25.f, y + 40.f, cw - 28.f, 18.f);
        }
        float bw = 132.f, bx = px + pw - 20.f - bw, by = y + 27.f;
        bool canPick = !busy && !(st == CompressState::Completed);
        DrawPillButton(g, bx, by, bw, 44.f, filled ? L"更换视频" : L"选择视频", !filled, hovPick, !busy, 13.f);
        if (!busy) AddHit(L"CompPickFile", bx, by, bw, 44.f);
        (void)canPick;
    }

    // ----- presets -----
    DrawText(g, L"压缩强度", FontOf(14.f, true), Col(0x44353D), px + 2.f, 220.f, 160.f, 22.f);
    DrawTextR(g, busy ? L"压缩进行中，暂时不能切换强度" : L"越往下，文件越小；原视频始终保持不变", FontOf(12.f), Col(busy ? 0xC88364 : 0xA28D92), px + pw - 482.f, 222.f, 480.f, 19.f);
    const float pgap = 14.f, pcw = (pw - pgap * 2.f) / 3.f, py = 248.f, ph = 132.f;
    for (int i = 0; i < kCompressPresetCount; ++i) {
        const auto& pr = kCompressPresets[i];
        float cx = px + i * (pcw + pgap);
        std::wstring id = WFormat(L"CompPreset_%d", i);
        bool sel = compPreset == i;
        bool hov = !busy && hover == id;
        if (sel) FillRound(g, cx, py + 3.f, pcw, ph, 18.f, 0xF8694F, 32);
        if (sel) FillRoundGradient(g, cx, py, pcw, ph, 18.f, 0xFFF4EE, 0xFFE8DF);
        else FillRound(g, cx, py + 2.f, pcw, ph, 18.f, 0x6E3B2E, 10);
        if (!sel) FillRound(g, cx, py, pcw, ph, 18.f, hov ? 0xFFFFFCFA : 0xFFFFFF);
        StrokeRound(g, cx + 0.5f, py + 0.5f, pcw - 1.f, ph - 1.f, 18.f, sel ? 0xFF8E74 : (hov ? 0xFFC7B2 : 0xF1E2D9), 255, sel ? 1.9f : 1.1f);

        // strength bars
        uint32_t accent = sel ? 0xEF5A45 : (hov ? 0xC88676 : 0xBDA7A7);
        for (int j = 0; j < 3; ++j) {
            float bh = 7.f + j * 5.f;
            uint32_t bc = j <= i ? accent : 0xEADCD6;
            FillRound(g, cx + 20.f + j * 8.f, py + 36.f - bh, 5.f, bh, 2.2f, bc, busy && !sel ? 190 : 255);
        }
        DrawText(g, pr.name, FontOf(15.5f, true), sel ? Col(0xD24732) : Col(0x3D3038, busy ? 190 : 255), cx + 52.f, py + 17.f, pcw - 52.f - 40.f, 24.f);
        // radio circle
        float rcx = cx + pcw - 25.f, rcy = py + 29.f;
        if (sel) { FillCircle(g, rcx, rcy, 9.f, 0xEF5A45); Pen ck(Col(0xFFFFFF), 1.8f); ck.SetStartCap(LineCapRound); ck.SetEndCap(LineCapRound); g.DrawLine(&ck, rcx - 4.f, rcy, rcx - 1.f, rcy + 3.f); g.DrawLine(&ck, rcx - 1.f, rcy + 3.f, rcx + 4.2f, rcy - 3.f); }
        else { DrawCircle(g, rcx, rcy, 8.5f, hov ? 0xF2AE9B : 0xE2D2CC, 255, 1.5f); }

        DrawText(g, pr.desc, FontOf(12.2f), Col(0x8C777D, busy && !sel ? 180 : 255), cx + 20.f, py + 57.f, pcw - 34.f, 20.f, StringAlignmentNear, true);
        // detail pill
        FillRound(g, cx + 20.f, py + 88.f, pcw - 40.f, 28.f, 9.f, sel ? 0xFFFFFF : 0xFFF8F3, sel ? 175 : 255);
        DrawText(g, pr.detail, FontOf(11.2f, sel), sel ? Col(0xB94A35) : Col(0x9C8689), cx + 29.f, py + 94.f, pcw - 58.f, 18.f, StringAlignmentNear, true);
        if (!busy) AddHit(id, cx, py, pcw, ph);
    }

    // ----- action / progress card -----
    const float ax = px, ay = 396.f, aw = pw, ah = 320.f;
    if (!busy && st == CompressState::Idle) {
        FillRound(g, ax, ay + 3.f, aw, ah, 22.f, 0x6E3B2E, 13);
        FillRound(g, ax, ay, aw, ah, 22.f, 0xFFFFFF);
        StrokeRound(g, ax + 0.5f, ay + 0.5f, aw - 1.f, ah - 1.f, 22.f, 0xF1E2D9, 255, 1.1f);
        bool has = !compInput.empty();
        DrawText(g, L"开始前的小提示", FontOf(12.5f, true), Col(0x9A7C78), ax + 26.f, ay + 21.f, 240.f, 20.f);
        DrawText(g, L"原视频不会改动，放心压", FontOf(23.f, true), Col(0x2F2630), ax + 26.f, ay + 48.f, aw - 280.f, 36.f);
        DrawText(g, L"压好的视频会另存成新的 MP4，放在原视频旁边。", FontOf(12.8f), Col(0x8C777D), ax + 26.f, ay + 88.f, aw - 280.f, 21.f, StringAlignmentNear, true);
        const wchar_t* tips[3] = {
            L"画质清楚：H.264 编码 + AAC 音轨，兼容手机与电脑",
            L"体积更轻：均衡档最长边 1920，强力档最长边 1280",
            L"安全收尾：完成前不覆盖原文件，取消也不留半成品"
        };
        for (int i = 0; i < 3; ++i) {
            float ty = ay + 132.f + i * 34.f;
            FillCircle(g, ax + 35.f, ty + 10.f, 8.f, 0xFFE9DF);
            Pen cp(Col(0xEB5B45), 1.8f); cp.SetStartCap(LineCapRound); cp.SetEndCap(LineCapRound);
            g.DrawLine(&cp, ax + 31.f, ty + 10.f, ax + 34.f, ty + 13.f); g.DrawLine(&cp, ax + 34.f, ty + 13.f, ax + 39.f, ty + 7.f);
            DrawText(g, tips[i], FontOf(12.5f), Col(0x5E4B53), ax + 52.f, ty + 1.f, aw - 300.f, 20.f, StringAlignmentNear, true);
        }

        // decorative tile right
        float dx = ax + aw - 236.f, dy = ay + 56.f, ds = 164.f;
        FillCircle(g, dx + ds * 0.5f, dy + ds * 0.5f + 2.f, 97.f, 0xFFE8DF, 95);
        FillRoundGradient(g, dx + 22.f, dy + 12.f, 128.f, 128.f, 34.f, 0xFF9A7A, 0xF45B66);
        FillCircle(g, dx + 27.f, dy + 34.f, 8.f, 0xFFFFFF, 30);
        DrawMediaIcon(g, dx + 86.f, dy + 76.f, 0xFFFFFF, 248);
        FillCircle(g, dx + 138.f, dy + 32.f, 6.f, 0xFFC7B3, 170);
        FillRound(g, dx + 6.f, dy + 157.f, 158.f, 34.f, 17.f, 0xFFF3EC);
        DrawTextC(g, L"大块头  →  小可爱", FontOf(12.5f, true), Col(0xCF5C44), dx + 6.f, dy + 165.f, 158.f, 20.f);

        DrawPillButton(g, ax + 26.f, ay + ah - 70.f, 190.f, 48.f, L"开始压缩", true, has && hover == L"CompStart", has, 14.f);
        if (has) AddHit(L"CompStart", ax + 26.f, ay + ah - 70.f, 190.f, 48.f);
        DrawText(g, has ? L"准备好了就出发，完成后自动显示压缩结果" : L"先在上方选择一个视频，就可以开始压缩啦", FontOf(12.f), Col(has ? 0xA28D92 : 0xC08E80), ax + 232.f, ay + ah - 57.f, aw - 256.f, 20.f, StringAlignmentNear, true);
        return;
    }

    bool ok = st == CompressState::Completed, failed = st == CompressState::Failed, cancelled = st == CompressState::Cancelled;
    if (ok) FillRoundGradient(g, ax, ay, aw, ah, 22.f, 0x27B99A, 0x128B84);
    else if (failed) FillRoundGradient(g, ax, ay, aw, ah, 22.f, 0xD7726D, 0xB74C69);
    else if (cancelled) FillRoundGradient(g, ax, ay, aw, ah, 22.f, 0x9A8D99, 0x796C82);
    else FillRoundGradient(g, ax, ay, aw, ah, 22.f, 0xFF886B, 0xF05267);
    Gdiplus::GraphicsState saved = g.Save();
    GraphicsPath clip; AddRoundPath(clip, ax, ay, aw, ah, 22.f); g.SetClip(&clip, Gdiplus::CombineModeIntersect);
    FillCircle(g, ax + aw - 44.f, ay + 58.f, 70.f, 0xFFFFFF, 18);
    FillCircle(g, ax + aw - 110.f, ay + 38.f, 18.f, 0xFFFFFF, 28);
    FillCircle(g, ax + aw - 5.f, ay + 214.f, 52.f, 0xFFFFFF, 13);
    FillCircle(g, ax + 22.f, ay + 148.f, 8.f, 0xFFFFFF, 24);
    uint64_t now = GetTickCount64();

    auto statusPill = [&](const std::wstring& text, float pwid, int glyph) {
        FillRound(g, ax + 24.f, ay + 20.f, pwid, 30.f, 15.f, 0xFFFFFF, 46);
        float gx = ax + 41.f, gy = ay + 35.f;
        if (glyph == 0) { // spinner dot
            float phs = (float)((now / 45ull) % 22ull) / 22.f;
            FillCircle(g, gx, gy, 3.8f + 4.2f * phs, 0xFFFFFF, (BYTE)(110.f * (1.f - phs)));
            FillCircle(g, gx, gy, 3.8f, 0xFFFFFF, 250);
        } else if (glyph == 1) { // check
            Pen gp(Col(0xFFFFFF, 248), 2.f); gp.SetStartCap(LineCapRound); gp.SetEndCap(LineCapRound);
            g.DrawLine(&gp, gx - 5.f, gy, gx - 1.f, gy + 4.f); g.DrawLine(&gp, gx - 1.f, gy + 4.f, gx + 6.f, gy - 4.f);
        } else if (glyph == 2) { // cross
            Pen gp(Col(0xFFFFFF, 248), 2.f); gp.SetStartCap(LineCapRound); gp.SetEndCap(LineCapRound);
            g.DrawLine(&gp, gx - 4.f, gy - 4.f, gx + 4.f, gy + 4.f); g.DrawLine(&gp, gx + 4.f, gy - 4.f, gx - 4.f, gy + 4.f);
        } else { Pen gp(Col(0xFFFFFF, 248), 2.f); g.DrawLine(&gp, gx - 5.f, gy, gx + 5.f, gy); }
        DrawText(g, text, FontOf(11.8f, true), Col(0xFFFFFF, 248), ax + 53.f, ay + 27.f, pwid - 62.f, 18.f);
    };

    if (busy) {
        const wchar_t* pill = st == CompressState::Probing ? L"正在分析视频" : (st == CompressState::Finalizing ? L"正在收尾封装" : L"正在压缩");
        statusPill(pill, 128.f, 0);
        const wchar_t* title = st == CompressState::Probing ? L"先看看这个视频的底细…" : (st == CompressState::Finalizing ? L"快好了，正在封装 MP4…" : L"大肥鱼正在给视频瘦身");
        DrawText(g, title, FontOf(22.f, true), Col(0xFFFFFF), ax + 24.f, ay + 62.f, aw - 240.f, 34.f);
        DrawText(g, FileNameOf(compSnap.input.empty() ? compInput : compSnap.input), FontOf(12.2f), Col(0xFFFFFF, 222), ax + 24.f, ay + 99.f, aw - 250.f, 20.f, StringAlignmentNear, true);
        double prog = std::max(0.0, std::min(100.0, compSnap.progress));
        int pct = (int)std::floor(prog + 0.0001);
        if (st == CompressState::Finalizing) pct = std::max(pct, 99);
        std::wstring pstr = st == CompressState::Probing ? std::wstring(L"分析中") : WFormat(L"%d%%", pct);
        DrawTextR(g, pstr, FontOf(st == CompressState::Probing ? 34.f : 52.f, true, kNumFamily), Col(0xFFFFFF), ax + aw - 270.f, ay + 46.f, 246.f, 68.f);
        // progress track
        float tx = ax + 24.f, ty = ay + 132.f, tw = aw - 48.f, th = 10.f;
        FillRound(g, tx, ty, tw, th, 5.f, 0xFFFFFF, 64);
        if (prog > 0.0) FillRound(g, tx, ty, std::max(10.f, (float)(tw * prog / 100.0)), th, 5.f, 0xFFFFFF, 245);
        else if (st == CompressState::Probing) {
            float pw2 = 66.f; float pos = (float)((now % 1600ull)) / 1600.f;
            FillRound(g, tx + pos * (tw - pw2), ty, pw2, th, 5.f, 0xFFFFFF, 220);
        }
        // stats tiles
        float sy = ay + 158.f, sh = 76.f, sg = 10.f, sw = (aw - 48.f - sg * 2.f) / 3.f;
        std::wstring v1, v2, v3;
        if (st == CompressState::Probing) { v1 = L"正在读取"; v2 = L"—"; v3 = FormatClock((uint64_t)llround(std::max(0.0, compSnap.elapsedSec) * 1000.0)); }
        else {
            v1 = WFormat(L"%.1f%%", prog);
            v2 = compSnap.speed > 0.001 ? WFormat(L"%.2fx", compSnap.speed) : std::wstring(L"—");
            v3 = FormatClock((uint64_t)llround(std::max(0.0, compSnap.elapsedSec) * 1000.0));
        }
        const std::wstring labels[3] = { L"已完成进度", L"编码速度", L"已用时间" };
        const std::wstring vals[3] = { v1, v2, v3 };
        for (int i = 0; i < 3; ++i) {
            float sx = tx + i * (sw + sg);
            FillRoundColor(g, sx, sy, sw, sh, 14.f, Col(0xFFFFFF, 36));
            StrokeRound(g, sx + 0.5f, sy + 0.5f, sw - 1.f, sh - 1.f, 14.f, 0xFFFFFF, 54, 1.f);
            DrawText(g, labels[i], FontOf(11.3f), Col(0xFFFFFF, 213), sx + 15.f, sy + 11.f, sw - 30.f, 18.f);
            DrawText(g, vals[i], FontOf(20.f, true, kNumFamily), Col(0xFFFFFF), sx + 15.f, sy + 35.f, sw - 30.f, 28.f);
        }
        // cancel button
        bool hc = hover == L"CompCancel";
        float cbx = ax + 24.f, cby = ay + ah - 66.f, cbw = 132.f, cbh = 44.f;
        FillRound(g, cbx, cby, cbw, cbh, 13.f, 0xFFFFFF, hc ? 78 : 42);
        StrokeRound(g, cbx + 0.5f, cby + 0.5f, cbw - 1.f, cbh - 1.f, 13.f, 0xFFFFFF, hc ? 190 : 115, 1.2f);
        DrawTextC(g, L"取消压缩", FontOf(14.f, true), Col(0xFFFFFF, 250), cbx, cby + 11.f, cbw, 22.f);
        AddHit(L"CompCancel", cbx, cby, cbw, cbh);
        DrawText(g, st == CompressState::Probing ? L"分析完成后会自动开始，请稍候片刻" : L"取消会停止任务并清理未完成的输出文件，原视频不受影响", FontOf(12.f), Col(0xFFFFFF, 224), cbx + 146.f, cby + 13.f, aw - 146.f - 34.f, 20.f, StringAlignmentNear, true);
        g.Restore(saved);
        return;
    }

    if (ok) {
        statusPill(L"压缩完成", 112.f, 1);
        bool compSmaller = compSnap.inBytes > 0 && compSnap.outBytes > 0 && compSnap.outBytes < compSnap.inBytes;
        DrawText(g, compSmaller ? L"压好啦，视频轻了不少！" : L"新文件没有变小，可试试更强的预设", FontOf(22.f, true), Col(0xFFFFFF), ax + 24.f, ay + 62.f, aw - 240.f, 34.f);
        DrawText(g, L"源视频：" + FileNameOf(compSnap.input.empty() ? compInput : compSnap.input), FontOf(12.2f), Col(0xFFFFFF, 224), ax + 24.f, ay + 99.f, aw - 250.f, 20.f, StringAlignmentNear, true);
        // before -> after panel
        FillRoundColor(g, ax + 24.f, ay + 128.f, aw - 48.f, 104.f, 16.f, Col(0xFFFFFF, 34));
        StrokeRound(g, ax + 24.5f, ay + 128.5f, aw - 49.f, 103.f, 16.f, 0xFFFFFF, 58, 1.f);
        DrawText(g, L"压缩前", FontOf(11.5f), Col(0xFFFFFF, 208), ax + 42.f, ay + 140.f, 120.f, 18.f);
        DrawText(g, FormatBytes(compSnap.inBytes), FontOf(23.f, true, kNumFamily), Col(0xFFFFFF, 238), ax + 42.f, ay + 160.f, 180.f, 32.f);
        // arrow
        float arx = ax + 222.f, ary = ay + 171.f;
        Pen ap(Col(0xFFFFFF, 190), 2.f); ap.SetStartCap(LineCapRound); ap.SetEndCap(LineCapRound);
        g.DrawLine(&ap, arx, ary, arx + 38.f, ary); g.DrawLine(&ap, arx + 38.f, ary, arx + 29.f, ary - 8.f); g.DrawLine(&ap, arx + 38.f, ary, arx + 29.f, ary + 8.f);
        DrawText(g, L"压缩后", FontOf(11.5f), Col(0xFFFFFF, 208), ax + 284.f, ay + 140.f, 160.f, 18.f);
        DrawText(g, FormatBytes(compSnap.outBytes), FontOf(23.f, true, kNumFamily), Col(0xFFFFFF), ax + 284.f, ay + 160.f, 200.f, 32.f);
        if (compSnap.inBytes > 0 && compSnap.outBytes > 0 && compSnap.outBytes < compSnap.inBytes) {
            double savedPct = (1.0 - (double)compSnap.outBytes / (double)compSnap.inBytes) * 100.0;
            std::wstring badge = WFormat(L"体积减少 %.1f%%", savedPct);
            float bw = 178.f, bx = ax + aw - 24.f - 18.f - bw;
            FillRound(g, bx, ay + 149.f, bw, 38.f, 19.f, 0xFFFFFF, 244);
            DrawTextC(g, badge, FontOf(13.2f, true), Col(0x128A78), bx, ay + 158.f, bw, 20.f);
        } else if (compSnap.outBytes > 0) {
            float bw = 166.f, bx = ax + aw - 24.f - 18.f - bw;
            FillRound(g, bx, ay + 149.f, bw, 38.f, 19.f, 0xFFFFFF, 238);
            DrawTextC(g, L"体积未减小", FontOf(12.f, true), Col(0x128A78), bx, ay + 158.f, bw, 20.f);
        }
        std::wstring meta = L"输出为通用 MP4（H.264 + AAC）";
        if (compSnap.srcW > 0 && compSnap.durationSec > 0.001) meta = WFormat(L"源视频 %d × %d  ·  %s  ·  ", compSnap.srcW, compSnap.srcH, FormatClock((uint64_t)llround(compSnap.durationSec * 1000.0)).c_str()) + meta;
        DrawText(g, meta, FontOf(12.f), Col(0xFFFFFF, 220), ax + 42.f, ay + 198.f, aw - 84.f, 20.f, StringAlignmentNear, true);

        float by = ay + ah - 66.f, bh = 44.f;
        bool h1 = hover == L"CompOpenFile", h2 = hover == L"CompOpenFolder";
        FillRound(g, ax + 24.f, by + 2.f, 146.f, bh, 14.f, 0x0A5F59, 34);
        FillRound(g, ax + 24.f, by, 146.f, bh, 14.f, h1 ? 0xF2FFF9 : 0xFFFFFF);
        DrawTextC(g, L"打开压缩视频", FontOf(14.2f, true), Col(0x118A78), ax + 24.f, by + 11.f, 146.f, 22.f);
        AddHit(L"CompOpenFile", ax + 24.f, by, 146.f, bh);
        FillRound(g, ax + 182.f, by, 146.f, bh, 14.f, 0xFFFFFF, h2 ? 78 : 42);
        StrokeRound(g, ax + 182.5f, by + 0.5f, 145.f, bh - 1.f, 14.f, 0xFFFFFF, h2 ? 190 : 120, 1.2f);
        DrawTextC(g, L"打开所在文件夹", FontOf(13.8f, true), Col(0xFFFFFF, 250), ax + 182.f, by + 11.f, 146.f, 22.f);
        AddHit(L"CompOpenFolder", ax + 182.f, by, 146.f, bh);
        DrawText(g, L"已另存为：" + FileNameOf(compSnap.output), FontOf(12.f), Col(0xFFFFFF, 226), ax + 348.f, by + 13.f, aw - 348.f - 24.f, 20.f, StringAlignmentNear, true);
        g.Restore(saved);
        return;
    }

    // Failed / Cancelled
    statusPill(failed ? L"压缩未完成" : L"已取消压缩", failed ? 126.f : 112.f, failed ? 2 : 3);
    DrawText(g, failed ? L"这次没能压成…" : L"已停下这次压缩", FontOf(22.f, true), Col(0xFFFFFF), ax + 24.f, ay + 62.f, aw - 180.f, 34.f);
    DrawText(g, L"别担心，原视频完好无损", FontOf(12.2f), Col(0xFFFFFF, 226), ax + 24.f, ay + 99.f, aw - 200.f, 20.f);
    FillRoundColor(g, ax + 24.f, ay + 128.f, aw - 48.f, 102.f, 16.f, Col(0xFFFFFF, 34));
    StrokeRound(g, ax + 24.5f, ay + 128.5f, aw - 49.f, 101.f, 16.f, 0xFFFFFF, 58, 1.f);
    std::wstring msg = cancelled ? std::wstring(L"压缩任务已取消，没有生成输出文件。需要的时候可以再来一次。")
                                 : (compSnap.message.empty() ? std::wstring(L"压缩过程中出现了一点问题，请稍后再试或换一个视频。") : compSnap.message);
    if (msg.size() > 260) msg = msg.substr(0, 260) + L"…";
    DrawText(g, msg, FontOf(12.3f), Col(0xFFFFFF, 240), ax + 42.f, ay + 141.f, aw - 84.f, 78.f, StringAlignmentNear, true, true);
    float by = ay + ah - 66.f, bh = 44.f;
    bool h1 = hover == L"CompStart", h2 = hover == L"CompPickFile";
    FillRound(g, ax + 24.f, by + 2.f, 146.f, bh, 14.f, 0x2A1B24, 34);
    FillRound(g, ax + 24.f, by, 146.f, bh, 14.f, h1 ? 0xFFF8FF : 0xFFFFFF);
    DrawTextC(g, failed ? L"再试一次" : L"重新开始压缩", FontOf(14.2f, true), Col(failed ? 0xBE485D : 0x77667F), ax + 24.f, by + 11.f, 146.f, 22.f);
    AddHit(L"CompStart", ax + 24.f, by, 146.f, bh);
    FillRound(g, ax + 182.f, by, 146.f, bh, 14.f, 0xFFFFFF, h2 ? 78 : 42);
    StrokeRound(g, ax + 182.5f, by + 0.5f, 145.f, bh - 1.f, 14.f, 0xFFFFFF, h2 ? 190 : 120, 1.2f);
    DrawTextC(g, L"更换视频", FontOf(13.8f, true), Col(0xFFFFFF, 250), ax + 182.f, by + 11.f, 146.f, 22.f);
    AddHit(L"CompPickFile", ax + 182.f, by, 146.f, bh);
    g.Restore(saved);
}

// ===================== settings page =====================
void UiApp::RenderSettingsPage(Graphics& g) {
    const float px = kCX, pw = kCW;

    // ----- card 1: save location -----
    {
        float y = 104.f, h = 198.f;
        FillRound(g, px, y + 2.f, pw, h, 20.f, 0x6E3B2E, 12);
        FillRound(g, px, y, pw, h, 20.f, 0xFFFFFF);
        StrokeRound(g, px + 0.5f, y + 0.5f, pw - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
        // icon tile with folder glyph
        FillRoundGradient(g, px + 22.f, y + 20.f, 46.f, 46.f, 14.f, 0xFFF0E6, 0xFFE0D3);
        float ix = px + 45.f, iy = y + 43.f;
        Pen fp(Col(0xE95A44), 2.f); fp.SetLineJoin(Gdiplus::LineJoinRound);
        GraphicsPath fld;
        fld.AddLine(ix - 11.f, iy - 7.5f, ix - 3.5f, iy - 7.5f); fld.AddLine(ix - 3.5f, iy - 7.5f, ix - 1.f, iy - 4.5f);
        fld.AddLine(ix - 1.f, iy - 4.5f, ix + 11.f, iy - 4.5f); fld.AddLine(ix + 11.f, iy - 4.5f, ix + 11.f, iy + 8.f);
        fld.AddLine(ix + 11.f, iy + 8.f, ix - 11.f, iy + 8.f); fld.CloseFigure(); g.DrawPath(&fp, &fld);
        DrawText(g, L"保存位置", FontOf(16.f, true), Col(0x332833), px + 82.f, y + 19.f, 220.f, 24.f);
        DrawText(g, L"录好的视频会保存在这里，也可以随时换一个文件夹", FontOf(12.2f), Col(0x927D83), px + 82.f, y + 46.f, pw - 250.f, 20.f);
        // auto-save chip
        FillRound(g, px + pw - 122.f, y + 24.f, 98.f, 28.f, 14.f, 0xE7F7F0);
        FillCircle(g, px + pw - 106.f, y + 38.f, 3.f, 0x1EA983);
        DrawText(g, L"自动记住", FontOf(11.5f, true), Col(0x168A68), px + pw - 97.f, y + 30.f, 70.f, 18.f);

        // path field
        float fx = px + 22.f, fy = y + 84.f, fw = pw - 44.f, fh = 42.f;
        FillRound(g, fx, fy, fw, fh, 12.f, 0xFFFCFA);
        StrokeRound(g, fx + 0.5f, fy + 0.5f, fw - 1.f, fh - 1.f, 12.f, 0xF0DFD5, 255, 1.1f);
        DrawText(g, cfg.outDir.empty() ? GetVideosDir() : cfg.outDir, FontOf(13.f), Col(0x51414A), fx + 16.f, fy + 11.f, fw - 32.f, 21.f, StringAlignmentNear, true);
        // small open-in-explorer glyph at right
        // actions
        bool hc = hover == L"SaveDirChange", ho = hover == L"SaveDirOpen";
        float by = y + 140.f, bh = 42.f, bw = 168.f;
        FillRoundGradient(g, fx, by, bw, bh, 13.f, hc ? 0xFF8B72 : 0xFF7C63, hc ? 0xFA6665 : 0xF45A5C);
        DrawTextC(g, L"更改保存文件夹", FontOf(13.5f, true), Col(0xFFFFFF), fx, by + 10.f, bw, 22.f);
        AddHit(L"SaveDirChange", fx, by, bw, bh);
        FillRound(g, fx + bw + 12.f, by, 132.f, bh, 13.f, ho ? 0xFFFFF5EE : 0xFFFFFF);
        StrokeRound(g, fx + bw + 12.5f, by + 0.5f, 131.f, bh - 1.f, 13.f, ho ? 0xFFBEA9 : 0xF2D8CA, 255, ho ? 1.5f : 1.2f);
        DrawTextC(g, L"打开文件夹", FontOf(13.5f, true), Col(0x7B6166), fx + bw + 12.f, by + 10.f, 132.f, 22.f);
        AddHit(L"SaveDirOpen", fx + bw + 12.f, by, 132.f, bh);
        DrawText(g, L"提示：视频文件名自动带日期时间，不会互相覆盖", FontOf(11.8f), Col(0xA89296), fx + bw + 162.f, by + 12.f, pw - 44.f - bw - 162.f - 8.f, 20.f, StringAlignmentNear, true);
    }

    // ----- card 2: global hotkeys -----
    {
        float y = 318.f, h = 240.f;
        FillRound(g, px, y + 2.f, pw, h, 20.f, 0x6E3B2E, 12);
        FillRound(g, px, y, pw, h, 20.f, 0xFFFFFF);
        StrokeRound(g, px + 0.5f, y + 0.5f, pw - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
        // keyboard icon tile
        FillRoundGradient(g, px + 22.f, y + 20.f, 46.f, 46.f, 14.f, 0xFFF0E6, 0xFFE0D3);
        Pen kp(Col(0xE95A44), 1.9f); kp.SetLineJoin(Gdiplus::LineJoinRound);
        GraphicsPath kb; AddRoundPath(kb, px + 33.f, y + 34.f, 24.f, 18.f, 4.f); g.DrawPath(&kp, &kb);
        SolidBrush kdot(Col(0xE95A44));
        for (int r = 0; r < 2; ++r) for (int c = 0; c < 4; ++c) {
            if (r == 1 && (c == 0 || c == 3)) continue;
            g.FillEllipse(&kdot, px + 37.f + c * 4.6f, y + 39.f + r * 5.f, 2.6f, 2.6f);
        }
        DrawText(g, L"全局快捷键", FontOf(16.f, true), Col(0x332833), px + 82.f, y + 19.f, 240.f, 24.f);
        DrawText(g, L"即使正在使用别的窗口，也能随时控制录制", FontOf(12.2f), Col(0x927D83), px + 82.f, y + 46.f, pw - 240.f, 20.f);
        DrawTextR(g, L"点击右侧“修改”后直接按新组合", FontOf(11.8f), Col(0xA89296), px + pw - 300.f, y + 47.f, 278.f, 19.f);

        bool awaitAny = awaitHotkey != 0;
        uint64_t now = GetTickCount64();
        for (int k = 0; k < 2; ++k) {
            float ry = y + 84.f + k * 58.f, rx = px + 24.f, rw = pw - 48.f, rh = 50.f;
            bool awaiting = awaitHotkey == (k + 1);
            bool hovRow = hover == (k == 0 ? L"HotkeyToggle" : L"HotkeyPause");
            if (awaiting) { FillRound(g, rx, ry, rw, rh, 14.f, 0xFFF1E8); StrokeRound(g, rx + 0.5f, ry + 0.5f, rw - 1.f, rh - 1.f, 14.f, 0xFF9A80, 255, 1.5f); }
            else { FillRound(g, rx, ry, rw, rh, 14.f, hovRow ? 0xFFFCF9 : 0xFFFCFA); StrokeRound(g, rx + 0.5f, ry + 0.5f, rw - 1.f, rh - 1.f, 14.f, 0xF2E4DB, 255, 1.1f); }
            // left badge circle
            float icx = rx + 27.f, icy = ry + 25.f;
            FillCircle(g, icx, icy, 15.f, awaiting ? 0xF65B4B : (k == 0 ? 0xFFE9DF : 0xFFF2D9));
            if (k == 0) FillCircle(g, icx, icy, 5.f, awaiting ? 0xFFFFFF : 0xEF5A45);
            else { FillRound(g, icx - 4.5f, icy - 5.5f, 3.2f, 11.f, 1.4f, awaiting ? 0xFFFFFF : 0xD99324); FillRound(g, icx + 1.3f, icy - 5.5f, 3.2f, 11.f, 1.4f, awaiting ? 0xFFFFFF : 0xD99324); }
            DrawText(g, k == 0 ? L"开始 / 停止录制" : L"暂停 / 继续录制", FontOf(14.f, true), Col(0x3D3038), rx + 54.f, ry + 8.f, 260.f, 21.f);
            DrawText(g, k == 0 ? L"按一下开始，录制中再按一下停止并保存" : L"录制中按一下暂停，再按一下继续", FontOf(11.6f), Col(0x9A858A), rx + 54.f, ry + 29.f, 330.f, 17.f);

            float btnW = 86.f, btnH = 34.f, btnX = rx + rw - 14.f - btnW, btnY = ry + 8.f;
            float capRight = btnX - 14.f;
            std::wstring key = k == 0 ? cfg.toggleKey : cfg.pauseKey;
            bool keyOk = k == 0 ? hotToggleOk : hotPauseOk;
            if (awaiting) {
                std::wstring wtxt = L"请按下新的快捷键…";
                float kw = 174.f;
                float kx = capRight - kw;
                BYTE pulse = (BYTE)(210.f + 30.f * sin((double)(now % 1200ull) / 1200.0 * 6.283185));
                FillRound(g, kx, ry + 9.f, kw, 32.f, 9.f, 0xFFFFFF);
                StrokeRound(g, kx + 0.5f, ry + 9.5f, kw - 1.f, 31.f, 9.f, 0xF65B4B, 255, 1.4f);
                DrawTextC(g, wtxt, FontOf(12.f, true), Col(0xD94B35, pulse), kx, ry + 16.f, kw, 19.f);
            } else {
                float kw = std::max(66.f, std::min(210.f, key.size() * 8.2f + 34.f));
                float kx = capRight - kw;
                FillRound(g, kx, ry + 9.f, kw, 32.f, 9.f, keyOk ? 0xFFFFFF : 0xFFF3F1);
                StrokeRound(g, kx + 0.5f, ry + 9.5f, kw - 1.f, 31.f, 9.f, keyOk ? 0xFFD1BD : 0xF4B4AC, 255, 1.1f);
                FillRound(g, kx + 2.f, ry + 34.f, kw - 4.f, 5.f, 3.f, keyOk ? 0xF6D9CC : 0xF4C9C1);
                DrawTextC(g, key, FontOf(12.5f, true, kNumFamily), keyOk ? Col(0xD44F38) : Col(0xC05A52), kx, ry + 16.f, kw, 19.f);
            }
            std::wstring bid = k == 0 ? L"HotkeyToggle" : L"HotkeyPause";
            bool hb = hover == bid;
            if (awaiting) {
                FillRound(g, btnX, btnY, btnW, btnH, 10.f, 0xFFE4DA, hb ? 255 : 220);
                DrawTextC(g, L"取消", FontOf(12.8f, true), Col(0xD34B36), btnX, btnY + 7.f, btnW, 20.f);
            } else {
                FillRound(g, btnX, btnY, btnW, btnH, 10.f, hb ? 0xFFFFF0E8 : 0xFFFFFF);
                StrokeRound(g, btnX + 0.5f, btnY + 0.5f, btnW - 1.f, btnH - 1.f, 10.f, hb ? 0xFFA68F : 0xF0D9D0, 255, hb ? 1.5f : 1.2f);
                DrawTextC(g, L"修改", FontOf(12.8f, true), Col(hb ? 0xD94C35 : 0x7B6166), btnX, btnY + 7.f, btnW, 20.f);
            }
            AddHit(bid, btnX, btnY, btnW, btnH);
        }
        std::wstring foot;
        uint32_t footCol = 0xA89296;
        if (awaitHotkey) { foot = L"请直接按下想用的按键组合（例如 Ctrl+Alt+R），按 Esc 取消；普通按键需要搭配修饰键"; footCol = 0xD6533B; }
        else if (!hotToggleOk || !hotPauseOk) { foot = !hotToggleOk ? L"开始/停止快捷键被占用或不可用，请点击“修改”换一个组合" : L"暂停/继续快捷键被占用或不可用，请点击“修改”换一个组合"; footCol = 0xCB6D1F; }
        else foot = L"当前两组快捷键都已生效，应用在后台运行时也有效";
        DrawText(g, foot, FontOf(11.8f, true), Col(footCol), px + 26.f, y + 209.f, pw - 52.f, 19.f, StringAlignmentNear, true);
    }

    // ----- card 3: about & maintenance -----
    {
        float y = 574.f, h = 188.f;
        FillRound(g, px, y + 2.f, pw, h, 20.f, 0x6E3B2E, 12);
        FillRound(g, px, y, pw, h, 20.f, 0xFFFFFF);
        StrokeRound(g, px + 0.5f, y + 0.5f, pw - 1.f, h - 1.f, 20.f, 0xF1E2D9, 255, 1.1f);
        FillRoundGradient(g, px + 22.f, y + 20.f, 46.f, 46.f, 14.f, 0xFFF0E6, 0xFFE0D3);
        // little fish glyph: circle + tail + eye
        float fx = px + 41.f, fy = y + 43.f;
        SolidBrush b(Col(0xEF604B));
        g.FillEllipse(&b, fx - 11.f, fy - 8.f, 21.f, 17.f);
        PointF tail[3] = { PointF(fx + 6.f, fy), PointF(fx + 15.f, fy - 7.f), PointF(fx + 15.f, fy + 7.f) };
        g.FillPolygon(&b, tail, 3);
        SolidBrush eye(Col(0xFFFFFF)); g.FillEllipse(&eye, fx - 6.5f, fy - 3.5f, 5.f, 5.f);
        SolidBrush pupil(Col(0x5B2E2A)); g.FillEllipse(&pupil, fx - 5.f, fy - 2.f, 2.8f, 2.8f);
        DrawText(g, L"关于大肥鱼录屏", FontOf(16.f, true), Col(0x332833), px + 82.f, y + 19.f, 260.f, 24.f);
        DrawText(g, L"版本 1.0.1  ·  FFmpeg 9.1-essentials 内核已内置", FontOf(12.2f), Col(0x927D83), px + 82.f, y + 46.f, pw - 200.f, 20.f);
        FillRound(g, px + 24.f, y + 84.f, pw - 48.f, 66.f, 14.f, 0xFFFCFA);
        StrokeRound(g, px + 24.5f, y + 84.5f, pw - 49.f, 65.f, 14.f, 0xF2E4DB, 255, 1.1f);
        DrawCircle(g, px + 46.f, y + 117.f, 10.f, 0xE5B09F, 255, 1.7f);
        Pen ip(Col(0xE5A08F), 1.9f); ip.SetStartCap(LineCapRound); ip.SetEndCap(LineCapRound);
        g.DrawLine(&ip, px + 46.f, y + 112.f, px + 46.f, y + 118.f); g.DrawLine(&ip, px + 46.f, y + 118.f, px + 50.f, y + 120.f);
        DrawText(g, L"绿色单文件，无需安装或联网下载组件", FontOf(12.8f, true), Col(0x5A4851), px + 70.f, y + 97.f, 380.f, 20.f);
        DrawText(g, L"设置与快捷键保存在用户配置目录的 settings.ini，下次打开自动沿用", FontOf(11.8f), Col(0x9A858A), px + 70.f, y + 119.f, 430.f, 19.f, StringAlignmentNear, true);
        // buttons right
        bool hr = hover == L"SettingsReset", hf = hover == L"SettingsOpenConfig";
        float bw = 152.f, bh = 40.f, by = y + 97.f;
        float bx2 = px + pw - 24.f - bw, bx1 = bx2 - 12.f - bw;
        FillRound(g, bx1, by, bw, bh, 12.f, hr ? 0xFFFFF0E8 : 0xFFFFFF);
        StrokeRound(g, bx1 + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, 12.f, hr ? 0xFFA68F : 0xF0D9D0, 255, hr ? 1.5f : 1.2f);
        DrawTextC(g, L"恢复默认设置", FontOf(13.f, true), Col(0x7B6166), bx1, by + 10.f, bw, 21.f);
        AddHit(L"SettingsReset", bx1, by, bw, bh);
        FillRound(g, bx2, by, bw, bh, 12.f, hf ? 0xFFFFF0E8 : 0xFFFFFF);
        StrokeRound(g, bx2 + 0.5f, by + 0.5f, bw - 1.f, bh - 1.f, 12.f, hf ? 0xFFA68F : 0xF0D9D0, 255, hf ? 1.5f : 1.2f);
        DrawTextC(g, L"打开配置位置", FontOf(13.f, true), Col(0x7B6166), bx2, by + 10.f, bw, 21.f);
        AddHit(L"SettingsOpenConfig", bx2, by, bw, bh);
        DrawText(g, L"大肥鱼录屏 · 简单、轻巧、本地录制不上传", FontOf(11.5f), Col(0xB39A9B), px + 24.f, y + 155.f + 4.f, pw - 48.f, 18.f, StringAlignmentCenter);
    }
}

// ===================== render, window plumbing, entrypoint =====================
void UiApp::PaintTo(HDC target) {
    if (!target || pw <= 0 || ph <= 0) return;
    hits.clear();
    HDC mem = CreateCompatibleDC(target);
    if (!mem) return;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pw;
    bi.bmiHeader.biHeight = -ph;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(target, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp) { DeleteDC(mem); return; }
    HGDIOBJ old = SelectObject(mem, bmp);
    {
        Graphics g(mem);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetCompositingQuality(Gdiplus::CompositingQualityHighQuality);
        g.ScaleTransform(scale, scale);
        // soft warm canvas
        {
            LinearGradientBrush bg(PointF(0.f, 0.f), PointF(0.f, kWinH), Col(0xFFF9F6), Col(0xFFF3ED));
            g.FillRectangle(&bg, 0.f, 0.f, kWinW, kWinH);
        }
        RenderSidebar(g);
        RenderHeader(g);
        if (tab == 1) RenderCompressPage(g);
        else if (tab == 2) RenderSettingsPage(g);
        else RenderRecordPage(g);
        RenderToast(g);
    }
    BitBlt(target, 0, 0, pw, ph, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
}
void UiApp::Render() {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    if (dc) PaintTo(dc);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK UiWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    UiApp* app = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = (CREATESTRUCTW*)lp;
        app = (UiApp*)cs->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)app);
        if (app) app->hwnd = h;
    } else app = (UiApp*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (!app) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: app->Render(); return 0;
    case WM_SIZE:
        app->pw = LOWORD(lp); app->ph = HIWORD(lp);
        if (app->pw > 0 && app->ph > 0) InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_TIMER:
        if (wp == 1) app->OnTimer();
        return 0;
    case WM_MOUSEMOVE: {
        float x = (float)(short)LOWORD(lp) / app->scale;
        float y = (float)(short)HIWORD(lp) / app->scale;
        app->OnMouseMove(x, y);
        return 0;
    }
    case WM_MOUSELEAVE:
        app->trackingMouse = false;
        if (!app->hover.empty()) { app->hover.clear(); InvalidateRect(h, nullptr, FALSE); }
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(h);
        app->OnClick((float)(short)LOWORD(lp) / app->scale, (float)(short)HIWORD(lp) / app->scale);
        return 0;
    case WM_RBUTTONUP:
        if (app->comboOpen) { app->comboOpen = false; app->hover.clear(); InvalidateRect(h, nullptr, FALSE); }
        else if (app->awaitHotkey) app->CancelHotkeyCapture();
        return 0;
    case WM_MOUSEWHEEL:
        if (app->comboOpen) {
            int delta = GET_WHEEL_DELTA_WPARAM(wp);
            int steps = delta / WHEEL_DELTA;
            int n = (int)app->windows.size();
            int maxScroll = std::max(0, n - 7);
            app->comboScroll = std::max(0, std::min(maxScroll, app->comboScroll - steps * 3));
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_KEYDOWN:
        app->OnKeyDown((UINT)wp, (lp & (1LL << 29)) != 0);
        return 0;
    case WM_CHAR:
        app->OnChar((wchar_t)wp);
        return 0;
    case WM_DROPFILES: {
        HDROP drop = (HDROP)wp;
        app->OnDrop(drop);
        DragFinish(drop);
        return 0;
    }
    case WM_HOTKEY: {
        if (wp == 0x5101) {
            RecState s = app->recSnap.state;
            bool busyNow = IsRecBusyState(app->recSnap.state) || app->rec.IsActive();
            if (busyNow) {
                if (s != RecState::Finalizing) app->rec.RequestStop();
            } else {
                if (app->tab != 0) { app->tab = 0; app->comboOpen = false; }
                app->CancelHotkeyCapture();
                app->StartRecording();
            }
            if (h) InvalidateRect(h, nullptr, FALSE);
        } else if (wp == 0x5102) {
            if (app->recSnap.state == RecState::Recording) app->rec.SetPaused(true);
            else if (app->recSnap.state == RecState::Paused) app->rec.SetPaused(false);
            if (h) InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        UINT nd = HIWORD(wp);
        if (nd >= 96) { app->dpi = nd; app->scale = (float)nd / 96.f; }
        RECT* sr = (RECT*)lp;
        if (sr) SetWindowPos(h, nullptr, sr->left, sr->top, sr->right - sr->left, sr->bottom - sr->top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE: app->OnClose(); return 0;
    case WM_DESTROY:
        KillTimer(h, 1);
        app->UnregisterHotkeys();
        app->hwnd = nullptr;
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

bool UiApp::Init(HINSTANCE hi, int nCmdShow) {
    hInst = hi;
    g_app = this;
    cfg = LoadConfig();
    // defensive normalization for hand-edited configuration files
    Config def{}; FillDefaultConfig(def);
    if (cfg.mode < 0 || cfg.mode > 2) cfg.mode = def.mode;
    if (cfg.format < 0 || cfg.format >= FormatCount()) cfg.format = def.format;
    if (cfg.quality < 0 || cfg.quality > 3) cfg.quality = def.quality;
    if (cfg.fps < 1 || cfg.fps > 120) cfg.fps = def.fps;
    if (cfg.durationSec < 0 || cfg.durationSec > 86400) cfg.durationSec = 0;
    { HotkeySpec t{}; if (!ParseHotkey(cfg.toggleKey, t) || !t.valid) cfg.toggleKey = def.toggleKey; }
    { HotkeySpec t{}; if (!ParseHotkey(cfg.pauseKey, t) || !t.valid) cfg.pauseKey = def.pauseKey; }
    if (CanonicalHotkey(cfg.toggleKey) == CanonicalHotkey(cfg.pauseKey)) { cfg.toggleKey = def.toggleKey; cfg.pauseKey = def.pauseKey; }
    if (cfg.outDir.empty()) cfg.outDir = GetVideosDir();
    if (cfg.mode == (int)RecMode::Region && cfg.region.valid && (cfg.region.w < 2 || cfg.region.h < 2)) cfg.region.valid = false;

    dpi = GetDpiForSystem();
    if (dpi < 72) dpi = 96;
    scale = (float)dpi / 96.f;

    HINSTANCE inst = hi;
    hIconBig = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    hIconSmall = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    HICON brand = (HICON)LoadImageW(inst, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 96, 96, LR_DEFAULTCOLOR);
    if (brand) {
        Bitmap* b = Bitmap::FromHICON(brand);
        if (b && b->GetLastStatus() == Gdiplus::Ok) iconBmp.reset(b); else delete b;
        DestroyIcon(brand);
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = UiWndProc;
    wc.hInstance = inst;
    wc.hIcon = hIconBig;
    wc.hIconSm = hIconSmall;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"DaFeiYuRecorderMain";
    if (!RegisterClassExW(&wc)) {
        if (GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
    }

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    int cw = (int)llround(kWinW * scale), ch = (int)llround(kWinH * scale);
    RECT wr{ 0, 0, cw, ch };
    typedef BOOL(WINAPI* AdjustForDpiFn)(LPRECT, DWORD, BOOL, DWORD, UINT);
    HMODULE u32 = GetModuleHandleW(L"user32.dll");
    auto adjustDpi = (AdjustForDpiFn)GetProcAddress(u32, "AdjustWindowRectExForDpi");
    if (adjustDpi) adjustDpi(&wr, style, FALSE, 0, dpi);
    else AdjustWindowRectEx(&wr, style, FALSE, 0);
    int winW = wr.right - wr.left, winH = wr.bottom - wr.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    if (sx < 0) sx = 0; if (sy < 0) sy = 0;

    hwnd = CreateWindowExW(0, wc.lpszClassName, L"大肥鱼录屏", style, sx, sy, winW, winH, nullptr, nullptr, inst, this);
    if (!hwnd) return false;

    UINT wdpi = GetDpiForWindow(hwnd);
    if (wdpi >= 72 && wdpi != dpi) {
        dpi = wdpi; scale = (float)dpi / 96.f;
        RECT r{}; GetWindowRect(hwnd, &r);
        RECT cr{ 0, 0, (int)llround(kWinW * scale), (int)llround(kWinH * scale) };
        if (adjustDpi) adjustDpi(&cr, style, FALSE, 0, dpi); else AdjustWindowRectEx(&cr, style, FALSE, 0);
        SetWindowPos(hwnd, nullptr, r.left, r.top, cr.right - cr.left, cr.bottom - cr.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    // center inside the primary monitor work area
    HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    if (mon && GetMonitorInfoW(mon, &mi)) {
        RECT r{}; GetWindowRect(hwnd, &r);
        int ww = r.right - r.left, wh = r.bottom - r.top;
        int nx = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - ww) / 2;
        int ny = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - wh) / 2;
        SetWindowPos(hwnd, nullptr, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    // native title bar tint (Windows 11; harmless failure on older builds)
    {
        COLORREF capCol = RGB(255, 247, 243);
        DwmSetWindowAttribute(hwnd, 35 /*DWMWA_CAPTION_COLOR*/, &capCol, sizeof(capCol));
        COLORREF textCol = RGB(45, 37, 48);
        DwmSetWindowAttribute(hwnd, 36 /*DWMWA_TEXT_COLOR*/, &textCol, sizeof(textCol));
        COLORREF borderCol = RGB(242, 226, 215);
        DwmSetWindowAttribute(hwnd, 34 /*DWMWA_BORDER_COLOR*/, &borderCol, sizeof(borderCol));
    }
    RECT cr{}; GetClientRect(hwnd, &cr); pw = cr.right - cr.left; ph = cr.bottom - cr.top;
    SendMessageW(hwnd, WM_SETICON, ICON_BIG, (LPARAM)hIconBig);
    SendMessageW(hwnd, WM_SETICON, ICON_SMALL, (LPARAM)hIconSmall);
    DragAcceptFiles(hwnd, TRUE);

    RefreshWindows();
    RegisterHotkeys();
    SetTimer(hwnd, 1, 33, nullptr);
    ShowWindow(hwnd, nCmdShow == SW_SHOWMINIMIZED ? SW_SHOWNORMAL : nCmdShow);
    UpdateWindow(hwnd);
    return true;
}

int UiApp::Run(HINSTANCE hi, int nCmdShow) {
    if (!Init(hi, nCmdShow)) return 1;
    MSG m{};
    while (true) {
        BOOL r = GetMessageW(&m, nullptr, 0, 0);
        if (r <= 0) break;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    // Be defensive: never destroy the UI while background workers still point at members.
    if (rec.IsActive()) { rec.RequestStop(); rec.WaitForFinished(); }
    if (comp.IsActive()) { comp.Cancel(); comp.WaitForFinished(); }
    Cleanup();
    return (int)m.wParam;
}

void UiApp::Cleanup() {
    UnregisterHotkeys();
    if (hwnd) { KillTimer(hwnd, 1); hwnd = nullptr; }
    iconBmp.reset();
    fonts.clear();
    if (hIconBig) { DestroyIcon(hIconBig); hIconBig = nullptr; }
    if (hIconSmall) { DestroyIcon(hIconSmall); hIconSmall = nullptr; }
    if (g_app == this) g_app = nullptr;
}

int RunGuiApp(HINSTANCE hInstance, int nCmdShow) {
    ULONG_PTR gdiToken = 0;
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiToken, &input, nullptr) != Gdiplus::Ok) return 1;
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool didCo = SUCCEEDED(hrCo);
    int rc = 1;
    {
        UiApp app;
        rc = app.Run(hInstance, nCmdShow);
    }
    if (didCo) CoUninitialize();
    Gdiplus::GdiplusShutdown(gdiToken);
    return rc;
}

// ===================== built-in GUI self test (hidden developer tool) =====================
static bool GetPngEncoderClsid(CLSID& out) {
    UINT num = 0, size = 0; Gdiplus::GetImageEncodersSize(&num, &size);
    if (!size) return false;
    std::vector<BYTE> buf(size);
    auto* info = (Gdiplus::ImageCodecInfo*)buf.data();
    if (Gdiplus::GetImageEncoders(num, size, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) if (wcscmp(info[i].MimeType, L"image/png") == 0) { out = info[i].Clsid; return true; }
    return false;
}
static bool SaveUiFrame(UiApp& app, const std::wstring& path) {
    int w = app.pw, h = app.ph;
    if (w <= 0 || h <= 0) return false;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    if (!mem) { ReleaseDC(nullptr, screen); return false; }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    bool ok = false;
    if (dib) {
        HGDIOBJ old = SelectObject(mem, dib);
        app.PaintTo(mem);
        Gdiplus::Bitmap out(w, h, w * 4, PixelFormat32bppRGB, (BYTE*)bits);
        static CLSID pngEncoder{}; static bool gotPng = GetPngEncoderClsid(pngEncoder);
        ok = gotPng && out.GetLastStatus() == Gdiplus::Ok && out.Save(path.c_str(), &pngEncoder, nullptr) == Gdiplus::Ok;
        SelectObject(mem, old);
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return ok;
}

int RunGuiSelfTest(HINSTANCE hInstance, const std::wstring& dir) {
    EnsureDirectory(dir);
    std::wstring logPath = JoinPath(dir, L"gui_selftest.log");
    HANDLE logFile = CreateFileW(logPath.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    auto Log = [&](const std::wstring& s) {
        if (logFile == INVALID_HANDLE_VALUE) return;
        std::string line = WideToUtf8(s) + "\r\n";
        DWORD wr = 0; WriteFile(logFile, line.data(), (DWORD)line.size(), &wr, nullptr);
    };
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput gsi;
    if (Gdiplus::GdiplusStartup(&token, &gsi, nullptr) != Gdiplus::Ok) { CloseHandle(logFile); return 1; }
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool com = SUCCEEDED(hr);
    int rc = 0;
    {
        UiApp app;
        if (!app.Init(hInstance, SW_HIDE)) {
            Log(L"FAIL init"); rc = 1;
        } else {
            Log(WFormat(L"INIT client=%dx%d scale=%.2f windows=%d hotToggleOk=%d hotPauseOk=%d", app.pw, app.ph, app.scale, (int)app.windows.size(), app.hotToggleOk ? 1 : 0, app.hotPauseOk ? 1 : 0));
            // Start from clean, predictable, video-only state in an isolated output folder. No SaveCfg is needed until recording starts.
            app.toastVisible = false; app.toastUntil = 0;
            app.cfg.mode = (int)RecMode::Fullscreen;
            app.cfg.format = (int)VideoFormat::MP4;
            app.cfg.fps = 30; app.cfg.quality = 1; app.cfg.durationSec = 0;
            wchar_t audioEnv[8]{}; bool testAudio = GetEnvironmentVariableW(L"DFYREC_SELFTEST_AUDIO", audioEnv, 8) > 0 && audioEnv[0] == L'1';
            app.cfg.sysAudio = testAudio; app.cfg.mic = false;
            app.cfg.outDir = dir;
            app.tab = 0;
            auto Snap = [&](const wchar_t* name) {
                bool ok = SaveUiFrame(app, JoinPath(dir, name));
                Log(WFormat(L"SNAP %s %s hits=%d", name, ok ? L"ok" : L"FAIL", (int)app.hits.size()));
                if (!ok) rc = 2;
            };
            auto HitCenter = [&](const std::wstring& id, float& x, float& y) -> bool {
                for (auto it = app.hits.rbegin(); it != app.hits.rend(); ++it) {
                    if (it->id == id) { x = it->x + it->w * 0.5f; y = it->y + it->h * 0.5f; return true; }
                }
                return false;
            };

            Snap(L"01_record_idle.png");
            float cx = 0, cy = 0;
            bool hitMain = HitCenter(L"RecordMain", cx, cy);
            Log(WFormat(L"HIT RecordMain=%d center=(%.1f,%.1f)", hitMain ? 1 : 0, cx, cy));
            app.OnCommand(L"WindowCombo");
            Snap(L"02_record_combo.png");
            app.comboOpen = false;
            app.OnCommand(L"NavCompress"); Snap(L"03_compress_empty.png");
            app.OnCommand(L"NavSettings"); Snap(L"04_settings.png");
            app.OnCommand(L"HotkeyToggle"); Snap(L"05_settings_capture_hotkey.png");
            Log(WFormat(L"HOTKEY capturing=%d toggle=%s pause=%s", app.awaitHotkey, app.cfg.toggleKey.c_str(), app.cfg.pauseKey.c_str()));
            app.CancelHotkeyCapture();
            app.OnCommand(L"NavRecord");
            Snap(L"06_record_ready_for_start.png");

            // Real GUI-driven recording with pause/resume/manual stop.
            bool started = HitCenter(L"RecordMain", cx, cy);
            if (started) { Log(WFormat(L"CLICK RecordMain at %.1f,%.1f via HitTest=%s", cx, cy, app.HitTest(cx, cy).c_str())); app.OnClick(cx, cy); }
            else { Log(L"FAIL RecordMain hit missing"); rc = 3; }
            uint64_t t0 = GetTickCount64();
            bool sawRec = false, sawBusyShot = false, paused = false, resumed = false;
            double pausedAt = 0; bool shotPaused = false, shotResumed = false;
            uint64_t resumeTick = 0; uint64_t pauseTick = 0;
            bool stopSent = false; uint64_t stopTick = 0;
            while (started && GetTickCount64() - t0 < 45000) {
                app.OnTimer();
                RecState st = app.recSnap.state;
                uint64_t now = GetTickCount64();
                if (st == RecState::Recording) {
                    if (!sawRec) { sawRec = true; Log(WFormat(L"STATE Recording prepareMs=%llu", (unsigned long long)(now - t0))); }
                    if (!sawBusyShot && app.recSnap.elapsedSec > 1.2) { sawBusyShot = true; Snap(L"07_record_busy.png"); Log(WFormat(L"BUSY elapsed=%.2f frames=%llu bytes=%llu", app.recSnap.elapsedSec, (unsigned long long)app.recSnap.frames, (unsigned long long)app.recSnap.fileBytes)); }
                    if (!paused && app.recSnap.elapsedSec > 1.7) {
                        float px = 0, py = 0; if (HitCenter(L"PauseBtn", px, py)) app.OnClick(px, py); else app.OnCommand(L"PauseBtn");
                        paused = true; pauseTick = now;
                    }
                    if (resumed && app.recSnap.elapsedSec > pausedAt + 0.8 && !stopSent) {
                        float sx = 0, sy = 0; if (HitCenter(L"StopBtn", sx, sy)) { Log(WFormat(L"CLICK StopBtn at %.1f,%.1f", sx, sy)); app.OnClick(sx, sy); } else app.OnCommand(L"StopBtn");
                        stopSent = true; stopTick = now;
                    }
                } else if (st == RecState::Paused) {
                    if (!shotPaused) {
                        if (now - pauseTick > 250) {
                            shotPaused = true; pausedAt = app.recSnap.elapsedSec; Snap(L"08_record_paused.png");
                            Log(WFormat(L"PAUSED elapsed=%.3f frames=%llu pauseLatencyMs=%llu", pausedAt, (unsigned long long)app.recSnap.frames, (unsigned long long)(now - pauseTick)));
                        }
                    } else if (now - pauseTick > 950 && !resumed) {
                        Log(WFormat(L"PAUSE_HOLD elapsed=%.3f delta=%.3f frames=%llu", app.recSnap.elapsedSec, app.recSnap.elapsedSec - pausedAt, (unsigned long long)app.recSnap.frames));
                        float px = 0, py = 0; if (HitCenter(L"PauseBtn", px, py)) app.OnClick(px, py); else app.OnCommand(L"PauseBtn");
                        resumed = true; resumeTick = now;
                    }
                } else if (st == RecState::Completed || st == RecState::Failed || st == RecState::Cancelled) {
                    if (!shotResumed) {
                        shotResumed = true;
                        Log(WFormat(L"REC_RESULT state=%d reason=%d elapsed=%.3f frames=%llu bytes=%llu width=%d height=%d audio=%d out=%s msg=%s", (int)st, (int)app.recSnap.reason, app.recSnap.elapsedSec, (unsigned long long)app.recSnap.frames, (unsigned long long)app.recSnap.fileBytes, app.recSnap.width, app.recSnap.height, app.recSnap.audioEnabled ? 1 : 0, app.recSnap.outPath.c_str(), app.recSnap.message.c_str()));
                        if (st != RecState::Completed) rc = 4;
                        Log(WFormat(L"REC_FILE exists=%d actualBytes=%llu", FileExists(app.recSnap.outPath) ? 1 : 0, (unsigned long long)GetFileSizeU64(app.recSnap.outPath)));
                        Snap(L"09_record_result.png");
                    }
                    if (!app.rec.IsActive()) break;
                }
                if (now - t0 > 40000 && !stopSent) { app.OnCommand(L"StopBtn"); stopSent = true; stopTick = now; }
                Sleep(40);
            }
            if (!shotResumed) { Log(WFormat(L"FAIL recording did not finish state=%d", (int)app.recSnap.state)); rc = 4; }

            // Real GUI-driven compression of the freshly recorded file.
            if (rc == 0) {
                std::wstring video = app.recSnap.outPath;
                app.OnCommand(L"NavCompress");
                SetCompInputFromPath(&app, video);
                app.compPreset = 1;
                Snap(L"10_compress_selected.png");
                float x = 0, y = 0;
                if (HitCenter(L"CompStart", x, y)) { Log(WFormat(L"CLICK CompStart at %.1f,%.1f", x, y)); app.OnClick(x, y); } else { Log(L"FAIL CompStart missing"); rc = 5; }
                t0 = GetTickCount64(); bool busyShot = false, doneShot = false;
                while (GetTickCount64() - t0 < 90000 && rc == 0) {
                    app.OnTimer();
                    CompressState st = app.compSnap.state;
                    if (!busyShot && st == CompressState::Running && app.compSnap.progress > 2.0) { busyShot = true; Snap(L"11_compress_busy.png"); Log(WFormat(L"COMP_BUSY progress=%.1f speed=%.2f elapsed=%.2f dims=%dx%d duration=%.2f", app.compSnap.progress, app.compSnap.speed, app.compSnap.elapsedSec, app.compSnap.srcW, app.compSnap.srcH, app.compSnap.durationSec)); }
                    if (st == CompressState::Completed || st == CompressState::Failed || st == CompressState::Cancelled) {
                        if (!doneShot) {
                            doneShot = true;
                            Log(WFormat(L"COMP_RESULT state=%d progress=%.1f speed=%.2f elapsed=%.3f inBytes=%llu outBytes=%llu output=%s msg=%s", (int)st, app.compSnap.progress, app.compSnap.speed, app.compSnap.elapsedSec, (unsigned long long)app.compSnap.inBytes, (unsigned long long)app.compSnap.outBytes, app.compSnap.output.c_str(), app.compSnap.message.c_str()));
                            Log(WFormat(L"COMP_FILE exists=%d actualBytes=%llu", FileExists(app.compSnap.output) ? 1 : 0, (unsigned long long)GetFileSizeU64(app.compSnap.output)));
                            if (st != CompressState::Completed) rc = 6;
                            Snap(L"12_compress_done.png");
                        }
                        if (!app.comp.IsActive()) break;
                    }
                    Sleep(45);
                }
                if (!doneShot) { Log(WFormat(L"FAIL compress timeout state=%d", (int)app.compSnap.state)); rc = 6; }
            }
            app.OnClose();
            app.Cleanup();
            Log(WFormat(L"SELFTEST rc=%d", rc));
        }
    }
    if (com) CoUninitialize();
    Gdiplus::GdiplusShutdown(token);
    if (logFile != INVALID_HANDLE_VALUE) CloseHandle(logFile);
    return rc;
}
