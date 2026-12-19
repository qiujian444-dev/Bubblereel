#include "capture.h"
#include <dwmapi.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>

#pragma comment(lib, "dwmapi.lib")

std::wstring GetWindowTitleText(HWND hwnd) {
    int len = GetWindowTextLengthW(hwnd);
    std::wstring s(len + 1, L'\0');
    int n = GetWindowTextW(hwnd, s.data(), len + 1);
    s.resize(n > 0 ? n : 0);
    return s;
}

std::wstring GetWindowClassText(HWND hwnd) {
    wchar_t buf[256] = {};
    int n = GetClassNameW(hwnd, buf, 255);
    return std::wstring(buf, n > 0 ? n : 0);
}

std::vector<WindowInfo> EnumerateWindows(DWORD excludePid) {
    struct Ctx { std::vector<WindowInfo>* out; DWORD excludePid; } ctx{ new std::vector<WindowInfo>(), excludePid };
    std::unique_ptr<std::vector<WindowInfo>> holder(ctx.out);
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        Ctx* c = (Ctx*)lp;
        if (!IsWindowVisible(hwnd)) return TRUE;
        if (IsIconic(hwnd)) { /* still list minimized windows, flagged */ }
        DWORD pid = 0; GetWindowThreadProcessId(hwnd, &pid);
        if (pid == c->excludePid) return TRUE;
        LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((ex & WS_EX_TOOLWINDOW) && !(ex & WS_EX_APPWINDOW)) return TRUE;
        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked != 0) return TRUE;
        std::wstring title = GetWindowTitleText(hwnd);
        if (title.empty()) return TRUE;
        std::wstring cls = GetWindowClassText(hwnd);
        if (cls == L"Progman" || cls == L"WorkerW" || cls == L"Shell_TrayWnd" || cls == L"Shell_SecondaryTrayWnd") return TRUE;
        WindowInfo wi;
        wi.hwnd = hwnd; wi.title = title; wi.className = cls; wi.pid = pid; wi.minimized = IsIconic(hwnd) != FALSE;
        c->out->push_back(wi);
        return TRUE;
    }, (LPARAM)&ctx);
    return *ctx.out;
}

static std::wstring LowerOf(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }

HWND FindWindowByTitle(const std::wstring& query, std::wstring* matchedTitle, bool* ambiguous) {
    if (matchedTitle) matchedTitle->clear();
    if (ambiguous) *ambiguous = false;
    std::wstring q = LowerOf(TrimWs(query));
    if (q.empty()) return nullptr;
    auto wins = EnumerateWindows(0);
    std::vector<WindowInfo> exact, partial;
    for (auto& w : wins) {
        std::wstring t = LowerOf(w.title);
        if (t == q) exact.push_back(w);
        else if (t.find(q) != std::wstring::npos) partial.push_back(w);
    }
    auto pick = [&](std::vector<WindowInfo>& v) -> HWND {
        if (v.empty()) return nullptr;
        for (auto& w : v) if (!w.minimized) {
            if (matchedTitle) *matchedTitle = w.title;
            if (ambiguous) *ambiguous = v.size() > 1;
            return w.hwnd;
        }
        if (matchedTitle) *matchedTitle = v[0].title;
        if (ambiguous) *ambiguous = v.size() > 1;
        return v[0].hwnd;
    };
    if (!exact.empty()) return pick(exact);
    return pick(partial);
}

bool ParseHwndText(const std::wstring& text, HWND& out) {
    std::wstring t = TrimWs(text);
    if (t.empty()) return false;
    wchar_t* end = nullptr;
    unsigned long long v = wcstoull(t.c_str(), &end, 0);
    if (!end || *end != 0 || v == 0) return false;
    out = (HWND)(uintptr_t)v;
    return IsWindow(out) != FALSE;
}

bool GetWindowCaptureSize(HWND hwnd, int& w, int& h) {
    w = h = 0;
    if (!hwnd || !IsWindow(hwnd)) return false;
    RECT rc{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
        if (!GetWindowRect(hwnd, &rc)) return false;
    }
    w = rc.right - rc.left; h = rc.bottom - rc.top;
    return w > 0 && h > 0;
}

// ---------------- GDI area capture ----------------
bool GdiCapture::Start(std::wstring& err) {
    Stop();
    m_w = m_rect.right - m_rect.left;
    m_h = m_rect.bottom - m_rect.top;
    if (m_w < 2 || m_h < 2) { err = L"录制区域太小（至少 2×2 像素）"; return false; }
    m_screenDC = GetDC(nullptr);
    if (!m_screenDC) { err = L"无法访问屏幕设备上下文"; return false; }
    m_memDC = CreateCompatibleDC(m_screenDC);
    if (!m_memDC) { err = L"无法创建内存设备上下文"; Stop(); return false; }
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = m_w;
    bmi.bmiHeader.biHeight = -m_h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    m_dib = CreateDIBSection(m_screenDC, &bmi, DIB_RGB_COLORS, (void**)&m_bits, nullptr, 0);
    if (!m_dib || !m_bits) { err = L"无法创建抓屏缓冲区"; Stop(); return false; }
    m_old = SelectObject(m_memDC, m_dib);
    return true;
}

bool GdiCapture::Acquire(std::vector<uint8_t>& bgra, std::wstring& err) {
    if (!m_memDC || !m_bits) { err = L"抓屏尚未初始化"; return false; }
    // SRCCOPY only: CAPTUREBLT additionally flattens layered windows and is slower.
    if (!BitBlt(m_memDC, 0, 0, m_w, m_h, m_screenDC, m_rect.left, m_rect.top, SRCCOPY)) {
        err = L"屏幕抓取失败：" + GetLastErrorText(GetLastError());
        return false;
    }
    // Draw the cursor on top (only when it lies inside the captured rectangle).
    CURSORINFO ci{ sizeof(CURSORINFO) };
    if (GetCursorInfo(&ci) && (ci.flags & CURSOR_SHOWING) && ci.hCursor) {
        ICONINFO ii{};
        if (GetIconInfo(ci.hCursor, &ii)) {
            int cx = ci.ptScreenPos.x - m_rect.left - (int)ii.xHotspot;
            int cy = ci.ptScreenPos.y - m_rect.top - (int)ii.yHotspot;
            if (cx > -64 && cy > -64 && cx < m_w + 64 && cy < m_h + 64) {
                DrawIconEx(m_memDC, cx, cy, ci.hCursor, 0, 0, 0, nullptr, DI_NORMAL);
            }
            if (ii.hbmMask) DeleteObject(ii.hbmMask);
            if (ii.hbmColor) DeleteObject(ii.hbmColor);
        }
    }
    GdiFlush();
    size_t bytes = (size_t)m_w * m_h * 4;
    bgra.resize(bytes);
    memcpy(bgra.data(), m_bits, bytes);
    return true;
}

void GdiCapture::Stop() {
    if (m_memDC) {
        if (m_old) { SelectObject(m_memDC, m_old); m_old = nullptr; }
        DeleteDC(m_memDC); m_memDC = nullptr;
    }
    if (m_dib) { DeleteObject(m_dib); m_dib = nullptr; }
    if (m_screenDC) { ReleaseDC(nullptr, m_screenDC); m_screenDC = nullptr; }
    m_bits = nullptr;
}

// ---------------- WGC window capture ----------------
struct WgcCapture::Impl {
    winrt::Windows::Graphics::Capture::GraphicsCaptureItem item{ nullptr };
    winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool pool{ nullptr };
    winrt::Windows::Graphics::Capture::GraphicsCaptureSession session{ nullptr };
    winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice winrtDevice{ nullptr };
    winrt::com_ptr<ID3D11Device> device;
    winrt::com_ptr<ID3D11DeviceContext> context;
    winrt::com_ptr<ID3D11Texture2D> staging;
};

WgcCapture::WgcCapture(HWND hwnd) : m_hwnd(hwnd) {}
WgcCapture::WgcCapture(HMONITOR monitor, RECT crop) : m_monitor(monitor) {
    MONITORINFO mi{ sizeof(mi) };
    if (GetMonitorInfoW(monitor, &mi)) {
        m_cropX = crop.left - mi.rcMonitor.left;
        m_cropY = crop.top - mi.rcMonitor.top;
        m_w = crop.right - crop.left;
        m_h = crop.bottom - crop.top;
    }
}

static std::wstring HrText(const wchar_t* what, HRESULT hr) {
    return std::wstring(what) + L" (" + WFormat(L"0x%08X", (unsigned)hr) + L")";
}

bool WgcCapture::Start(std::wstring& err) {
    Stop();
    m_impl.reset(new Impl());
    try {
        const bool monitorMode = m_monitor != nullptr;
        if (!monitorMode) {
            if (!m_hwnd || !IsWindow(m_hwnd)) { err = L"目标窗口不存在或已关闭"; return false; }
            if (IsIconic(m_hwnd)) { err = L"目标窗口处于最小化状态，无法捕获。请先将窗口恢复到屏幕上（可以被其他窗口遮挡）。"; return false; }
        }
        if (!winrt::Windows::Graphics::Capture::GraphicsCaptureSession::IsSupported()) {
            err = L"当前系统不支持 Windows.Graphics.Capture（需要 Windows 10 1803 及以上）";
            return false;
        }
        const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 3, D3D11_SDK_VERSION, m_impl->device.put(), nullptr, m_impl->context.put());
        if (FAILED(hr)) {
            hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 3, D3D11_SDK_VERSION, m_impl->device.put(), nullptr, m_impl->context.put());
        }
        if (FAILED(hr) || !m_impl->device) { err = HrText(L"无法创建 Direct3D 11 设备", hr); return false; }
        winrt::com_ptr<IDXGIDevice> dxgi = m_impl->device.as<IDXGIDevice>();
        winrt::com_ptr<IInspectable> inspectable;
        hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put());
        if (FAILED(hr)) { err = HrText(L"无法创建 WinRT Direct3D 设备", hr); return false; }
        m_impl->winrtDevice = inspectable.as<winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice>();

        auto interop = winrt::get_activation_factory<winrt::Windows::Graphics::Capture::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        if (monitorMode) hr = interop->CreateForMonitor(m_monitor, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(), winrt::put_abi(m_impl->item));
        else hr = interop->CreateForWindow(m_hwnd, winrt::guid_of<winrt::Windows::Graphics::Capture::GraphicsCaptureItem>(), winrt::put_abi(m_impl->item));
        if (FAILED(hr) || !m_impl->item) { err = HrText(monitorMode ? L"无法为该显示器创建捕获项" : L"无法为该窗口创建捕获项", hr); return false; }
        auto size = m_impl->item.Size();
        m_srcW = size.Width; m_srcH = size.Height;
        if (!monitorMode) {
            if (IsIconic(m_hwnd)) { err = L"目标窗口处于最小化状态，无法捕获"; return false; }
            RECT wr{}; GetWindowRect(m_hwnd, &wr);
            m_winW = wr.right - wr.left; m_winH = wr.bottom - wr.top;
        }
        if (monitorMode) {
            if (m_w < 2 || m_h < 2 || m_cropX < 0 || m_cropY < 0 || m_cropX + m_w > m_srcW || m_cropY + m_h > m_srcH) {
                err = L"所选区域超出显示器捕获范围"; return false;
            }
        } else {
            m_cropX = 0; m_cropY = 0; m_w = m_srcW; m_h = m_srcH;
            if (m_w < 2 || m_h < 2) { err = L"目标窗口尺寸无效（可能已最小化）"; return false; }
        }
        m_impl->pool = winrt::Windows::Graphics::Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(
            m_impl->winrtDevice,
            winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
            3, size);
        m_impl->session = m_impl->pool.CreateCaptureSession(m_impl->item);
        try { m_impl->session.IsCursorCaptureEnabled(true); } catch (...) {}
        try { m_impl->session.IsBorderRequired(false); } catch (...) {}
        m_impl->session.StartCapture();
        return true;
    } catch (const winrt::hresult_error& e) {
        err = WFormat(L"启动窗口捕获失败：0x%08X %s", (unsigned)e.code().value, e.message().c_str());
        Stop();
        return false;
    } catch (const std::exception& e) {
        err = L"启动窗口捕获失败：" + Utf8ToWide(e.what());
        Stop();
        return false;
    }
}

bool WgcCapture::Acquire(std::vector<uint8_t>& bgra, std::wstring& err) {
    if (!m_impl || !m_impl->pool) { err = L"窗口捕获尚未初始化"; return false; }
    if (m_hwnd && !m_monitor) {
        // WGC's frame pool does not resize itself. Detect layout changes from the window
        // bounds every tick, including while the pool is stalled awaiting Recreate.
        if (!IsWindow(m_hwnd)) return false;
        if (IsIconic(m_hwnd)) return false;
        RECT wr{};
        if (GetWindowRect(m_hwnd, &wr) && (wr.right - wr.left != m_winW || wr.bottom - wr.top != m_winH)) {
            m_resized = true; err = L"目标窗口尺寸已改变，录制已自动结束"; return false;
        }
    }
    try {
        winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame{ nullptr };
        try { frame = m_impl->pool.TryGetNextFrame(); } catch (...) { frame = nullptr; }
        if (!frame) return false;
        // If several compositor frames queued up, always return the freshest one.
        // Returning the oldest would replay stale motion after a brief scheduling delay.
        for (int drain = 0; drain < 7; ++drain) {
            winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame newer{ nullptr };
            try { newer = m_impl->pool.TryGetNextFrame(); } catch (...) { break; }
            if (!newer) break;
            frame = newer;
        }
        struct FrameGuard { winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame f; ~FrameGuard() { try { if (f) f.Close(); } catch (...) {} } } guard{ frame };
        auto access = frame.Surface().as<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        ID3D11Texture2D* rawTex = nullptr;
        winrt::check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&rawTex)));
        winrt::com_ptr<ID3D11Texture2D> tex;
        tex.attach(rawTex);
        D3D11_TEXTURE2D_DESC td{};
        tex->GetDesc(&td);
        if ((int)td.Width != m_srcW || (int)td.Height != m_srcH) { m_resized = true; err = L"目标窗口尺寸已改变，录制已自动结束"; return false; }
        if (!m_impl->staging) {
            D3D11_TEXTURE2D_DESC sd{};
            sd.Width = (UINT)m_srcW; sd.Height = (UINT)m_srcH; sd.MipLevels = 1; sd.ArraySize = 1;
            sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM; sd.SampleDesc.Count = 1;
            sd.Usage = D3D11_USAGE_STAGING; sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            HRESULT hr = m_impl->device->CreateTexture2D(&sd, nullptr, m_impl->staging.put());
            if (FAILED(hr)) { err = HrText(L"无法创建帧读取缓冲区", hr); return false; }
        }
        m_impl->context->CopyResource(m_impl->staging.get(), tex.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        HRESULT hr = m_impl->context->Map(m_impl->staging.get(), 0, D3D11_MAP_READ, 0, &mapped);
        if (FAILED(hr)) { err = HrText(L"无法读取捕获帧", hr); return false; }
        size_t rowBytes = (size_t)m_w * 4;
        bgra.resize(rowBytes * (size_t)m_h);
        const uint8_t* src = (const uint8_t*)mapped.pData;
        for (int y = 0; y < m_h; ++y) {
            const uint8_t* row = src + (size_t)(m_cropY + y) * mapped.RowPitch + (size_t)m_cropX * 4;
            memcpy(bgra.data() + (size_t)y * rowBytes, row, rowBytes);
        }
        m_impl->context->Unmap(m_impl->staging.get(), 0);
        return true;
    } catch (const winrt::hresult_error& e) {
        err = WFormat(L"读取窗口画面失败：0x%08X %s", (unsigned)e.code().value, e.message().c_str());
        return false;
    } catch (const std::exception& e) {
        err = L"读取窗口画面失败：" + Utf8ToWide(e.what());
        return false;
    }
}

void WgcCapture::DiscardPending() {
    if (!m_impl || !m_impl->pool) return;
    for (int i = 0; i < 8; ++i) {
        try {
            auto f = m_impl->pool.TryGetNextFrame();
            if (!f) break;
            f.Close();
        } catch (...) { break; }
    }
}

WgcCapture::~WgcCapture() { Stop(); }

void WgcCapture::Stop() {
    if (!m_impl) return;
    try { if (m_impl->session) m_impl->session.Close(); } catch (...) {}
    try { if (m_impl->pool) m_impl->pool.Close(); } catch (...) {}
    m_impl->session = nullptr; m_impl->pool = nullptr; m_impl->item = nullptr;
    m_impl->staging = nullptr; m_impl->context = nullptr; m_impl->device = nullptr; m_impl->winrtDevice = nullptr;
    m_impl.reset();
}
