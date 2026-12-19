#pragma once
#include "common.h"

struct WindowInfo {
    HWND hwnd = nullptr;
    std::wstring title;
    std::wstring className;
    DWORD pid = 0;
    bool minimized = false;
};

std::vector<WindowInfo> EnumerateWindows(DWORD excludePid = 0);
std::wstring GetWindowTitleText(HWND hwnd);
std::wstring GetWindowClassText(HWND hwnd);
HWND FindWindowByTitle(const std::wstring& query, std::wstring* matchedTitle = nullptr, bool* ambiguous = nullptr);
bool ParseHwndText(const std::wstring& text, HWND& out);
bool GetWindowCaptureSize(HWND hwnd, int& w, int& h);

class CaptureSource {
public:
    virtual ~CaptureSource() {}
    int Width() const { return m_w; }
    int Height() const { return m_h; }
    virtual bool Start(std::wstring& err) = 0;
    // true: fresh BGRA frame copied to bgra. false + empty err: no new frame yet.
    // false + non-empty err: fatal capture error (including a resize that requires stopping).
    virtual bool Acquire(std::vector<uint8_t>& bgra, std::wstring& err) = 0;
    virtual void DiscardPending() {}
    virtual void Stop() {}
    virtual bool IsGdi() const { return false; }
protected:
    int m_w = 0, m_h = 0;
};

// GDI BitBlt capture of a screen rectangle (primary screen or selected region).
class GdiCapture : public CaptureSource {
public:
    explicit GdiCapture(RECT rect) : m_rect(rect) {}
    ~GdiCapture() override { Stop(); }
    bool Start(std::wstring& err) override;
    bool Acquire(std::vector<uint8_t>& bgra, std::wstring& err) override;
    void Stop() override;
    bool IsGdi() const override { return true; }
private:
    RECT m_rect{};
    HDC m_screenDC = nullptr;
    HDC m_memDC = nullptr;
    HBITMAP m_dib = nullptr;
    HGDIOBJ m_old = nullptr;
    uint8_t* m_bits = nullptr;
};

// Windows.Graphics.Capture capture: a window (works while covered by other windows) or
// the primary/composited output of a monitor with an optional screen-coordinate crop.
class WgcCapture : public CaptureSource {
public:
    explicit WgcCapture(HWND hwnd);
    WgcCapture(HMONITOR monitor, RECT crop);
    ~WgcCapture() override;
    bool Start(std::wstring& err) override;
    bool Acquire(std::vector<uint8_t>& bgra, std::wstring& err) override;
    void DiscardPending() override;
    void Stop() override;
    bool WasResized() const { return m_resized; }
private:
    HWND m_hwnd = nullptr;
    HMONITOR m_monitor = nullptr;
    int m_srcW = 0, m_srcH = 0;   // full surface size returned by the frame pool
    int m_winW = 0, m_winH = 0;   // initial outer window bounds (used to notice layout changes)
    int m_cropX = 0, m_cropY = 0; // crop offset inside that surface
    struct Impl;
    std::unique_ptr<Impl> m_impl;
    bool m_resized = false;
};
