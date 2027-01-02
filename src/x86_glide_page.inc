// SPDX-License-Identifier: GPL-2.0-or-later
// GLIDEPAG.DLL, the pages "3D Tools" and "3D Info" of the display properties. A card vendor added its pages to DESK.CPL as a shell
// extension: the handler under Controls Folder\Display\shellex\
// PropertySheetHandlers names a CLSID, its InprocServer32 a DLL, and the
// shell asks that DLL's DllGetClassObject for an object with IShellExtInit
// and IShellPropSheetExt. This is that DLL, next to the driver it sets:
// the class factory and the extension are guest memory whose method tables
// are gates of this module, the pages and modal sub-dialogs are dialog
// templates built here so everything fits cleanly at 640x480, and the page
// procedure writes the settings into the key the driver reads
// (GlideRegistryString). tools/win98_glide_driver.py registers the handler the
// way the driver's setup did. Global preferences are in Gpu::preferences and
// take effect immediately on Apply (Application::Load3DSettings); per-API
// capability and trace toggles apply from the next program launch.
#include "dll_routes.h"
#include "x86_glide_banner.h"
namespace
{
// {5B0D7C3E-9A41-4F26-8E13-3DF6A2C98B51}
const unsigned char GlidePageClass[16] = {0x3e, 0x7c, 0x0d, 0x5b, 0x41, 0x9a, 0x26, 0x4f,
                                          0x8e, 0x13, 0x3d, 0xf6, 0xa2, 0xc9, 0x8b, 0x51};
// IUnknown, IClassFactory, IShellExtInit, IShellPropSheetExt: xxxxxxxx-0000-0000-C000-000000000046.
constexpr unsigned IidUnknown = 0x00000000, IidClassFactory = 0x00000001, IidShellExtInit = 0x000214e8,
                   IidShellPropSheetExt = 0x000214e9;
constexpr unsigned SOk = 0, SFalse = 1, ENoInterface = 0x80004002u, ENotImpl = 0x80004001u,
                   ClassENoAggregation = 0x80040110u, ClassENotAvailable = 0x80040111u, EOutOfMemory = 0x8007000eu;

// The module's entries: name, stack words. The method tables list them in
// the order of the interfaces.
struct PageEntry
{
    const char *name;
    unsigned words;
};
const PageEntry PageEntries[] = {
    {"DllGetClassObject", 3}, {"DllCanUnloadNow", 0},
    // IClassFactory
    {"FactoryQueryInterface", 3}, {"FactoryAddRef", 1}, {"FactoryRelease", 1}, {"FactoryCreateInstance", 4},
    {"FactoryLockServer", 2},
    // IShellExtInit, at offset 0 of the extension
    {"InitQueryInterface", 3}, {"InitAddRef", 1}, {"InitRelease", 1}, {"InitInitialize", 4},
    // IShellPropSheetExt, at offset 4
    {"SheetQueryInterface", 3}, {"SheetAddRef", 1}, {"SheetRelease", 1}, {"SheetAddPages", 3},
    {"SheetReplacePage", 4},
    // the DLGPROCs of the property pages and modal sub-dialogs
    {"GlidePageProc", 4},
    {"GlideModalProc", 4},
};
enum : unsigned
{
    PageGetClassObject, PageCanUnloadNow, FactoryQuery, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock,
    InitQuery, InitAddRef, InitRelease, InitInitialize, SheetQuery, SheetAddRef, SheetRelease, SheetAddPages,
    SheetReplacePage, PageProc, ModalProc, PageEntryCount
};
static_assert(sizeof PageEntries / sizeof PageEntries[0] == PageEntryCount, "entry table");
constexpr unsigned PageEntryBase = 0x1000;

// Modal dialog identifiers (passed as lParam to DialogBoxIndirectParamA).
enum : unsigned
{
    ModalNone = 0,
    ModalGlide = 1,
    ModalD3d = 2,
    ModalOpenGl = 3,
    ModalColor = 4,
    ModalDiag = 5,
    ModalProfiles = 6,
};

// Control IDs shared across the property pages and modal sub-dialogs.
constexpr unsigned IdBanner = 108, IdBackend = 109,
                   IdFilter = 103, IdLodBias = 110, IdVsync = 111, IdFrameRate = 106,
                   IdBtnGlide = 120, IdBtnD3d = 121, IdBtnOpenGl = 122, IdBtnDiag = 123, IdBtnColor = 124,
                   IdBtnProfiles = 126,
                   IdColorSummary = 125, IdDefaults = 107,
                   // 3D Info tab
                   IdInfoCard = 201, IdInfo = 202, IdCopyInfo = 203,
                   // Modal common buttons
                   IdOk = 1, IdCancel = 2, IdModalDefaults = 300,
                   // Glide modal
                   IdScale = 101, IdSmooth = 102, IdGlideMaxFps = 310, IdGlideLfb = 311,
                   IdGlideEnable = 312, IdVoodooScale = 313, IdVoodooSw = 314,
                   // Direct3D modal
                   IdShaders = 104, IdD3dTnl = 320, IdD3dDxt = 321, IdD3dBump = 322,
                   IdD3dModel = 323, IdD3dPs = 324, IdD3dVs = 325, IdD3dDither = 326, IdUncapped = 327,
                   // OpenGL modal
                   IdGlMiniGl = 330, IdGlEnable = 331, IdGlBatch = 332,
                   // Color modal
                   IdGamma = 340, IdBrightness = 105, IdContrast = 341,
                   // Diagnostics modal
                   IdTraceGlide = 350, IdTraceD3d = 351, IdTraceDdhal = 352, IdDiagFps = 353,
                   IdTraceGl = 354, IdTracePacing = 355,
                   // Game Profiles modal
                   IdProfExe = 360, IdProfAdd = 361, IdProfList = 362, IdProfRemove = 363,
                   IdProfAniso = 364, IdProfShaders = 365, IdProfVsync = 366, IdProfScale = 367,
                   IdProfNoBump = 368, IdProfNoTnl = 369, IdProfNoDxt = 370, IdProfSave = 371;

constexpr unsigned WmInitDialog = 0x0110, WmCommand = 0x0111, WmNotify = 0x004e, WmDrawItem = 0x002b;
constexpr unsigned CbAddString = 0x143, CbGetCurSel = 0x147, CbSetCurSel = 0x14e;
constexpr unsigned BmGetCheck = 0xf0, BmSetCheck = 0xf1;
constexpr unsigned PsmChanged = 0x468, PsnApply = 0xffffff36u;

const char *const ScaleChoices[] = {"Automatic (fit window)",
                                    "1x (program's own)",
                                    "2x", "3x", "4x", "5x", "6x", "7x", "8x"};
const char *const FilterChoices[] = {"As the program asks", "2x anisotropic", "4x anisotropic", "8x anisotropic", "16x anisotropic (sharpest)"};
const int FilterValues[] = {0, 2, 4, 8, 16};
const char *const LodChoices[] = {"-2.0 (very sharp)", "-1.5", "-1.0 (sharper)", "-0.5", "0.0 (default)", "+0.5", "+1.0 (smoother)", "+1.5", "+2.0"};
const int LodValues[] = {-20, -15, -10, -5, 0, 5, 10, 15, 20};
const char *const VsyncChoices[] = {"Default (application)", "Force On", "Force Off"};
const int VsyncValues[] = {-1, 1, 0};
const char *const ShaderChoices[] = {"PS 1.4 and VS 1.1", "None (GeForce 2 fixed-function)"};
const char *const GlideFpsChoices[] = {"Uncapped", "60 Hz", "75 Hz", "85 Hz"};
const int GlideFpsValues[] = {0, 60, 75, 85};
const char *const GlideLfbChoices[] = {"Full access (default)", "No Aux buffer", "Write-only (skip reads)"};
const int GlideLfbValues[] = {0, 1, 2};
const char *const VoodooScaleChoices[] = {"Automatic", "1x", "2x", "3x", "4x"};
const int VoodooScaleValues[] = {0, 1, 2, 3, 4};
const char *const D3dModelChoices[] = {"DirectX 9 (default)", "DirectX 8", "DirectX 7"};
const int D3dModelValues[] = {9, 8, 7};
const char *const DitherChoices[] = {"As the program asks", "Always off", "Always on"};
const int DitherValues[] = {-1, 0, 1};
const char *const GammaChoices[] = {"0.50 (very dark)", "0.75", "1.00 (normal)", "1.15", "1.30 (classic 3dfx)", "1.50", "1.75", "2.00 (very bright)"};
const int GammaValues[] = {50, 75, 100, 115, 130, 150, 175, 200};
const char *const BrightnessChoices[] = {"Darker (0.80)", "Slightly darker (0.90)", "Normal (1.00)", "Slightly brighter (1.10)", "Brighter (1.25)",
                                         "Much brighter (1.50)"};
const int BrightnessValues[] = {80, 90, 100, 110, 125, 150};
const char *const ContrastChoices[] = {"0.75 (soft)", "0.90", "1.00 (normal)", "1.10", "1.25", "1.50 (high)"};
const int ContrastValues[] = {75, 90, 100, 110, 125, 150};

template <unsigned N> unsigned ChoiceOf(const int (&values)[N], int value, unsigned fallback)
{
    for (unsigned i = 0; i < N; ++i)
        if (values[i] == value) return i;
    return fallback;
}

// Staged settings for the open Display Properties sheet. Modal sub-dialogs
// update this draft on OK and mark the sheet changed; Apply commits it.
struct PageDraft
{
    bool loaded = false;
    int scale = 0, smooth = 0, anisotropy = 0, lod_bias = 0, vsync = -1, frame_rate = 0;
    int fixed_function = 0, d3d_no_tnl = 0, d3d_no_dxt = 0, d3d_no_bump = 0;
    int glide_max_fps = 0, glide_lfb_mode = 0, gl_no_minigl = 0;
    int gamma = 100, brightness = 100, contrast = 100;
    int trace_glide = 0, trace_d3d = 0, trace_ddhal = 0;
    int d3d_model = 9, d3d_no_ps = 0, d3d_no_vs = 0, d3d_dither = -1, uncapped = 0;
    int no_glide = 0, voodoo_scale = 0, voodoo_software = 0;
    int no_opengl = 0, gl_no_batch = 0, trace_opengl = 0, trace_pacing = 0;

    void ResetDefaults()
    {
        scale = 0; smooth = 0; anisotropy = 0; lod_bias = 0; vsync = -1; frame_rate = 0;
        fixed_function = 0; d3d_no_tnl = 0; d3d_no_dxt = 0; d3d_no_bump = 0;
        glide_max_fps = 0; glide_lfb_mode = 0; gl_no_minigl = 0;
        gamma = 100; brightness = 100; contrast = 100;
        trace_glide = 0; trace_d3d = 0; trace_ddhal = 0;
        d3d_model = 9; d3d_no_ps = 0; d3d_no_vs = 0; d3d_dither = -1; uncapped = 0;
        no_glide = 0; voodoo_scale = 0; voodoo_software = 0;
        no_opengl = 0; gl_no_batch = 0; trace_opengl = 0; trace_pacing = 0;
    }
};
PageDraft page_draft;
unsigned active_modal = ModalNone;

// A DLGTEMPLATE with DS_SETFONT and its items, in the 32-bit form.
struct TemplateWriter
{
    std::vector<unsigned char> bytes;
    void Word(unsigned v) { bytes.push_back(v & 0xff); bytes.push_back((v >> 8) & 0xff); }
    void Long(unsigned v) { Word(v & 0xffff); Word(v >> 16); }
    void Text(const char *s) { for (; *s; ++s) Word((unsigned char)*s); Word(0); }
    void Align() { while (bytes.size() & 3) bytes.push_back(0); }
    void Item(unsigned style, int x, int y, int cx, int cy, unsigned id, unsigned atom, const char *text)
    {
        Align();
        Long(style | 0x50000000u); // WS_CHILD | WS_VISIBLE
        Long(0);
        Word(x); Word(y); Word(cx); Word(cy); Word(id);
        Word(0xffff); Word(atom);
        Text(text);
        Word(0);
    }
};
// The head of a page: WS_CHILD | WS_CAPTION | WS_DISABLED | DS_SETFONT, the
// style of the pages of DESK.CPL; the caption is the tab's text.
TemplateWriter PageHead(const char *caption, unsigned items)
{
    TemplateWriter t;
    t.Long(0x48c00040u);
    t.Long(0);
    t.Word(items);
    t.Word(0); t.Word(0); t.Word(246); t.Word(212);
    t.Word(0); t.Word(0);
    t.Text(caption);
    t.Word(8);
    t.Text("MS Sans Serif");
    return t;
}
// The head of a centered modal dialog (fits inside 640x480).
TemplateWriter ModalHead(const char *caption, unsigned cx, unsigned cy, unsigned items)
{
    TemplateWriter t;
    // WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SETFONT
    t.Long(0x80c808c0u);
    t.Long(0);
    t.Word(items);
    t.Word(0); t.Word(0); t.Word(cx); t.Word(cy);
    t.Word(0); t.Word(0);
    t.Text(caption);
    t.Word(8);
    t.Text("MS Sans Serif");
    return t;
}
constexpr unsigned Button = 0x80, Edit = 0x81, Static = 0x82, Combo = 0x85;
constexpr unsigned GroupBox = 0x7, OwnerDraw = 0xd /* SS_OWNERDRAW */, List = 0x00210003u /* CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP */,
                   CheckBox = 0x00010003u /* BS_AUTOCHECKBOX | WS_TABSTOP */, PushButton = 0x00010000u, DefPushButton = 0x00010001u;

std::vector<unsigned char> GlidePageTemplate()
{
    TemplateWriter t = PageHead("3D Tools", 20);
    t.Item(OwnerDraw, 7, 7, 120, 27, IdBanner, Static, "");
    t.Item(0x80, 134, 8, 105, 25, IdBackend, Static, "Neo98 3D driver settings.");
    t.Item(GroupBox, 7, 37, 232, 76, 0xffff, Button, "Global quality");
    t.Item(0x0, 16, 51, 60, 8, 0xffff, Static, "&Texture filter:");
    t.Item(List, 78, 49, 152, 80, IdFilter, Combo, "");
    t.Item(0x0, 16, 68, 60, 8, 0xffff, Static, "Mipmap &LOD bias:");
    t.Item(List, 78, 66, 152, 90, IdLodBias, Combo, "");
    t.Item(0x0, 16, 85, 60, 8, 0xffff, Static, "&V-Sync:");
    t.Item(List, 78, 83, 152, 60, IdVsync, Combo, "");
    t.Item(CheckBox, 16, 99, 214, 10, IdFrameRate, Button, "Show the &frame rate in the title of the window");
    t.Item(GroupBox, 7, 117, 232, 70, 0xffff, Button, "API and display settings");
    t.Item(PushButton, 16, 130, 104, 15, IdBtnGlide, Button, "3dfx / &Glide...");
    t.Item(PushButton, 126, 130, 104, 15, IdBtnD3d, Button, "Direct&3D...");
    t.Item(PushButton, 16, 149, 104, 15, IdBtnOpenGl, Button, "&OpenGL / MiniGL...");
    t.Item(PushButton, 126, 149, 104, 15, IdBtnDiag, Button, "Diag&nostics...");
    t.Item(PushButton, 16, 168, 64, 14, IdBtnColor, Button, "&Color...");
    t.Item(0x80, 86, 171, 144, 10, IdColorSummary, Static, "");
    t.Item(PushButton, 7, 192, 76, 14, IdBtnProfiles, Button, "Game &Profiles...");
    t.Item(0x0, 88, 195, 82, 10, 0xffff, Static, "API opts: next launch.");
    t.Item(PushButton, 175, 192, 64, 14, IdDefaults, Button, "&Defaults");
    return t.bytes;
}
std::vector<unsigned char> GlideInfoTemplate()
{
    TemplateWriter t = PageHead("3D Info", 8);
    t.Item(OwnerDraw, 7, 7, 120, 27, IdBanner, Static, "");
    t.Item(0x0, 134, 9, 105, 24, 0xffff, Static, "What programs with 3D graphics find in Neo98.");
    t.Item(GroupBox, 7, 38, 232, 146, 0xffff, Button, "Graphics card and driver");
    t.Item(0x0, 16, 52, 72, 8, 0xffff, Static, "Graphics card:");
    t.Item(0x80 /* SS_NOPREFIX */, 90, 52, 142, 18, IdInfoCard, Static, "");
    t.Item(0x0, 16, 75, 72, 102, 0xffff, Static,
           "Direct3D:\nShaders:\nOpenGL:\n3dfx Glide:\nCompressed tex.:\nTexture filter:\nLOD bias:\nV-Sync:\nColor:\nFrame rate cap:");
    t.Item(0x80, 90, 75, 142, 102, IdInfo, Static, "");
    t.Item(PushButton, 167, 192, 72, 14, IdCopyInfo, Button, "&Copy Info");
    return t.bytes;
}
std::vector<unsigned char> ModalGlideTemplate()
{
    TemplateWriter t = ModalHead("3dfx / Glide & DOS Voodoo Settings", 248, 194, 16);
    t.Item(GroupBox, 7, 7, 234, 158, 0xffff, Button, "3dfx Glide (GLIDE2X / GLIDE3X)");
    t.Item(CheckBox, 16, 20, 214, 10, IdGlideEnable, Button, "Enable 3dfx &Glide (GLIDE2X.DLL)");
    t.Item(0x0, 16, 36, 76, 8, 0xffff, Static, "&Internal resolution:");
    t.Item(List, 96, 34, 136, 120, IdScale, Combo, "");
    t.Item(CheckBox, 16, 52, 214, 10, IdSmooth, Button, "&Smooth edges (4x supersampling)");
    t.Item(0x0, 16, 68, 76, 8, 0xffff, Static, "Frame &rate cap:");
    t.Item(List, 96, 66, 136, 70, IdGlideMaxFps, Combo, "");
    t.Item(0x0, 16, 85, 76, 8, 0xffff, Static, "&LFB access mode:");
    t.Item(List, 96, 83, 136, 60, IdGlideLfb, Combo, "");
    t.Item(0x0, 16, 104, 76, 8, 0xffff, Static, "DOS &Voodoo scale:");
    t.Item(List, 96, 102, 136, 70, IdVoodooScale, Combo, "");
    t.Item(CheckBox, 16, 121, 214, 10, IdVoodooSw, Button, "Use soft&ware DOS Voodoo rasterizer");
    t.Item(0x0, 16, 138, 216, 18, 0xffff, Static, "Counts from next program start.");
    t.Item(PushButton, 7, 172, 56, 14, IdModalDefaults, Button, "&Defaults");
    t.Item(DefPushButton, 125, 172, 56, 14, IdOk, Button, "OK");
    t.Item(PushButton, 185, 172, 56, 14, IdCancel, Button, "Cancel");
    return t.bytes;
}
std::vector<unsigned char> ModalD3dTemplate()
{
    TemplateWriter t = ModalHead("Direct3D & DirectDraw Settings", 248, 194, 17);
    t.Item(GroupBox, 7, 7, 234, 158, 0xffff, Button, "Direct3D (DirectX 5 to 9) and DirectDraw");
    t.Item(0x0, 16, 22, 68, 8, 0xffff, Static, "Driver &model:");
    t.Item(List, 88, 20, 144, 60, IdD3dModel, Combo, "");
    t.Item(0x0, 16, 39, 68, 8, 0xffff, Static, "Direct3D &shaders:");
    t.Item(List, 88, 37, 144, 60, IdShaders, Combo, "");
    t.Item(CheckBox, 16, 56, 102, 10, IdD3dPs, Button, "&Pixel shaders 1.4");
    t.Item(CheckBox, 124, 56, 108, 10, IdD3dVs, Button, "&Vertex shaders 1.1");
    t.Item(CheckBox, 16, 72, 102, 10, IdD3dTnl, Button, "Hardware &T&&L");
    t.Item(CheckBox, 124, 72, 108, 10, IdD3dDxt, Button, "&DXT1-DXT5 textures");
    t.Item(CheckBox, 16, 88, 102, 10, IdD3dBump, Button, "&Bump map (EMBM)");
    t.Item(CheckBox, 124, 88, 108, 10, IdUncapped, Button, "&Uncapped DDRAW");
    t.Item(0x0, 16, 107, 68, 8, 0xffff, Static, "16-bit dithe&ring:");
    t.Item(List, 88, 105, 144, 60, IdD3dDither, Combo, "");
    t.Item(0x0, 16, 126, 216, 22, 0xffff, Static, "Turn off Bump map for Descent 3. Counts from next launch.");
    t.Item(PushButton, 7, 172, 56, 14, IdModalDefaults, Button, "&Defaults");
    t.Item(DefPushButton, 125, 172, 56, 14, IdOk, Button, "OK");
    t.Item(PushButton, 185, 172, 56, 14, IdCancel, Button, "Cancel");
    return t.bytes;
}
std::vector<unsigned char> ModalOpenGlTemplate()
{
    TemplateWriter t = ModalHead("OpenGL & MiniGL Settings", 248, 144, 8);
    t.Item(GroupBox, 7, 7, 234, 108, 0xffff, Button, "OpenGL ICD and 3dfx MiniGL");
    t.Item(CheckBox, 16, 22, 214, 10, IdGlEnable, Button, "Enable &hardware OpenGL ICD");
    t.Item(CheckBox, 16, 38, 214, 10, IdGlBatch, Button, "Enable OpenGL draw &batching");
    t.Item(CheckBox, 16, 54, 214, 10, IdGlMiniGl, Button, "Enable &3DFXVGL / MiniGL (Quake, Half-Life)");
    t.Item(0x0, 16, 72, 216, 34, 0xffff, Static,
           "Texture filtering (Anisotropic) and LOD bias follow the global settings on the 3D Tools tab.\nDisable hardware ICD to use software OPENGL32.DLL.");
    t.Item(PushButton, 7, 122, 56, 14, IdModalDefaults, Button, "&Defaults");
    t.Item(DefPushButton, 125, 122, 56, 14, IdOk, Button, "OK");
    t.Item(PushButton, 185, 122, 56, 14, IdCancel, Button, "Cancel");
    return t.bytes;
}
std::vector<unsigned char> ModalColorTemplate()
{
    TemplateWriter t = ModalHead("Color Adjustment", 240, 126, 10);
    t.Item(GroupBox, 7, 7, 226, 90, 0xffff, Button, "Output color");
    t.Item(0x0, 16, 23, 56, 8, 0xffff, Static, "&Gamma:");
    t.Item(List, 76, 21, 146, 90, IdGamma, Combo, "");
    t.Item(0x0, 16, 43, 56, 8, 0xffff, Static, "&Brightness:");
    t.Item(List, 76, 41, 146, 90, IdBrightness, Combo, "");
    t.Item(0x0, 16, 63, 56, 8, 0xffff, Static, "&Contrast:");
    t.Item(List, 76, 61, 146, 90, IdContrast, Combo, "");
    t.Item(PushButton, 7, 104, 56, 14, IdModalDefaults, Button, "&Defaults");
    t.Item(DefPushButton, 117, 104, 56, 14, IdOk, Button, "OK");
    t.Item(PushButton, 177, 104, 56, 14, IdCancel, Button, "Cancel");
    return t.bytes;
}
std::vector<unsigned char> ModalDiagTemplate()
{
    TemplateWriter t = ModalHead("Diagnostics & Tracing", 248, 150, 10);
    t.Item(GroupBox, 7, 7, 234, 114, 0xffff, Button, "3D tracing and telemetry");
    t.Item(CheckBox, 16, 22, 214, 10, IdTraceGlide, Button, "Trace 3dfx &Glide calls (NEO98_TRACE_GLIDE)");
    t.Item(CheckBox, 16, 37, 214, 10, IdTraceD3d, Button, "Trace &Direct3D calls (NEO98_TRACE_D3D)");
    t.Item(CheckBox, 16, 52, 214, 10, IdTraceDdhal, Button, "Trace DD&HAL targets (NEO98_TRACE_DDHAL)");
    t.Item(CheckBox, 16, 67, 214, 10, IdTraceGl, Button, "Trace &OpenGL frames (NEO98_TRACE_OPENGL)");
    t.Item(CheckBox, 16, 82, 214, 10, IdTracePacing, Button, "Trace DDRAW &pacing (NEO98_TRACE_PACING)");
    t.Item(CheckBox, 16, 97, 214, 10, IdDiagFps, Button, "Show &frame rate in window title");
    t.Item(PushButton, 7, 128, 56, 14, IdModalDefaults, Button, "&Defaults");
    t.Item(DefPushButton, 125, 128, 56, 14, IdOk, Button, "OK");
    t.Item(PushButton, 185, 128, 56, 14, IdCancel, Button, "Cancel");
    return t.bytes;
}
std::vector<unsigned char> ModalProfilesTemplate()
{
    TemplateWriter t = ModalHead("Game Profiles", 252, 186, 21);
    t.Item(GroupBox, 7, 7, 238, 52, 0xffff, Button, "Executable profile (HKLM\\Software\\NEO98\\Profiles)");
    t.Item(0x0, 16, 22, 46, 8, 0xffff, Static, "&EXE name:");
    t.Item(0x00810080u | 0x00010000u /* WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL */, 64, 20, 116, 13, IdProfExe, Edit, "");
    t.Item(PushButton, 186, 19, 50, 14, IdProfAdd, Button, "&Add");
    t.Item(0x0, 16, 40, 46, 8, 0xffff, Static, "&Saved:");
    t.Item(List, 64, 38, 116, 90, IdProfList, Combo, "");
    t.Item(PushButton, 186, 38, 50, 14, IdProfRemove, Button, "&Remove");
    t.Item(GroupBox, 7, 63, 238, 96, 0xffff, Button, "Per-game overrides");
    t.Item(0x0, 16, 78, 58, 8, 0xffff, Static, "A&nisotropy:");
    t.Item(List, 76, 76, 158, 80, IdProfAniso, Combo, "");
    t.Item(0x0, 16, 95, 58, 8, 0xffff, Static, "S&haders:");
    t.Item(List, 76, 93, 158, 60, IdProfShaders, Combo, "");
    t.Item(0x0, 16, 112, 58, 8, 0xffff, Static, "&V-Sync:");
    t.Item(List, 76, 110, 158, 60, IdProfVsync, Combo, "");
    t.Item(0x0, 16, 129, 58, 8, 0xffff, Static, "Glide s&cale:");
    t.Item(List, 76, 127, 158, 80, IdProfScale, Combo, "");
    t.Item(CheckBox, 16, 144, 72, 10, IdProfNoBump, Button, "No &BumpMap");
    t.Item(CheckBox, 92, 144, 68, 10, IdProfNoTnl, Button, "No HW &T&&L");
    t.Item(CheckBox, 164, 144, 68, 10, IdProfNoDxt, Button, "No &DXT");
    t.Item(DefPushButton, 129, 165, 56, 14, IdProfSave, Button, "&Save");
    t.Item(PushButton, 189, 165, 56, 14, IdCancel, Button, "&Close");
    return t.bytes;
}

void FormatInfoText(const Gpu::Backend &gpu, char *out, unsigned size)
{
    char filter[36] = "as the program asks", lod[24], vsync[24], color[48], fps_cap[24];
    if (Gpu::preferences.anisotropy > 1)
        snprintf(filter, sizeof filter, "anisotropic, %u x", Gpu::preferences.anisotropy);
    snprintf(lod, sizeof lod, "%+.1f", Gpu::preferences.lod_bias);
    snprintf(vsync, sizeof vsync, "%s", Gpu::preferences.vsync == 1 ? "on" : Gpu::preferences.vsync == 0 ? "off" : "application");
    snprintf(color, sizeof color, "gamma %.2f, contrast %.2f", Gpu::preferences.gamma, Gpu::preferences.contrast);
    if (Gpu::preferences.glide_max_fps)
        snprintf(fps_cap, sizeof fps_cap, "%u Hz", Gpu::preferences.glide_max_fps);
    else
        snprintf(fps_cap, sizeof fps_cap, "uncapped");
    const unsigned dx_max = gpu.DriverModel9() ? 9u : gpu.DriverModel8() ? 8u : 7u;
    const bool has_glide3 = DllRoutes::Of("GLIDE3X.DLL") == DllRoutes::Route::Native;
    const char *glide_text = Gpu::preferences.no_glide ? "disabled"
                             : has_glide3 ? "Glide 2/3 (GLIDE2X/3X)"
                                          : "Glide 2 (GLIDE2X.DLL)";
    const char *gl_text = Gpu::preferences.no_opengl ? "software (OPENGL32.DLL)"
                          : Gpu::preferences.gl_no_minigl ? "OPENGL32.DLL 1.1 (MiniGL off)"
                                                         : "OPENGL32.DLL 1.1 + MiniGL";
    snprintf(out, size,
             "DirectX 5 to %u%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s\n%s",
             dx_max,
             (gpu.TransformAndLight() && !Gpu::preferences.d3d_no_tnl) ? ", HW T&L" : "",
             (gpu.PixelShaders() && gpu.VertexShaders()) ? "PS 1.4, VS 1.1"
             : gpu.PixelShaders() ? "PS 1.4" : gpu.VertexShaders() ? "VS 1.1" : "fixed-function",
             gl_text, glide_text,
             (gpu.CompressedTextures() && !Gpu::preferences.d3d_no_dxt) ? "DXT1 to DXT5" : "none",
             filter, lod, vsync, color, fps_cap);
}
} // namespace

const char *Application::GlidePageModule() { return "GLIDEPAG.DLL"; }

unsigned Application::GlidePageEntry(const char *name)
{
    for (unsigned i = 0; i < PageEntryCount; ++i)
        if (!strcmp(PageEntries[i].name, name)) return PageEntryBase + i;
    return ~0u;
}

unsigned Application::GlidePageArgumentCount(const char *name)
{
    for (const auto &e : PageEntries)
        if (!strcmp(e.name, name)) return e.words;
    return ~0u;
}

// One method table per interface in guest memory, filled with the gates of
// this module, made once per process.
unsigned Application::GlidePageTables()
{
    if (glide->page_tables) return glide->page_tables;
    const unsigned tables = Allocate(4 * PageEntryCount);
    if (!tables) return 0;
    for (unsigned i = 0; i < PageEntryCount; ++i)
    {
        unsigned address = 0;
        if (!NativeProcedure(GlidePageModule(), PageEntries[i].name, 0, &address, false)) return 0;
        Write32(tables + 4 * i, address);
    }
    glide->page_tables = tables;
    return tables;
}

bool Application::GlidePageStore(const char *const *names, const int *values, unsigned count)
{
    const unsigned text = Allocate(600);
    if (!text) return false;
    PutString(text, "System\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide");
    const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 400, text + 404};
    bool stored = false;
    if (!Api("RegCreateKeyExA", create))
    {
        const unsigned key = Read32(text + 400);
        stored = true;
        for (unsigned i = 0; i < count; ++i)
        {
            char number[16];
            snprintf(number, sizeof number, "%d", values[i]);
            PutString(text + 300, names[i]);
            PutString(text + 340, number);
            const unsigned value[] = {key, text + 300, 0, 1, text + 340, unsigned(strlen(number) + 1)};
            stored = !Api("RegSetValueExA", value) && stored;
        }
        const unsigned close[] = {key};
        Api("RegCloseKey", close);
    }
    Free(text);
    return stored;
}

// WM_DRAWITEM of the banner: the picture in the size of its control.
void Application::GlidePageBanner(unsigned item)
{
    using namespace GlideBanner;
    const unsigned dc = Read32(item + 24), left = Read32(item + 28), top = Read32(item + 32), right = Read32(item + 36), bottom = Read32(item + 40);
    const unsigned memory = Allocate(40 + sizeof Pixels);
    if (!memory) return;
    const unsigned header[10] = {40, Width, Height, 0x00180001u, 0, sizeof Pixels, 0, 0, 0, 0};
    Store(memory, header, sizeof header);
    Store(memory + 40, Pixels, sizeof Pixels);
    const unsigned stretch[] = {dc, left, top, right - left, bottom - top, 0, 0, Width, Height, memory + 40, memory, 0, 0x00cc0020u /* SRCCOPY */};
    Api("StretchDIBits", stretch);
    Free(memory);
}

// The texts of the page "3D Info".
void Application::GlidePageInfo(unsigned card, unsigned label)
{
    const auto &gpu = *gpu_backend;
    char text[512];
    FormatInfoText(gpu, text, sizeof text);
    const unsigned memory = Allocate(sizeof text);
    if (!memory) return;
    auto set = [&](unsigned control, const char *value) {
        char part[sizeof text];
        snprintf(part, sizeof part, "%s", value);
        PutString(memory, part);
        const unsigned args[] = {control, memory};
        Api("SetWindowTextA", args);
    };
    set(card, gpu.Name());
    set(label, text);
    Free(memory);
}

unsigned Application::GlidePageApi(unsigned entry, const unsigned *a)
{
    const unsigned tables = GlidePageTables();
    if (!tables) return EOutOfMemory;
    auto setting = [&](const char *value, int fallback = 0) {
        char text[32];
        return GlideRegistryString(value, text, sizeof text) ? atoi(text) : fallback;
    };
    auto load_draft = [&] {
        page_draft.loaded = true;
        page_draft.scale = setting("NEO98_SCALE", 0);
        page_draft.smooth = setting("NEO98_ANTIALIAS", 0) > 0 ? 1 : 0;
        page_draft.anisotropy = setting("NEO98_ANISOTROPY", 0);
        page_draft.lod_bias = setting("NEO98_LOD_BIAS", 0);
        page_draft.vsync = setting("NEO98_VSYNC", -1);
        page_draft.frame_rate = setting("NEO98_FRAME_RATE", 0) > 0 ? 1 : 0;
        page_draft.fixed_function = setting("NEO98_FIXED_FUNCTION", 0) > 0 ? 1 : 0;
        page_draft.d3d_no_tnl = setting("NEO98_D3D_NO_TNL", 0) > 0 ? 1 : 0;
        page_draft.d3d_no_dxt = setting("NEO98_D3D_NO_DXT", 0) > 0 ? 1 : 0;
        page_draft.d3d_no_bump = setting("NEO98_D3D_NO_BUMP", 0) > 0 ? 1 : 0;
        page_draft.glide_max_fps = setting("NEO98_GLIDE_MAX_FPS", 0);
        page_draft.glide_lfb_mode = setting("NEO98_GLIDE_LFB_MODE", 0);
        page_draft.gl_no_minigl = setting("NEO98_GL_NO_MINIGL", 0) > 0 ? 1 : 0;
        page_draft.gamma = setting("NEO98_GAMMA", 100);
        page_draft.brightness = setting("NEO98_BRIGHTNESS", 100);
        page_draft.contrast = setting("NEO98_CONTRAST", 100);
        page_draft.trace_glide = setting("NEO98_TRACE_GLIDE", 0) > 0 ? 1 : 0;
        page_draft.trace_d3d = setting("NEO98_TRACE_D3D", 0) > 0 ? 1 : 0;
        page_draft.trace_ddhal = setting("NEO98_TRACE_DDHAL", 0) > 0 ? 1 : 0;
        page_draft.d3d_model = setting("NEO98_D3D_MODEL", 9);
        page_draft.d3d_no_ps = setting("NEO98_D3D_NO_PS", 0) > 0 ? 1 : 0;
        page_draft.d3d_no_vs = setting("NEO98_D3D_NO_VS", 0) > 0 ? 1 : 0;
        page_draft.d3d_dither = setting("NEO98_D3D_DITHER", -1);
        page_draft.uncapped = setting("NEO98_UNCAPPED", 0) > 0 ? 1 : 0;
        page_draft.no_glide = setting("NEO98_NO_GLIDE", 0) > 0 ? 1 : 0;
        page_draft.voodoo_scale = setting("NEO98_VOODOO_SCALE", 0);
        page_draft.voodoo_software = setting("NEO98_VOODOO_SOFTWARE", 0) > 0 ? 1 : 0;
        page_draft.no_opengl = setting("NEO98_NO_OPENGL", 0) > 0 ? 1 : 0;
        page_draft.gl_no_batch = setting("NEO98_GL_NO_BATCH", 0) > 0 ? 1 : 0;
        page_draft.trace_opengl = setting("NEO98_TRACE_OPENGL", 0) > 0 ? 1 : 0;
        page_draft.trace_pacing = setting("NEO98_TRACE_PACING", 0) > 0 ? 1 : 0;
    };
    const unsigned factory_table = tables + 4 * FactoryQuery, init_table = tables + 4 * InitQuery,
                   sheet_table = tables + 4 * SheetQuery;
    auto interface_is = [&](unsigned iid, unsigned first) {
        unsigned char id[16];
        static const unsigned char tail[12] = {0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
        return Read(iid, id, 16) && Read32(iid) == first && !memcmp(id + 4, tail, 12);
    };
    auto query = [&](unsigned object, unsigned iid, unsigned out) -> unsigned {
        if (!out) return 0x80004003u; // E_POINTER
        unsigned result = 0;
        if (interface_is(iid, IidUnknown) || interface_is(iid, IidShellExtInit)) result = object;
        else if (interface_is(iid, IidShellPropSheetExt)) result = object + 4;
        Write32(out, result);
        if (!result) return ENoInterface;
        Write32(object + 8, Read32(object + 8) + 1);
        return SOk;
    };
    auto release = [&](unsigned object) -> unsigned {
        const unsigned count = Read32(object + 8) - 1;
        Write32(object + 8, count);
        if (!count) Free(object);
        return count;
    };
    auto fill_combo = [&](unsigned window, unsigned id, const char *const *choices, unsigned count, unsigned chosen) {
        const unsigned text = Allocate(80);
        if (!text) return;
        const unsigned get_args[] = {window, id};
        const unsigned combo = Api("GetDlgItem", get_args);
        for (unsigned i = 0; i < count; ++i)
        {
            PutString(text, choices[i]);
            const unsigned add[] = {combo, CbAddString, 0, text};
            Api("SendMessageA", add);
        }
        const unsigned sel[] = {combo, CbSetCurSel, chosen, 0};
        Api("SendMessageA", sel);
        Free(text);
    };
    auto update_color_summary = [&](unsigned window) {
        const unsigned get_args[] = {window, IdColorSummary};
        const unsigned label = Api("GetDlgItem", get_args);
        if (!label) return;
        char summary[64];
        snprintf(summary, sizeof summary, "Gamma %.2f, Bright %d%%, Con %d%%",
                 float(page_draft.gamma) / 100.0f, page_draft.brightness, page_draft.contrast);
        const unsigned text = Allocate(sizeof summary);
        if (!text) return;
        PutString(text, summary);
        const unsigned set[] = {label, text};
        Api("SetWindowTextA", set);
        Free(text);
    };

    switch (entry - PageEntryBase)
    {
    case PageGetClassObject:
    {
        if (a[2]) Write32(a[2], 0);
        unsigned char id[16];
        if (!Read(a[0], id, 16) || memcmp(id, GlidePageClass, 16)) return ClassENotAvailable;
        if (!interface_is(a[1], IidClassFactory) && !interface_is(a[1], IidUnknown)) return ENoInterface;
        if (!glide->page_factory)
        {
            glide->page_factory = Allocate(4);
            if (!glide->page_factory) return EOutOfMemory;
            Write32(glide->page_factory, factory_table);
        }
        Write32(a[2], glide->page_factory);
        return SOk;
    }
    case PageCanUnloadNow:
        return SFalse;
    case FactoryQuery:
        if (!a[2]) return 0x80004003u;
        Write32(a[2], 0);
        if (!interface_is(a[1], IidClassFactory) && !interface_is(a[1], IidUnknown)) return ENoInterface;
        Write32(a[2], a[0]);
        return SOk;
    case FactoryAddRef:
    case FactoryRelease:
        return 1;
    case FactoryCreate:
    {
        if (!a[3]) return 0x80004003u;
        Write32(a[3], 0);
        if (a[1]) return ClassENoAggregation;
        const unsigned object = Allocate(12);
        if (!object) return EOutOfMemory;
        Write32(object, init_table);
        Write32(object + 4, sheet_table);
        Write32(object + 8, 1);
        const unsigned result = query(object, a[2], a[3]);
        release(object);
        return result;
    }
    case FactoryLock:
        return SOk;
    case InitQuery: return query(a[0], a[1], a[2]);
    case SheetQuery: return query(a[0] - 4, a[1], a[2]);
    case InitAddRef:
    case SheetAddRef:
    {
        const unsigned object = a[0] - (entry - PageEntryBase == SheetAddRef ? 4 : 0);
        Write32(object + 8, Read32(object + 8) + 1);
        return Read32(object + 8);
    }
    case InitRelease: return release(a[0]);
    case SheetRelease: return release(a[0] - 4);
    case InitInitialize:
        return SOk;
    case SheetReplacePage:
        return ENotImpl;
    case SheetAddPages:
    {
        auto keep = [&](unsigned &slot, const std::vector<unsigned char> &bytes) {
            if (!slot && (slot = Allocate(unsigned(bytes.size())))) Store(slot, bytes.data(), bytes.size());
            return slot != 0;
        };
        if (!keep(glide->page_template, GlidePageTemplate()) || !keep(glide->info_template, GlideInfoTemplate())) return EOutOfMemory;
        unsigned procedure = 0;
        if (!NativeProcedure(GlidePageModule(), PageEntries[PageProc].name, 0, &procedure, false)) return EOutOfMemory;
        const unsigned text = Allocate(64);
        if (!text) return EOutOfMemory;
        PutString(text, GlidePageModule());
        const unsigned module_name[] = {text};
        const unsigned instance = ModuleApi("GetModuleHandleA", module_name);
        PutString(text, "COMCTL32.DLL");
        const unsigned comctl = ModuleApi("GetModuleHandleA", module_name);
        PutString(text, "CreatePropertySheetPageA");
        const unsigned lookup[] = {comctl, text};
        const unsigned create = comctl ? ModuleApi("GetProcAddress", lookup) : 0;
        Free(text);
        if (!create)
        {
            Fail("GLIDEPAG.DLL: the property sheet asked for pages without COMCTL32 loaded");
            return ENotImpl;
        }
        for (const unsigned page_template : {glide->page_template, glide->info_template})
        {
            const unsigned page = Allocate(40);
            if (!page) return EOutOfMemory;
            const unsigned fields[10] = {40, 0x1 /* PSP_DLGINDIRECT */, instance, page_template, 0, 0, procedure, 0, 0, 0};
            Store(page, fields, sizeof fields);
            const unsigned create_args[] = {page};
            const unsigned handle = Call(create, create_args, 1);
            Free(page);
            if (!handle) return EOutOfMemory;
            const unsigned add[] = {handle, a[2]};
            if (Call(a[1], add, 2)) continue;
            const unsigned destroy_name = Allocate(32);
            if (destroy_name)
            {
                PutString(destroy_name, "DestroyPropertySheetPage");
                const unsigned find[] = {comctl, destroy_name};
                const unsigned destroy = ModuleApi("GetProcAddress", find);
                Free(destroy_name);
                const unsigned destroy_args[] = {handle};
                if (destroy) Call(destroy, destroy_args, 1);
            }
            break;
        }
        return SOk;
    }
    case PageProc:
    {
        const unsigned window = a[0], message = a[1], wp = a[2], lp = a[3];
        auto item = [&](unsigned id) {
            const unsigned args[] = {window, id};
            return Api("GetDlgItem", args);
        };
        auto send = [&](unsigned to, unsigned msg, unsigned w, unsigned l) {
            const unsigned args[] = {to, msg, w, l};
            return Api("SendMessageA", args);
        };
        auto changed = [&] {
            const unsigned parent_args[] = {window};
            send(Api("GetParent", parent_args), PsmChanged, window, 0);
        };
        auto open_modal = [&](unsigned kind, const std::vector<unsigned char> &bytes) {
            const unsigned tmpl = Allocate(unsigned(bytes.size()));
            if (!tmpl) return false;
            Store(tmpl, bytes.data(), bytes.size());
            unsigned modal_proc = 0;
            bool ok = false;
            if (NativeProcedure(GlidePageModule(), PageEntries[ModalProc].name, 0, &modal_proc, false))
            {
                const unsigned mod_name = Allocate(32);
                if (mod_name)
                {
                    PutString(mod_name, GlidePageModule());
                    const unsigned mh[] = {mod_name};
                    const unsigned inst = ModuleApi("GetModuleHandleA", mh);
                    Free(mod_name);
                    active_modal = kind;
                    const unsigned args[] = {inst, tmpl, window, modal_proc, kind};
                    ok = Api("DialogBoxIndirectParamA", args) == IdOk;
                    active_modal = ModalNone;
                }
            }
            Free(tmpl);
            return ok;
        };
        if (message == WmDrawItem && lp && wp == IdBanner)
        {
            GlidePageBanner(lp);
            return 1;
        }
        if (message == WmInitDialog)
        {
            if (const unsigned info = item(IdInfo))
            {
                GlidePageInfo(item(IdInfoCard), info);
                return 1;
            }
            load_draft();
            if (const unsigned backend = item(IdBackend); backend && gpu_backend)
            {
                char label[96];
                snprintf(label, sizeof label, "Active backend:\n%s", gpu_backend->Name());
                const unsigned text = Allocate(sizeof label);
                if (text)
                {
                    PutString(text, label);
                    const unsigned set[] = {backend, text};
                    Api("SetWindowTextA", set);
                    Free(text);
                }
            }
            fill_combo(window, IdFilter, FilterChoices, 5, ChoiceOf(FilterValues, page_draft.anisotropy, 0));
            fill_combo(window, IdLodBias, LodChoices, 9, ChoiceOf(LodValues, page_draft.lod_bias, 4));
            fill_combo(window, IdVsync, VsyncChoices, 3, ChoiceOf(VsyncValues, page_draft.vsync, 0));
            send(item(IdFrameRate), BmSetCheck, page_draft.frame_rate ? 1 : 0, 0);
            update_color_summary(window);
            return 1;
        }
        if (message == WmCommand)
        {
            const unsigned id = wp & 0xffff, code = wp >> 16;
            const bool list = id == IdFilter || id == IdLodBias || id == IdVsync;
            if (id == IdCopyInfo && code == 0 && gpu_backend)
            {
                char text[640], details[512];
                FormatInfoText(*gpu_backend, details, sizeof details);
                snprintf(text, sizeof text, "Neo98 3D Info\r\nCard: %s\r\n%s\r\n", gpu_backend->Name(), details);
                const unsigned bytes = unsigned(strlen(text) + 1);
                const unsigned open[] = {window};
                if (Api("OpenClipboard", open))
                {
                    Api("EmptyClipboard", nullptr);
                    const unsigned alloc[] = {0x0042 /* GHND */, bytes};
                    if (const unsigned mem = Api("GlobalAlloc", alloc))
                    {
                        const unsigned lock[] = {mem};
                        if (const unsigned ptr = Api("GlobalLock", lock))
                        {
                            Store(ptr, text, bytes);
                            const unsigned unlock[] = {mem};
                            Api("GlobalUnlock", unlock);
                            const unsigned set[] = {1 /* CF_TEXT */, mem};
                            Api("SetClipboardData", set);
                        }
                    }
                    Api("CloseClipboard", nullptr);
                }
                return 1;
            }
            if (id == IdDefaults && code == 0)
            {
                page_draft.ResetDefaults();
                send(item(IdFilter), CbSetCurSel, 0, 0);
                send(item(IdLodBias), CbSetCurSel, 4, 0);
                send(item(IdVsync), CbSetCurSel, 0, 0);
                send(item(IdFrameRate), BmSetCheck, 0, 0);
                update_color_summary(window);
                changed();
            }
            else if (code == 0 && id == IdBtnGlide)
            {
                if (open_modal(ModalGlide, ModalGlideTemplate())) changed();
            }
            else if (code == 0 && id == IdBtnD3d)
            {
                if (open_modal(ModalD3d, ModalD3dTemplate())) changed();
            }
            else if (code == 0 && id == IdBtnOpenGl)
            {
                if (open_modal(ModalOpenGl, ModalOpenGlTemplate())) changed();
            }
            else if (code == 0 && id == IdBtnColor)
            {
                if (open_modal(ModalColor, ModalColorTemplate())) { update_color_summary(window); changed(); }
            }
            else if (code == 0 && id == IdBtnDiag)
            {
                if (open_modal(ModalDiag, ModalDiagTemplate()))
                {
                    send(item(IdFrameRate), BmSetCheck, page_draft.frame_rate ? 1 : 0, 0);
                    changed();
                }
            }
            else if (code == 0 && id == IdBtnProfiles)
            {
                open_modal(ModalProfiles, ModalProfilesTemplate());
            }
            else if ((list && code == 1 /* CBN_SELCHANGE */) || (id == IdFrameRate && code == 0))
            {
                if (id == IdFilter) page_draft.anisotropy = FilterValues[send(item(IdFilter), CbGetCurSel, 0, 0) < 5 ? send(item(IdFilter), CbGetCurSel, 0, 0) : 0];
                if (id == IdLodBias) page_draft.lod_bias = LodValues[send(item(IdLodBias), CbGetCurSel, 0, 0) < 9 ? send(item(IdLodBias), CbGetCurSel, 0, 0) : 4];
                if (id == IdVsync) page_draft.vsync = VsyncValues[send(item(IdVsync), CbGetCurSel, 0, 0) < 3 ? send(item(IdVsync), CbGetCurSel, 0, 0) : 0];
                if (id == IdFrameRate) page_draft.frame_rate = send(item(IdFrameRate), BmGetCheck, 0, 0) == 1 ? 1 : 0;
                changed();
            }
            return 0;
        }
        if (message == WmNotify && lp && Read32(lp + 8) == PsnApply)
        {
            bool stored = true;
            if (item(IdFilter))
            {
                if (!page_draft.loaded) load_draft();
                static const char *const names[] = {
                    "NEO98_SCALE", "NEO98_ANTIALIAS", "NEO98_ANISOTROPY", "NEO98_LOD_BIAS",
                    "NEO98_VSYNC", "NEO98_FRAME_RATE", "NEO98_FIXED_FUNCTION", "NEO98_D3D_NO_TNL",
                    "NEO98_D3D_NO_DXT", "NEO98_D3D_NO_BUMP", "NEO98_GLIDE_MAX_FPS", "NEO98_GLIDE_LFB_MODE",
                    "NEO98_GL_NO_MINIGL", "NEO98_GAMMA", "NEO98_BRIGHTNESS", "NEO98_CONTRAST",
                    "NEO98_TRACE_GLIDE", "NEO98_TRACE_D3D", "NEO98_TRACE_DDHAL",
                    "NEO98_D3D_MODEL", "NEO98_D3D_NO_PS", "NEO98_D3D_NO_VS", "NEO98_D3D_DITHER",
                    "NEO98_UNCAPPED", "NEO98_NO_GLIDE", "NEO98_VOODOO_SCALE", "NEO98_VOODOO_SOFTWARE",
                    "NEO98_NO_OPENGL", "NEO98_GL_NO_BATCH", "NEO98_TRACE_OPENGL", "NEO98_TRACE_PACING",
                };
                const int values[] = {
                    page_draft.scale, page_draft.smooth, page_draft.anisotropy, page_draft.lod_bias,
                    page_draft.vsync, page_draft.frame_rate, page_draft.fixed_function, page_draft.d3d_no_tnl,
                    page_draft.d3d_no_dxt, page_draft.d3d_no_bump, page_draft.glide_max_fps, page_draft.glide_lfb_mode,
                    page_draft.gl_no_minigl, page_draft.gamma, page_draft.brightness, page_draft.contrast,
                    page_draft.trace_glide, page_draft.trace_d3d, page_draft.trace_ddhal,
                    page_draft.d3d_model, page_draft.d3d_no_ps, page_draft.d3d_no_vs, page_draft.d3d_dither,
                    page_draft.uncapped, page_draft.no_glide, page_draft.voodoo_scale, page_draft.voodoo_software,
                    page_draft.no_opengl, page_draft.gl_no_batch, page_draft.trace_opengl, page_draft.trace_pacing,
                };
                stored = GlidePageStore(names, values, sizeof values / sizeof values[0]);
                Load3DSettings();
            }
            const unsigned result[] = {window, 0, stored ? 0u : 2u};
            Api("SetWindowLongA", result);
            return 1;
        }
        return 0;
    }
    case ModalProc:
    {
        const unsigned window = a[0], message = a[1], wp = a[2], lp = a[3];
        auto item = [&](unsigned id) {
            const unsigned args[] = {window, id};
            return Api("GetDlgItem", args);
        };
        auto send = [&](unsigned to, unsigned msg, unsigned w, unsigned l) {
            const unsigned args[] = {to, msg, w, l};
            return Api("SendMessageA", args);
        };
        auto choice = [&](unsigned id, unsigned count, unsigned fallback) {
            const unsigned chosen = send(item(id), CbGetCurSel, 0, 0);
            return chosen < count ? chosen : fallback;
        };
        auto ticked = [&](unsigned id) { return send(item(id), BmGetCheck, 0, 0) == 1 ? 1 : 0; };
        auto end = [&](unsigned code) {
            const unsigned args[] = {window, code};
            Api("EndDialog", args);
            return 1u;
        };
        if (message == WmInitDialog)
        {
            const unsigned kind = lp ? lp : active_modal;
            if (kind == ModalGlide)
            {
                send(item(IdGlideEnable), BmSetCheck, page_draft.no_glide ? 0 : 1, 0);
                fill_combo(window, IdScale, ScaleChoices, 9, unsigned(page_draft.scale < 0 || page_draft.scale > 8 ? 0 : page_draft.scale));
                send(item(IdSmooth), BmSetCheck, page_draft.smooth ? 1 : 0, 0);
                fill_combo(window, IdGlideMaxFps, GlideFpsChoices, 4, ChoiceOf(GlideFpsValues, page_draft.glide_max_fps, 0));
                fill_combo(window, IdGlideLfb, GlideLfbChoices, 3, ChoiceOf(GlideLfbValues, page_draft.glide_lfb_mode, 0));
                fill_combo(window, IdVoodooScale, VoodooScaleChoices, 5, ChoiceOf(VoodooScaleValues, page_draft.voodoo_scale, 0));
                send(item(IdVoodooSw), BmSetCheck, page_draft.voodoo_software ? 1 : 0, 0);
            }
            else if (kind == ModalD3d)
            {
                fill_combo(window, IdD3dModel, D3dModelChoices, 3, ChoiceOf(D3dModelValues, page_draft.d3d_model, 0));
                fill_combo(window, IdShaders, ShaderChoices, 2, page_draft.fixed_function ? 1 : 0);
                send(item(IdD3dPs), BmSetCheck, page_draft.d3d_no_ps ? 0 : 1, 0);
                send(item(IdD3dVs), BmSetCheck, page_draft.d3d_no_vs ? 0 : 1, 0);
                send(item(IdD3dTnl), BmSetCheck, page_draft.d3d_no_tnl ? 0 : 1, 0);
                send(item(IdD3dDxt), BmSetCheck, page_draft.d3d_no_dxt ? 0 : 1, 0);
                send(item(IdD3dBump), BmSetCheck, page_draft.d3d_no_bump ? 0 : 1, 0);
                send(item(IdUncapped), BmSetCheck, page_draft.uncapped ? 1 : 0, 0);
                fill_combo(window, IdD3dDither, DitherChoices, 3, ChoiceOf(DitherValues, page_draft.d3d_dither, 0));
            }
            else if (kind == ModalOpenGl)
            {
                send(item(IdGlEnable), BmSetCheck, page_draft.no_opengl ? 0 : 1, 0);
                send(item(IdGlBatch), BmSetCheck, page_draft.gl_no_batch ? 0 : 1, 0);
                send(item(IdGlMiniGl), BmSetCheck, page_draft.gl_no_minigl ? 0 : 1, 0);
            }
            else if (kind == ModalColor)
            {
                fill_combo(window, IdGamma, GammaChoices, 8, ChoiceOf(GammaValues, page_draft.gamma, 2));
                fill_combo(window, IdBrightness, BrightnessChoices, 6, ChoiceOf(BrightnessValues, page_draft.brightness, 2));
                fill_combo(window, IdContrast, ContrastChoices, 6, ChoiceOf(ContrastValues, page_draft.contrast, 2));
            }
            else if (kind == ModalDiag)
            {
                send(item(IdTraceGlide), BmSetCheck, page_draft.trace_glide ? 1 : 0, 0);
                send(item(IdTraceD3d), BmSetCheck, page_draft.trace_d3d ? 1 : 0, 0);
                send(item(IdTraceDdhal), BmSetCheck, page_draft.trace_ddhal ? 1 : 0, 0);
                send(item(IdTraceGl), BmSetCheck, page_draft.trace_opengl ? 1 : 0, 0);
                send(item(IdTracePacing), BmSetCheck, page_draft.trace_pacing ? 1 : 0, 0);
                send(item(IdDiagFps), BmSetCheck, page_draft.frame_rate ? 1 : 0, 0);
            }
            else if (kind == ModalProfiles)
            {
                static const char *const prof_aniso[] = {"Use global", "App default", "2x", "4x", "8x", "16x"};
                static const char *const prof_shaders[] = {"Use global", "PS 1.4 / VS 1.1", "Fixed-function"};
                static const char *const prof_vsync[] = {"Use global", "Force On", "Force Off"};
                static const char *const prof_scale[] = {"Use global", "Auto", "1x", "2x", "3x", "4x"};
                fill_combo(window, IdProfAniso, prof_aniso, 6, 0);
                fill_combo(window, IdProfShaders, prof_shaders, 3, 0);
                fill_combo(window, IdProfVsync, prof_vsync, 3, 0);
                fill_combo(window, IdProfScale, prof_scale, 6, 0);
                // Populate saved profile subkeys from HKLM\Software\NEO98\Profiles.
                Registry::Store &store = Registry::System();
                unsigned root = Registry::Missing;
                bool created = false;
                if (!store.Open(store.roots[2], "Software\\NEO98\\Profiles", false, root, created))
                {
                    const unsigned text = Allocate(80);
                    if (text)
                    {
                        const unsigned list = item(IdProfList);
                        for (unsigned i = 0; i < 64; ++i)
                        {
                            unsigned subnode = Registry::Missing;
                            if (store.EnumKey(root, i, subnode)) break;
                            char full[192] = {};
                            if (!store.Path(subnode, full, sizeof full)) continue;
                            const char *slash = strrchr(full, '\\');
                            const char *leaf = slash ? slash + 1 : full;
                            PutString(text, leaf);
                            send(list, CbAddString, 0, text);
                        }
                        Free(text);
                        send(list, CbSetCurSel, 0, 0);
                    }
                }
            }
            return 1;
        }
        if (message == WmCommand)
        {
            const unsigned id = wp & 0xffff, code = wp >> 16;
            if (code != 0) return 0;
            if (id == IdCancel) return end(IdCancel);
            if (active_modal == ModalProfiles)
            {
                const unsigned text = Allocate(256);
                if (!text) return 1;
                char exe[64] = {};
                auto read_exe = [&] {
                    const unsigned args[] = {item(IdProfExe), text, 63};
                    if (Api("GetWindowTextA", args))
                        Read(text, exe, sizeof exe - 1);
                    exe[sizeof exe - 1] = 0;
                };
                if (id == IdProfAdd)
                {
                    read_exe();
                    if (exe[0])
                    {
                        PutString(text, exe);
                        const unsigned idx = send(item(IdProfList), CbAddString, 0, text);
                        send(item(IdProfList), CbSetCurSel, idx, 0);
                    }
                }
                else if (id == IdProfRemove)
                {
                    const unsigned list = item(IdProfList);
                    const unsigned sel = send(list, CbGetCurSel, 0, 0);
                    if (sel != ~0u)
                    {
                        const unsigned get_args[] = {list, 0x148 /* CB_GETLBTEXT */, sel, text};
                        Api("SendMessageA", get_args);
                        Read(text, exe, sizeof exe - 1);
                        char path[160];
                        snprintf(path, sizeof path, "Software\\NEO98\\Profiles\\%s", exe);
                        PutString(text, path);
                        const unsigned del_args[] = {0x80000002u, text};
                        Api("RegDeleteKeyA", del_args);
                        const unsigned rem_args[] = {list, 0x144 /* CB_DELETESTRING */, sel, 0};
                        Api("SendMessageA", rem_args);
                    }
                }
                else if (id == IdProfSave)
                {
                    read_exe();
                    if (!exe[0])
                    {
                        const unsigned list = item(IdProfList);
                        const unsigned sel = send(list, CbGetCurSel, 0, 0);
                        if (sel != ~0u)
                        {
                            const unsigned get_args[] = {list, 0x148 /* CB_GETLBTEXT */, sel, text};
                            Api("SendMessageA", get_args);
                            Read(text, exe, sizeof exe - 1);
                        }
                    }
                    if (exe[0])
                    {
                        char path[160];
                        snprintf(path, sizeof path, "Software\\NEO98\\Profiles\\%s", exe);
                        PutString(text, path);
                        const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 200, text + 204};
                        if (!Api("RegCreateKeyExA", create))
                        {
                            const unsigned key = Read32(text + 200);
                            auto save_int = [&](const char *name, int value) {
                                char num[16];
                                snprintf(num, sizeof num, "%d", value);
                                PutString(text + 160, name);
                                PutString(text + 180, num);
                                const unsigned vargs[] = {key, text + 160, 0, 1, text + 180, unsigned(strlen(num) + 1)};
                                Api("RegSetValueExA", vargs);
                            };
                            const unsigned a_sel = choice(IdProfAniso, 6, 0);
                            static const int a_vals[] = {-1, 0, 2, 4, 8, 16};
                            const unsigned s_sel = choice(IdProfShaders, 3, 0);
                            static const int s_vals[] = {-1, 0, 1};
                            const unsigned v_sel = choice(IdProfVsync, 3, 0);
                            static const int v_vals[] = {-2, 1, 0};
                            const unsigned g_sel = choice(IdProfScale, 6, 0);
                            static const int g_vals[] = {-1, 0, 1, 2, 3, 4};
                            if (a_vals[a_sel] >= 0) save_int("NEO98_ANISOTROPY", a_vals[a_sel]);
                            if (s_vals[s_sel] >= 0) save_int("NEO98_FIXED_FUNCTION", s_vals[s_sel]);
                            if (v_vals[v_sel] >= -1) save_int("NEO98_VSYNC", v_vals[v_sel]);
                            if (g_vals[g_sel] >= 0) save_int("NEO98_SCALE", g_vals[g_sel]);
                            save_int("NEO98_D3D_NO_BUMP", ticked(IdProfNoBump));
                            save_int("NEO98_D3D_NO_TNL", ticked(IdProfNoTnl));
                            save_int("NEO98_D3D_NO_DXT", ticked(IdProfNoDxt));
                            const unsigned close[] = {key};
                            Api("RegCloseKey", close);
                        }
                    }
                    Free(text);
                    return end(IdOk);
                }
                Free(text);
                return 1;
            }
            if (id == IdModalDefaults)
            {
                if (active_modal == ModalGlide)
                {
                    send(item(IdGlideEnable), BmSetCheck, 1, 0);
                    send(item(IdScale), CbSetCurSel, 0, 0);
                    send(item(IdSmooth), BmSetCheck, 0, 0);
                    send(item(IdGlideMaxFps), CbSetCurSel, 0, 0);
                    send(item(IdGlideLfb), CbSetCurSel, 0, 0);
                    send(item(IdVoodooScale), CbSetCurSel, 0, 0);
                    send(item(IdVoodooSw), BmSetCheck, 0, 0);
                }
                else if (active_modal == ModalD3d)
                {
                    send(item(IdD3dModel), CbSetCurSel, 0, 0);
                    send(item(IdShaders), CbSetCurSel, 0, 0);
                    send(item(IdD3dPs), BmSetCheck, 1, 0);
                    send(item(IdD3dVs), BmSetCheck, 1, 0);
                    send(item(IdD3dTnl), BmSetCheck, 1, 0);
                    send(item(IdD3dDxt), BmSetCheck, 1, 0);
                    send(item(IdD3dBump), BmSetCheck, 1, 0);
                    send(item(IdUncapped), BmSetCheck, 0, 0);
                    send(item(IdD3dDither), CbSetCurSel, 0, 0);
                }
                else if (active_modal == ModalOpenGl)
                {
                    send(item(IdGlEnable), BmSetCheck, 1, 0);
                    send(item(IdGlBatch), BmSetCheck, 1, 0);
                    send(item(IdGlMiniGl), BmSetCheck, 1, 0);
                }
                else if (active_modal == ModalColor)
                {
                    send(item(IdGamma), CbSetCurSel, 2, 0);
                    send(item(IdBrightness), CbSetCurSel, 2, 0);
                    send(item(IdContrast), CbSetCurSel, 2, 0);
                }
                else if (active_modal == ModalDiag)
                {
                    send(item(IdTraceGlide), BmSetCheck, 0, 0);
                    send(item(IdTraceD3d), BmSetCheck, 0, 0);
                    send(item(IdTraceDdhal), BmSetCheck, 0, 0);
                    send(item(IdTraceGl), BmSetCheck, 0, 0);
                    send(item(IdTracePacing), BmSetCheck, 0, 0);
                    send(item(IdDiagFps), BmSetCheck, 0, 0);
                }
                return 1;
            }
            if (id == IdOk)
            {
                if (active_modal == ModalGlide)
                {
                    page_draft.no_glide = ticked(IdGlideEnable) ? 0 : 1;
                    page_draft.scale = int(choice(IdScale, 9, 0));
                    page_draft.smooth = ticked(IdSmooth);
                    page_draft.glide_max_fps = GlideFpsValues[choice(IdGlideMaxFps, 4, 0)];
                    page_draft.glide_lfb_mode = GlideLfbValues[choice(IdGlideLfb, 3, 0)];
                    page_draft.voodoo_scale = VoodooScaleValues[choice(IdVoodooScale, 5, 0)];
                    page_draft.voodoo_software = ticked(IdVoodooSw);
                }
                else if (active_modal == ModalD3d)
                {
                    page_draft.d3d_model = D3dModelValues[choice(IdD3dModel, 3, 0)];
                    page_draft.fixed_function = int(choice(IdShaders, 2, 0));
                    page_draft.d3d_no_ps = ticked(IdD3dPs) ? 0 : 1;
                    page_draft.d3d_no_vs = ticked(IdD3dVs) ? 0 : 1;
                    page_draft.d3d_no_tnl = ticked(IdD3dTnl) ? 0 : 1;
                    page_draft.d3d_no_dxt = ticked(IdD3dDxt) ? 0 : 1;
                    page_draft.d3d_no_bump = ticked(IdD3dBump) ? 0 : 1;
                    page_draft.uncapped = ticked(IdUncapped);
                    page_draft.d3d_dither = DitherValues[choice(IdD3dDither, 3, 0)];
                }
                else if (active_modal == ModalOpenGl)
                {
                    page_draft.no_opengl = ticked(IdGlEnable) ? 0 : 1;
                    page_draft.gl_no_batch = ticked(IdGlBatch) ? 0 : 1;
                    page_draft.gl_no_minigl = ticked(IdGlMiniGl) ? 0 : 1;
                }
                else if (active_modal == ModalColor)
                {
                    page_draft.gamma = GammaValues[choice(IdGamma, 8, 2)];
                    page_draft.brightness = BrightnessValues[choice(IdBrightness, 6, 2)];
                    page_draft.contrast = ContrastValues[choice(IdContrast, 6, 2)];
                }
                else if (active_modal == ModalDiag)
                {
                    page_draft.trace_glide = ticked(IdTraceGlide);
                    page_draft.trace_d3d = ticked(IdTraceD3d);
                    page_draft.trace_ddhal = ticked(IdTraceDdhal);
                    page_draft.trace_opengl = ticked(IdTraceGl);
                    page_draft.trace_pacing = ticked(IdTracePacing);
                    page_draft.frame_rate = ticked(IdDiagFps);
                }
                return end(IdOk);
            }
        }
        return 0;
    }
    default:
        Fail("GLIDEPAG.DLL: unknown entry");
        return ENotImpl;
    }
}
