// Interfaz: rack de metal cepillado dibujado con GDI+ (sin imágenes externas).
#include "plugin.h"
#include "font_data.h"
#include "public.sdk/source/common/pluginview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include <windows.h>
#include <windowsx.h>
#include <objidl.h>
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <string>
#include <vector>

using namespace Steinberg;
namespace G = Gdiplus;

static const int W = 1100, H = 580;
extern "C" IMAGE_DOS_HEADER __ImageBase;

enum Kind { Knob, Button, Menu };
struct Control { Kind kind; int id; float x, y, r, w, h; };
static const G::RectF kGraph(28, 270, 690, 290);

class Editor : public CPluginView, public IPlugViewContentScaleSupport {
public:
    explicit Editor(Exciting* p) : plug(p)
    {
        plug->addRef();
        ViewRect r(0, 0, W, H);
        rect = r;
    }
    ~Editor() override { plug->release(); }

    tresult PLUGIN_API isPlatformTypeSupported(FIDString type) override
    { return strcmp(type, kPlatformTypeHWND) == 0 ? kResultTrue : kResultFalse; }

    tresult PLUGIN_API attached(void* parent, FIDString type) override
    {
        if (isPlatformTypeSupported(type) != kResultTrue) return kResultFalse;
        G::GdiplusStartupInput si;
        G::GdiplusStartup(&token, &si, nullptr);
        fonts = new G::PrivateFontCollection;
        fonts->AddMemoryFont(kFontData, (INT)kFontSize);
        HINSTANCE inst = (HINSTANCE)&__ImageBase;
        swprintf(cls, 64, L"Exciting_%p", (void*)this);
        WNDCLASSW wc = {};
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = proc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpszClassName = cls;
        RegisterClassW(&wc);
        hwnd = CreateWindowExW(0, cls, L"Exciting", WS_CHILD | WS_VISIBLE, 0, 0, rect.getWidth(), rect.getHeight(),
                               (HWND)parent, nullptr, inst, this);
        if (!hwnd) return kResultFalse;
        SetTimer(hwnd, 1, 33, nullptr);
        return CPluginView::attached(parent, type);
    }

    tresult PLUGIN_API removed() override
    {
        if (hwnd) { KillTimer(hwnd, 1); DestroyWindow(hwnd); hwnd = nullptr; }
        UnregisterClassW(cls, (HINSTANCE)&__ImageBase);
        freeBuffers();
        delete fonts; fonts = nullptr;
        if (token) { G::GdiplusShutdown(token); token = 0; }
        return CPluginView::removed();
    }

    tresult PLUGIN_API onSize(ViewRect* r) override
    {
        if (r) rect = *r;
        if (hwnd) { SetWindowPos(hwnd, nullptr, 0, 0, rect.getWidth(), rect.getHeight(), SWP_NOZORDER | SWP_NOMOVE); InvalidateRect(hwnd, nullptr, FALSE); }
        return kResultOk;
    }
    tresult PLUGIN_API canResize() override { return kResultTrue; }
    tresult PLUGIN_API checkSizeConstraint(ViewRect* r) override
    {
        const int w = std::clamp<int>(r->getWidth(), W * 7 / 10, W * 2);
        r->right = r->left + w;
        r->bottom = r->top + w * H / W;
        return kResultTrue;
    }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) override
    {
        ViewRect r(0, 0, int(W * f), int(H * f));
        rect = r;
        if (plugFrame) plugFrame->resizeView(this, &r);
        return onSize(&r);
    }

    OBJ_METHODS(Editor, CPluginView)
    DEFINE_INTERFACES
        DEF_INTERFACE(IPlugViewContentScaleSupport)
    END_DEFINE_INTERFACES(CPluginView)
    REFCOUNT_METHODS(CPluginView)

private:
    Exciting* plug;
    HWND hwnd = nullptr;
    wchar_t cls[64] = {};
    ULONG_PTR token = 0;
    G::PrivateFontCollection* fonts = nullptr;
    HDC backDC = nullptr, bufDC = nullptr;
    HBITMAP backBmp = nullptr, bufBmp = nullptr;
    HGDIOBJ backOld = nullptr, bufOld = nullptr;
    int bufW = 0, bufH = 0, meterState = -1;
    std::vector<double> seen;
    int band = 2, drag = -1, dragBand = -1, preset = 0;
    int lastY = 0;
    double dragValue = 0;
    float meterIn = 0, meterOut = 0;
    int clipIn = 0, clipOut = 0;

    double plain(int id) const { return toPlain(id, plug->value(id)); }

    std::vector<Control> controls() const
    {
        std::vector<Control> c;
        const float y = 160;
        c.push_back({Knob, kInput, 78, y, 34, 0, 0});
        for (int b = 0; b < kNumBands; ++b) c.push_back({Knob, bandParam(b, bGain), 242.f + b * 123, y, 34, 0, 0});
        c.push_back({Knob, kMix, 878, y, 34, 0, 0});
        c.push_back({Knob, kOutput, 1022, y, 34, 0, 0});
        c.push_back({Button, kBypass, 935, 31, 0, 78, 26});
        c.push_back({Menu, -1, 170, 31, 0, 170, 26}); // presets
        c.push_back({Menu, kOversampling, 750, 31, 0, 90, 26});
        c.push_back({Button, bandParam(band, bOn), 742, 310, 0, 100, 30});
        c.push_back({Menu, bandParam(band, bAlgo), 854, 310, 0, 110, 30});
        c.push_back({Menu, bandParam(band, bChan), 976, 310, 0, 96, 30});
        c.push_back({Knob, bandParam(band, bFreq), 822, 410, 30, 0, 0});
        c.push_back({Knob, bandParam(band, bQ), 992, 410, 30, 0, 0});
        c.push_back({Menu, kMode, 742, 522, 0, 160, 30});
        c.push_back({Button, kDeEmphasis, 920, 522, 0, 152, 30});
        return c;
    }

    // ---------- dibujo ----------
    static std::wstring wide(const std::string& s)
    {
        std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0), 0);
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], (int)w.size());
        w.pop_back();
        return w;
    }
    void text(G::Graphics& g, const std::string& s, float cx, float cy, float size, G::Color col, bool brush = false, bool bold = false)
    {
        G::FontFamily segoe(L"Segoe UI"), tahoma(L"Tahoma"), brushFam;
        const G::FontFamily* sans = segoe.IsAvailable() ? &segoe : tahoma.IsAvailable() ? &tahoma : G::FontFamily::GenericSansSerif();
        INT found = 0;
        if (brush) fonts->GetFamilies(1, &brushFam, &found);
        G::Font f(found ? &brushFam : sans, size, bold ? G::FontStyleBold : G::FontStyleRegular, G::UnitPixel);
        G::StringFormat fmt;
        fmt.SetAlignment(G::StringAlignmentCenter);
        fmt.SetLineAlignment(G::StringAlignmentCenter);
        fmt.SetFormatFlags(G::StringFormatFlagsNoWrap | G::StringFormatFlagsNoClip);
        G::SolidBrush br(col);
        const std::wstring w = wide(s);
        g.DrawString(w.c_str(), -1, &f, G::PointF(cx, cy), &fmt, &br);
    }
    static void roundRect(G::GraphicsPath& p, G::RectF r, float rad)
    {
        const float d = rad * 2;
        p.AddArc(r.X, r.Y, d, d, 180, 90);
        p.AddArc(r.X + r.Width - d, r.Y, d, d, 270, 90);
        p.AddArc(r.X + r.Width - d, r.Y + r.Height - d, d, d, 0, 90);
        p.AddArc(r.X, r.Y + r.Height - d, d, d, 90, 90);
        p.CloseFigure();
    }
    void freeBuffers()
    {
        if (backDC) { SelectObject(backDC, backOld); DeleteObject(backBmp); DeleteDC(backDC); backDC = nullptr; }
        if (bufDC) { SelectObject(bufDC, bufOld); DeleteObject(bufBmp); DeleteDC(bufDC); bufDC = nullptr; }
        bufW = bufH = 0;
    }
    void makeBuffers(HDC dc, int w, int h)
    {
        freeBuffers();
        bufW = w; bufH = h;
        backDC = CreateCompatibleDC(dc); backBmp = CreateCompatibleBitmap(dc, w, h); backOld = SelectObject(backDC, backBmp);
        bufDC = CreateCompatibleDC(dc); bufBmp = CreateCompatibleBitmap(dc, w, h); bufOld = SelectObject(bufDC, bufBmp);
        G::Graphics g(backDC);
        g.ScaleTransform((float)w / W, (float)h / H);
        drawStatic(g);
    }
    void drawStatic(G::Graphics& g)
    {
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
        G::LinearGradientBrush metal(G::Point(0, 0), G::Point(W, H), G::Color(190, 190, 192), G::Color(128, 129, 132));
        G::Color cols[] = {G::Color(150, 150, 153), G::Color(206, 206, 208), G::Color(142, 143, 146), G::Color(188, 188, 190), G::Color(122, 123, 126)};
        G::REAL at[] = {0, 0.25f, 0.5f, 0.75f, 1};
        metal.SetInterpolationColors(cols, at, 5);
        g.FillRectangle(&metal, 0, 0, W, H);
        unsigned seed = 12345;
        auto rnd = [&](int n) { seed = seed * 1103515245u + 12345u; return int((seed >> 16) % n); };
        for (int i = 0; i < 9000; ++i) { // cepillado
            const float x = float(rnd(W + 200) - 100), y = float(rnd(H)), len = float(20 + rnd(160));
            const BYTE shade = rnd(2) ? 255 : 30;
            G::Pen pen(G::Color(BYTE(10 + rnd(22)), shade, shade, shade), 1);
            g.DrawLine(&pen, x, y, x + len, y - len * 0.08f);
        }
        G::Pen dark(G::Color(90, 0, 0, 0), 2), light(G::Color(110, 255, 255, 255), 1);
        g.DrawRectangle(&dark, 1, 1, W - 2, H - 2);
        g.DrawLine(&dark, 0, 252, W, 252);
        g.DrawLine(&light, 0, 254, W, 254);
        const float screws[][2] = {{16, 16}, {W - 16, 16}, {16, 236}, {W - 16, 236}, {14, H - 12}, {W - 14, H - 12}};
        for (auto& s : screws) {
            G::LinearGradientBrush br(G::PointF(s[0] - 9, s[1] - 9), G::PointF(s[0] + 9, s[1] + 9), G::Color(230, 230, 230), G::Color(70, 70, 72));
            g.FillEllipse(&br, s[0] - 9, s[1] - 9, 18.f, 18.f);
            G::Pen slot(G::Color(50, 50, 52), 2);
            g.DrawLine(&slot, s[0] - 4, s[1] - 4, s[0] + 4, s[1] + 4);
            g.DrawLine(&slot, s[0] - 4, s[1] + 4, s[0] + 4, s[1] - 4);
        }
        const G::Color ink(18, 18, 20);
        text(g, "EXCITING", 550, 40, 52, ink, true);
        const char* names[] = {"Entrada", "Grave", "Cuerpo", "Medio", "Presencia", "Aire", "Mezcla", "Salida"};
        const char* subs[] = {"(dB)", "(Low shelf)", "(Calidez)", "(Color)", "(Brillo)", "(Hi-End)", "(%)", "(dB)"};
        const float xs[] = {78, 242, 365, 488, 611, 734, 878, 1022};
        for (int i = 0; i < 8; ++i) {
            text(g, names[i], xs[i], 219, 15, ink);
            text(g, subs[i], xs[i], 237, 11, ink);
        }
        text(g, "Frecuencia", 822, 462, 14, ink);
        text(g, "Q (ancho)", 992, 462, 14, ink);
    }
    void knob(G::Graphics& g, const Control& c)
    {
        const double v = plug->value(c.id);
        const float x = c.x, y = c.y, r = c.r;
        const G::Color ink(25, 25, 27);
        for (int i = 0; i <= 10; ++i) { // escala
            const double a = (-135 + 27.0 * i) * 3.14159265 / 180;
            const float sx = float(std::sin(a)), sy = float(-std::cos(a));
            G::Pen tick(ink, 1);
            g.DrawLine(&tick, x + sx * (r + 3), y + sy * (r + 3), x + sx * (r + 7), y + sy * (r + 7));
            if (c.r > 32 && i % 2 == 0) {
                const ParamInfo p = paramInfo(c.id);
                const int n = (int)std::lround(p.min + (p.max - p.min) * i / 10.0);
                text(g, std::to_string(n), x + sx * (r + 17), y + sy * (r + 17), 10, ink);
            }
        }
        G::SolidBrush shadow(G::Color(90, 0, 0, 0));
        g.FillEllipse(&shadow, x - r + 3, y - r + 6, r * 2, r * 2);
        G::LinearGradientBrush skirt(G::PointF(x - r, y - r), G::PointF(x + r, y + r), G::Color(75, 75, 78), G::Color(5, 5, 6));
        g.FillEllipse(&skirt, x - r, y - r, r * 2, r * 2);
        G::SolidBrush cap(G::Color(18, 18, 20));
        g.FillEllipse(&cap, x - r * .72f, y - r * .72f, r * 1.44f, r * 1.44f);
        const double a = (-135 + 270 * v) * 3.14159265 / 180;
        const float sx = float(std::sin(a)), sy = float(-std::cos(a));
        G::Pen grip(G::Color(12, 12, 13), r * .42f);
        grip.SetStartCap(G::LineCapRound);
        grip.SetEndCap(G::LineCapRound);
        g.DrawLine(&grip, x - sx * r * .95f, y - sy * r * .95f, x + sx * r * .8f, y + sy * r * .8f);
        G::Pen pointer(G::Color(245, 245, 245), 3.5f);
        g.DrawLine(&pointer, x + sx * r * .25f, y + sy * r * .25f, x + sx * r * .95f, y + sy * r * .95f);
    }
    std::string label(const Control& c) const
    {
        if (c.id < 0) return std::string("Preset: ") + kPresets[preset].name;
        if (c.id == kBypass) return "Bypass";
        if (c.id == kOversampling) return std::string("HQ ") + kOsNames[(int)plain(c.id)];
        if (c.id == kMode) return std::string("Modo ") + kModeNames[(int)plain(c.id)];
        if (c.id == kDeEmphasis) return "De-\xC3\xA9nfasis";
        const int f = (c.id - kBandBase) % bCount;
        if (f == bOn) return plain(c.id) > 0.5 ? "Banda ON" : "Banda OFF";
        return f == bAlgo ? kAlgoNames[(int)plain(c.id)] : kChanNames[(int)plain(c.id)];
    }
    void button(G::Graphics& g, const Control& c)
    {
        const G::RectF r(c.x, c.y - c.h / 2, c.w, c.h);
        const bool lit = c.kind == Button && plain(c.id) > 0.5;
        G::GraphicsPath p;
        roundRect(p, r, 6);
        G::LinearGradientBrush br(G::PointF(r.X, r.Y - 1), G::PointF(r.X, r.Y + r.Height + 1),
                                  lit ? G::Color(196, 120, 30) : G::Color(112, 112, 115), lit ? G::Color(132, 72, 10) : G::Color(68, 68, 71));
        g.FillPath(&br, &p);
        G::Pen edge(G::Color(30, 30, 32), 1.5f);
        g.DrawPath(&edge, &p);
        text(g, label(c), c.x + c.w / 2, c.y, c.w > 160 ? 11.f : 12.f, G::Color(245, 245, 245));
    }
    void meter(G::Graphics& g, float x, float level, int clip)
    {
        static const char* names[] = {"-20", "-10", "-6", "-3", "0", "+3", "CLIP"};
        static const float db[] = {-20, -10, -6, -3, 0, 3, 6};
        const float now = level > 0 ? 20 * std::log10(level) : -100;
        for (int i = 0; i < 7; ++i) {
            const float cx = x + i * 19.f;
            const bool on = i == 6 ? clip > 0 : now >= db[i];
            const G::Color col = i < 4 ? (on ? G::Color(70, 235, 90) : G::Color(48, 80, 54))
                               : i < 6 ? (on ? G::Color(250, 205, 40) : G::Color(110, 95, 40))
                                       : (on ? G::Color(250, 50, 40) : G::Color(95, 40, 40));
            text(g, names[i], cx, 62, 9, G::Color(20, 20, 22));
            G::SolidBrush br(col);
            g.FillEllipse(&br, cx - 6, 70.f, 12.f, 12.f);
            G::Pen rim(G::Color(40, 40, 42), 1);
            g.DrawEllipse(&rim, cx - 6, 70.f, 12.f, 12.f);
        }
    }
    static float freqX(double f) { return kGraph.X + float(std::log(f / 20) / std::log(1000.0)) * kGraph.Width; }
    static float gainY(double dB) { return kGraph.Y + kGraph.Height - 22 - float(dB / 15.0) * (kGraph.Height - 46); }
    void graph(G::Graphics& g)
    {
        G::GraphicsPath frame;
        roundRect(frame, kGraph, 8);
        G::SolidBrush screen(G::Color(24, 25, 27));
        g.FillPath(&screen, &frame);
        G::Pen grid(G::Color(45, 255, 255, 255), 1);
        const int marks[] = {50, 100, 200, 500, 1000, 2000, 5000, 10000};
        for (int f : marks) {
            g.DrawLine(&grid, freqX(f), kGraph.Y + 8, freqX(f), kGraph.Y + kGraph.Height - 18);
            text(g, f >= 1000 ? std::to_string(f / 1000) + "k" : std::to_string(f), freqX(f), kGraph.Y + kGraph.Height - 9, 10, G::Color(160, 160, 160));
        }
        for (int d = 0; d <= 15; d += 5) g.DrawLine(&grid, kGraph.X + 6, gainY(d), kGraph.X + kGraph.Width - 6, gainY(d));
        const double fs = plug->sampleRate() * 4;
        std::vector<G::PointF> pts;
        for (int i = 0; i <= 300; ++i) {
            const double f = 20 * std::pow(1000.0, i / 300.0);
            double sum = 1;
            for (int b = 0; b < kNumBands; ++b) {
                if (plain(bandParam(b, bOn)) < 0.5) continue;
                const Coeffs c = Coeffs::make(bandType(b), fs, plain(bandParam(b, bFreq)), plain(bandParam(b, bQ)), plain(bandParam(b, bGain)));
                sum += c.magnitude(f, fs) - 1;
            }
            const double dB = std::clamp(20 * std::log10(std::max(sum, 0.3)), -2.0, 16.0);
            pts.push_back(G::PointF(freqX(f), gainY(dB)));
        }
        G::Pen curve(G::Color(255, 176, 60), 2.5f);
        g.DrawLines(&curve, pts.data(), (INT)pts.size());
        for (int b = 0; b < kNumBands; ++b) {
            const float x = freqX(plain(bandParam(b, bFreq))), y = gainY(plain(bandParam(b, bGain)));
            const bool on = plain(bandParam(b, bOn)) > 0.5;
            G::SolidBrush br(on ? (b == band ? G::Color(255, 176, 60) : G::Color(225, 225, 228)) : G::Color(90, 90, 94));
            g.FillEllipse(&br, x - 9, y - 9, 18.f, 18.f);
            text(g, std::to_string(b + 1), x, y, 11, G::Color(15, 15, 17), false, true);
        }
    }
    void paint(HDC dc, RECT rc)
    {
        const int w = rect.getWidth(), h = rect.getHeight();
        if (w != bufW || h != bufH) makeBuffers(dc, w, h);
        const int rw = rc.right - rc.left, rh = rc.bottom - rc.top;
        BitBlt(bufDC, rc.left, rc.top, rw, rh, backDC, rc.left, rc.top, SRCCOPY);
        {
            G::Graphics g(bufDC);
            g.SetClip(G::Rect(rc.left, rc.top, rw, rh));
            g.ScaleTransform((float)w / W, (float)h / H);
            g.SetSmoothingMode(G::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(G::TextRenderingHintAntiAlias);
            const G::Color ink(18, 18, 20);
            meter(g, 26, meterIn, clipIn);
            meter(g, 960, meterOut, clipOut);
            if (rc.bottom * H <= 100 * h) { g.Flush(); BitBlt(dc, rc.left, rc.top, rw, rh, bufDC, rc.left, rc.top, SRCCOPY); return; }
            graph(g);
            for (const Control& c : controls()) c.kind == Knob ? knob(g, c) : button(g, c);
            text(g, std::string("Banda ") + std::to_string(band + 1) + ": " + kBandNames[band], 907, 277, 24, ink, true);
            char buf[64];
            const double f = plain(bandParam(band, bFreq));
            snprintf(buf, sizeof buf, f >= 1000 ? "%.2f kHz" : "%.0f Hz", f >= 1000 ? f / 1000 : f);
            text(g, buf, 822, 480, 12, ink);
            snprintf(buf, sizeof buf, "%.2f", plain(bandParam(band, bQ)));
            text(g, buf, 992, 480, 12, ink);
            snprintf(buf, sizeof buf, "+%.1f dB", plain(bandParam(band, bGain)));
            text(g, buf, 907, 410, 18, ink, false, true);
        }
        BitBlt(dc, rc.left, rc.top, rw, rh, bufDC, rc.left, rc.top, SRCCOPY);
    }

    // ---------- interacción ----------
    void redraw() { InvalidateRect(hwnd, nullptr, FALSE); }
    void menu(const Control& c)
    {
        HMENU m = CreatePopupMenu();
        const char* const* items = nullptr;
        int n = 0, current = 0;
        if (c.id < 0) { n = kNumPresets; current = preset; }
        else {
            current = (int)plain(c.id);
            if (c.id == kMode) { items = kModeNames; n = 3; }
            else if (c.id == kOversampling) { items = kOsNames; n = 3; }
            else if ((c.id - kBandBase) % bCount == bAlgo) { items = kAlgoNames; n = 11; }
            else { items = kChanNames; n = 5; }
        }
        for (int i = 0; i < n; ++i)
            AppendMenuW(m, MF_STRING | (i == current ? MF_CHECKED : 0), i + 1, wide(items ? items[i] : kPresets[i].name).c_str());
        POINT pt;
        GetCursorPos(&pt);
        const int sel = (int)TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr) - 1;
        DestroyMenu(m);
        if (sel < 0) return;
        if (c.id < 0) applyPreset(sel);
        else plug->edit(c.id, toNorm(c.id, sel));
        redraw();
    }
    void applyPreset(int n)
    {
        preset = n;
        double v[kNumParams];
        for (int i = 0; i < kNumParams; ++i) v[i] = paramInfo(i).def;
        for (int i = 0; i < kPresets[n].count; ++i) v[kPresets[n].values[i].id] = kPresets[n].values[i].v;
        for (int i = 0; i < kNumParams; ++i)
            if (i != kBypass && i != kOversampling) plug->edit(i, toNorm(i, v[i]));
    }
    int nodeAt(float x, float y) const
    {
        for (int i = 0; i <= kNumBands; ++i) {
            const int b = i == 0 ? band : i - 1; // la seleccionada tiene prioridad
            const float dx = x - freqX(plain(bandParam(b, bFreq))), dy = y - gainY(plain(bandParam(b, bGain)));
            if (dx * dx + dy * dy < 144) return b;
        }
        return -1;
    }
    void down(float x, float y, int py, bool dbl)
    {
        const int node = nodeAt(x, y);
        if (node >= 0) {
            band = node;
            if (dbl) { const int id = bandParam(node, bOn); plug->edit(id, plain(id) > 0.5 ? 0 : 1); }
            else {
                dragBand = node;
                plug->beginEdit(bandParam(node, bFreq));
                plug->beginEdit(bandParam(node, bGain));
                SetCapture(hwnd);
            }
            redraw();
            return;
        }
        for (const Control& c : controls()) {
            const bool hit = c.kind == Knob ? (x - c.x) * (x - c.x) + (y - c.y) * (y - c.y) < (c.r + 8) * (c.r + 8)
                                            : x >= c.x && x <= c.x + c.w && std::fabs(y - c.y) <= c.h / 2;
            if (!hit) continue;
            if (c.id >= kBandBase) band = (c.id - kBandBase) / bCount;
            if (c.kind == Button) plug->edit(c.id, plain(c.id) > 0.5 ? 0 : 1);
            else if (c.kind == Menu) menu(c);
            else if (dbl) plug->edit(c.id, toNorm(c.id, paramInfo(c.id).def));
            else {
                drag = c.id;
                lastY = py;
                dragValue = plug->value(c.id);
                plug->beginEdit(c.id);
                SetCapture(hwnd);
            }
            redraw();
            return;
        }
    }
    void set(int id, double n)
    {
        plug->setParamNormalized(id, n);
        plug->performEdit(id, n);
    }
    void move(float x, float y, int py, bool fine)
    {
        if (drag >= 0) {
            dragValue = std::clamp(dragValue + (lastY - py) * (fine ? 0.0008 : 0.005), 0.0, 1.0);
            lastY = py;
            set(drag, dragValue);
        } else if (dragBand >= 0) {
            const double f = 20 * std::pow(1000.0, std::clamp((x - kGraph.X) / kGraph.Width, 0.f, 1.f));
            const double dB = (gainY(0) - y) / (kGraph.Height - 46) * 15;
            set(bandParam(dragBand, bFreq), toNorm(bandParam(dragBand, bFreq), f));
            set(bandParam(dragBand, bGain), toNorm(bandParam(dragBand, bGain), dB));
        } else return;
        redraw();
    }
    void up()
    {
        const int d = drag, b = dragBand;
        drag = dragBand = -1;
        if (d >= 0) plug->endEdit(d);
        if (b >= 0) { plug->endEdit(bandParam(b, bFreq)); plug->endEdit(bandParam(b, bGain)); }
    }
    void wheel(float x, float y, int delta)
    {
        int id = -1;
        const int node = nodeAt(x, y);
        if (node >= 0) { band = node; id = bandParam(node, bQ); }
        else for (const Control& c : controls())
            if (c.kind == Knob && std::fabs(x - c.x) < c.r + 8 && std::fabs(y - c.y) < c.r + 8) id = c.id;
        if (id < 0 && kGraph.Contains(x, y)) id = bandParam(band, bQ);
        if (id < 0) return;
        plug->edit(id, std::clamp(plug->value(id) + (delta > 0 ? 0.03 : -0.03), 0.0, 1.0));
        redraw();
    }
    void tick()
    {
        const float in = plug->engine.peakIn.exchange(0), out = plug->engine.peakOut.exchange(0);
        meterIn = std::max(in, meterIn * 0.85f);
        meterOut = std::max(out, meterOut * 0.85f);
        clipIn = in >= 1 ? 45 : std::max(0, clipIn - 1);
        clipOut = out >= 1 ? 45 : std::max(0, clipOut - 1);
        std::vector<double> now;
        for (int i = 0; i < kNumParams; ++i) now.push_back(plug->value(i));
        if (now != seen) { seen = now; redraw(); return; }
        const int state = leds(meterIn, clipIn) | (leds(meterOut, clipOut) << 8);
        if (state == meterState) return;
        meterState = state;
        const int w = rect.getWidth(), h = rect.getHeight();
        RECT l = {0, 50 * h / H, 160 * w / W, 90 * h / H}, r = {940 * w / W, 50 * h / H, w, 90 * h / H};
        InvalidateRect(hwnd, &l, FALSE);
        InvalidateRect(hwnd, &r, FALSE);
    }
    static int leds(float level, int clip)
    {
        const float db = level > 0 ? 20 * std::log10(level) : -100;
        int n = 0;
        for (float t : {-20.f, -10.f, -6.f, -3.f, 0.f, 3.f}) n += db >= t;
        return n | (clip > 0 ? 16 : 0);
    }

    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
    {
        if (msg == WM_NCCREATE) SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)((CREATESTRUCTW*)lp)->lpCreateParams);
        Editor* e = (Editor*)GetWindowLongPtrW(h, GWLP_USERDATA);
        if (!e || !e->hwnd) return DefWindowProcW(h, msg, wp, lp);
        const float sx = (float)W / e->rect.getWidth(), sy = (float)H / e->rect.getHeight();
        const float x = GET_X_LPARAM(lp) * sx, y = GET_Y_LPARAM(lp) * sy;
        switch (msg) {
        case WM_PAINT: { PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps); e->paint(dc, ps.rcPaint); EndPaint(h, &ps); return 0; }
        case WM_PRINTCLIENT: { RECT all = {0, 0, e->rect.getWidth(), e->rect.getHeight()}; e->paint((HDC)wp, all); return 0; }
        case WM_ERASEBKGND: return 1;
        case WM_TIMER: e->tick(); return 0;
        case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
            SetFocus(h);
            e->down(x, y, GET_Y_LPARAM(lp), msg == WM_LBUTTONDBLCLK);
            return 0;
        case WM_MOUSEMOVE: e->move(x, y, GET_Y_LPARAM(lp), (wp & MK_SHIFT) != 0); return 0;
        case WM_LBUTTONUP: e->up(); ReleaseCapture(); return 0;
        case WM_CAPTURECHANGED: e->up(); return 0;
        case WM_MOUSEWHEEL: {
            POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(h, &pt);
            e->wheel(pt.x * sx, pt.y * sy, GET_WHEEL_DELTA_WPARAM(wp));
            return 0;
        }
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};

IPlugView* makeEditor(Exciting* plugin) { return new Editor(plugin); }
