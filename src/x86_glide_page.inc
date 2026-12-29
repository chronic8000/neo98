// SPDX-License-Identifier: GPL-2.0-or-later
// GLIDEPAG.DLL, the page "Glide" of the display properties. A card vendor added its page to DESK.CPL as a shell
// extension: the handler under Controls Folder\Display\shellex\
// PropertySheetHandlers names a CLSID, its InprocServer32 a DLL, and the
// shell asks that DLL's DllGetClassObject for an object with IShellExtInit
// and IShellPropSheetExt. This is that DLL, next to the driver it sets:
// the class factory and the extension are guest memory whose method tables
// are gates of this module, the page is a dialog template built here, and
// the page procedure writes NEO98_SCALE and NEO98_ANTIALIAS into the key
// the driver reads (GlideRegistryString). tools/win98_glide_driver.py
// registers the handler the way the driver's setup did.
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
    // the DLGPROC of the page
    {"GlidePageProc", 4},
};
enum : unsigned
{
    PageGetClassObject, PageCanUnloadNow, FactoryQuery, FactoryAddRef, FactoryRelease, FactoryCreate, FactoryLock,
    InitQuery, InitAddRef, InitRelease, InitInitialize, SheetQuery, SheetAddRef, SheetRelease, SheetAddPages,
    SheetReplacePage, PageProc, PageEntryCount
};
static_assert(sizeof PageEntries / sizeof PageEntries[0] == PageEntryCount, "entry table");
constexpr unsigned PageEntryBase = 0x1000;

// The controls of the pages.
constexpr unsigned IdScale = 101, IdSmooth = 102, IdAniso = 103, IdLodBias = 104, IdProfile = 105, IdFpsOsd = 106;
constexpr unsigned IdSplash = 107, IdReset = 108, IdDefaults = 109, IdGlideEnable = 110, IdMiniGlEnable = 111, IdVsync = 112;
constexpr unsigned IdGamma = 201, IdBrightness = 202, IdContrast = 203, IdColorDefaults = 204;
constexpr unsigned IdInfoText = 301, IdAdapter = 302;
constexpr unsigned WmPaint = 0x000f, WmInitDialog = 0x0110, WmCommand = 0x0111, WmNotify = 0x004e;
constexpr unsigned CbAddString = 0x143, CbGetCurSel = 0x147, CbSetCurSel = 0x14e;
constexpr unsigned BmGetCheck = 0xf0, BmSetCheck = 0xf1;
constexpr unsigned PsmChanged = 0x468, PsnApply = 0xffffff36u;
constexpr unsigned PageKind3D = 0, PageKindColor = 1, PageKindInfo = 2;
const char *const ScaleChoices[] = {"Automatic, as large as the window allows",
                                    "1 x, the program's own resolution",
                                    "2 x", "3 x", "4 x", "5 x", "6 x", "7 x", "8 x"};
const char *const AnisoChoices[] = {"Application default", "2 x", "4 x", "8 x", "16 x"};
const int AnisoValues[] = {0, 2, 4, 8, 16};
const char *const LodBiasChoices[] = {"-1.0 (sharpest)", "-0.5", "0.0 (default)", "+0.5", "+1.0 (softer)"};
const int LodBiasValues[] = {-10, -5, 0, 5, 10};
const char *const ProfileChoices[] = {"Auto (PS 1.4 / VS 1.1)", "Fixed-function only (GeForce 2 MX)"};
const char *const GammaChoices[] = {"0.80 (darker)", "0.90", "1.00 (default)", "1.10", "1.25", "1.50 (brighter)"};
const int GammaValues[] = {80, 90, 100, 110, 125, 150};
const char *const BrightnessChoices[] = {"-20%", "-10%", "0% (default)", "+10%", "+20%"};
const int BrightnessValues[] = {-20, -10, 0, 10, 20};
const char *const ContrastChoices[] = {"80%", "90%", "100% (default)", "110%", "120%"};
const int ContrastValues[] = {80, 90, 100, 110, 120};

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
std::vector<unsigned char> GlidePageTemplate()
{
    TemplateWriter t;
    // WS_CHILD | WS_CAPTION | WS_DISABLED | DS_SETFONT, classic 3dfx Tools layout.
    t.Long(0x48c00040u);
    t.Long(0);
    t.Word(20); // items
    t.Word(0); t.Word(0); t.Word(246); t.Word(216);
    t.Word(0); t.Word(0);
    t.Text("Neo98 3D");
    t.Word(8);
    t.Text("MS Sans Serif");
    constexpr unsigned Button = 0x80, Static = 0x82, Combo = 0x85;
    // Top-left holds the painted 180x44 Neo98 3D Tools banner (~110x28 DLUs).
    t.Item(0x0, 128, 7, 111, 28, 0xffff, Static,
           "These settings control 3D quality, filtering and compatibility.");
    t.Item(0x7, 7, 38, 232, 82, 0xffff, Button, "Direct3D");
    t.Item(0x0, 14, 52, 48, 8, 0xffff, Static, "&Anisotropy:");
    t.Item(0x00210003u, 66, 50, 164, 100, IdAniso, Combo, "");
    t.Item(0x0, 14, 70, 48, 8, 0xffff, Static, "&LOD bias:");
    t.Item(0x00210003u, 66, 68, 164, 100, IdLodBias, Combo, "");
    t.Item(0x0, 14, 88, 48, 8, 0xffff, Static, "&Profile:");
    t.Item(0x00210003u, 66, 86, 164, 80, IdProfile, Combo, "");
    t.Item(0x00010003u, 14, 106, 114, 10, IdFpsOsd, Button, "Show &FPS counter overlay");
    t.Item(0x00010003u, 130, 106, 104, 10, IdVsync, Button, "Enable &VSync (60 Hz)");
    t.Item(0x7, 7, 124, 232, 64, 0xffff, Button, "OpenGL / Glide (3dfx Voodoo)");
    t.Item(0x0, 14, 138, 48, 8, 0xffff, Static, "&Multiple:");
    t.Item(0x00210003u, 66, 136, 164, 120, IdScale, Combo, "");
    t.Item(0x00010003u, 14, 155, 114, 10, IdSmooth, Button, "&Smooth edges (4x AA)");
    t.Item(0x00010003u, 130, 155, 104, 10, IdSplash, Button, "Glide s&plash screen");
    t.Item(0x00010003u, 14, 170, 114, 10, IdGlideEnable, Button, "Enable &Glide 2/3");
    t.Item(0x00010003u, 130, 170, 104, 10, IdMiniGlEnable, Button, "Enable &3DFXVGL");
    t.Item(0x0, 7, 193, 96, 10, 0xffff, Static, "Changes apply on next launch.");
    t.Item(0x00010000u, 106, 191, 64, 14, IdReset, Button, "&Reset Previous");
    t.Item(0x00010000u, 175, 191, 64, 14, IdDefaults, Button, "Factory &Defaults");
    return t.bytes;
}
std::vector<unsigned char> GlideColorTemplate()
{
    TemplateWriter t;
    t.Long(0x48c00040u);
    t.Long(0);
    t.Word(10); // items
    t.Word(0); t.Word(0); t.Word(246); t.Word(216);
    t.Word(0); t.Word(0);
    t.Text("3D Color");
    t.Word(8);
    t.Text("MS Sans Serif");
    constexpr unsigned Button = 0x80, Static = 0x82, Combo = 0x85;
    t.Item(0x0, 128, 7, 111, 28, 0xffff, Static,
           "Adjust gamma, brightness and contrast for the 3D display output.");
    t.Item(0x7, 7, 42, 232, 92, 0xffff, Button, "Display Color");
    t.Item(0x0, 14, 60, 52, 8, 0xffff, Static, "&Gamma:");
    t.Item(0x00210003u, 70, 58, 160, 100, IdGamma, Combo, "");
    t.Item(0x0, 14, 84, 52, 8, 0xffff, Static, "&Brightness:");
    t.Item(0x00210003u, 70, 82, 160, 100, IdBrightness, Combo, "");
    t.Item(0x0, 14, 108, 52, 8, 0xffff, Static, "&Contrast:");
    t.Item(0x00210003u, 70, 106, 160, 100, IdContrast, Combo, "");
    t.Item(0x0, 7, 142, 232, 20, 0xffff, Static,
           "Color adjustments apply through the Vulkan presentation pass.");
    t.Item(0x00010000u, 175, 191, 64, 14, IdColorDefaults, Button, "Factory &Defaults");
    return t.bytes;
}
std::vector<unsigned char> GlideInfoTemplate()
{
    TemplateWriter t;
    t.Long(0x48c00040u);
    t.Long(0);
    t.Word(6); // items
    t.Word(0); t.Word(0); t.Word(246); t.Word(216);
    t.Word(0); t.Word(0);
    t.Text("3D Info");
    t.Word(8);
    t.Text("MS Sans Serif");
    constexpr unsigned Button = 0x80, Static = 0x82, Combo = 0x85;
    t.Item(0x0, 128, 7, 111, 28, 0xffff, Static,
           "Neo98 Hardware Display Driver and 3D acceleration status.");
    t.Item(0x7, 7, 40, 232, 112, 0xffff, Button, "Adapter and Driver Information");
    t.Item(0x0, 16, 54, 214, 92, IdInfoText, Static, "");
    t.Item(0x7, 7, 156, 232, 46, 0xffff, Button, "Preferred GPU / Vulkan Adapter (next launch)");
    t.Item(0x00210003u, 14, 170, 216, 100, IdAdapter, Combo, "");
    t.Item(0x0, 14, 188, 216, 10, 0xffff, Static, "Auto prefers a dedicated GPU (NVIDIA / AMD / Intel Arc).");
    return t.bytes;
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

bool Application::GlidePageStore(int scale, bool smooth)
{
    const unsigned text = Allocate(600);
    if (!text) return false;
    PutString(text, "System\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide");
    const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 400, text + 404};
    bool stored = false;
        if (!Api("RegCreateKeyExA", create))
    {
        const unsigned key = Read32(text + 400);
        auto write_str = [&](const char *name, const char *val) {
            PutString(text + 300, name);
            PutString(text + 340, val);
            const unsigned args[] = {key, text + 300, 0, 1, text + 340, unsigned(strlen(val) + 1)};
            return !Api("RegSetValueExA", args);
        };
        char number[16];
        snprintf(number, sizeof number, "%d", scale);
        stored = write_str("NEO98_SCALE", number);
        stored = write_str("NEO98_ANTIALIAS", smooth ? "1" : "0") && stored;
        const unsigned close[] = {key};
        Api("RegCloseKey", close);
    }
    Free(text);
    return stored;
}

unsigned Application::GlidePageApi(unsigned entry, const unsigned *a)
{
    const unsigned tables = GlidePageTables();
    if (!tables) return EOutOfMemory;
    // The settings the page shows: the value of the driver's key, 0 when it
    // is not there.
    auto setting = [&](const char *value) {
        char text[32];
        return GlideRegistryString(value, text, sizeof text) ? atoi(text) : 0;
    };
    const unsigned factory_table = tables + 4 * FactoryQuery, init_table = tables + 4 * InitQuery,
                   sheet_table = tables + 4 * SheetQuery;
    // IID_* differ only in the first long; the rest is C000-000000000046.
    auto interface_is = [&](unsigned iid, unsigned first) {
        unsigned char id[16];
        static const unsigned char tail[12] = {0, 0, 0, 0, 0xc0, 0, 0, 0, 0, 0, 0, 0x46};
        return Read(iid, id, 16) && Read32(iid) == first && !memcmp(id + 4, tail, 12);
    };
    // The extension: +0 IShellExtInit, +4 IShellPropSheetExt, +8 references.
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
    switch (entry - PageEntryBase)
    {
    case PageGetClassObject:
    {
        // (rclsid, riid, ppv)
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
        // The module is native and stays; the shell may keep asking.
        return SFalse;
    case FactoryQuery:
        if (!a[2]) return 0x80004003u;
        Write32(a[2], 0);
        if (!interface_is(a[1], IidClassFactory) && !interface_is(a[1], IidUnknown)) return ENoInterface;
        Write32(a[2], a[0]);
        return SOk;
    case FactoryAddRef:
    case FactoryRelease:
        // The one factory of the process lives as long as the process.
        return 1;
    case FactoryCreate:
    {
        // (this, outer, riid, ppv)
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
        // The display has no folder or data object to look at.
        return SOk;
    case SheetReplacePage:
        return ENotImpl;
    case SheetAddPages:
    {
        // (this, lpfnAddPage, lParam): three PROPSHEETPAGEA tabs (3D, Color, Info).
        auto ensure_tpl = [&](unsigned &slot, std::vector<unsigned char> (*maker)()) -> bool {
            if (slot) return true;
            const auto bytes = maker();
            slot = Allocate(unsigned(bytes.size()));
            if (!slot) return false;
            Store(slot, bytes.data(), bytes.size());
            return true;
        };
        if (!ensure_tpl(glide->page_template, GlidePageTemplate) ||
            !ensure_tpl(glide->color_template, GlideColorTemplate) ||
            !ensure_tpl(glide->info_template, GlideInfoTemplate))
            return EOutOfMemory;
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
        const unsigned templates[3] = {glide->page_template, glide->color_template, glide->info_template};
        for (unsigned kind = 0; kind < 3; ++kind)
        {
            const unsigned page = Allocate(40);
            if (!page) return EOutOfMemory;
            const unsigned fields[10] = {40, 0x1 /* PSP_DLGINDIRECT */, instance, templates[kind], 0, 0, procedure, kind, 0, 0};
            Store(page, fields, sizeof fields);
            const unsigned create_args[] = {page};
            const unsigned handle = Call(create, create_args, 1);
            Free(page);
            if (!handle) return EOutOfMemory;
            const unsigned add[] = {handle, a[2]};
            if (!Call(a[1], add, 2))
            {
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
            }
        }
        return SOk;
    }
    case PageProc:
    {
        // (hwnd, message, wParam, lParam)
        const unsigned window = a[0], message = a[1], wp = a[2], lp = a[3];
        auto item = [&](unsigned id) {
            const unsigned args[] = {window, id};
            return Api("GetDlgItem", args);
        };
        auto send = [&](unsigned to, unsigned msg, unsigned w, unsigned l) {
            const unsigned args[] = {to, msg, w, l};
            return Api("SendMessageA", args);
        };
        auto load_3d = [&]() {
            const int scale = setting("NEO98_SCALE");
            send(item(IdScale), CbSetCurSel, unsigned(scale < 0 || scale > 8 ? 0 : scale), 0);
            send(item(IdSmooth), BmSetCheck, setting("NEO98_ANTIALIAS") > 0 ? 1 : 0, 0);
            const int aniso = setting("NEO98_ANISOTROPY");
            unsigned aniso_sel = 0;
            for (unsigned i = 0; i < 5; ++i) if (AnisoValues[i] == aniso) aniso_sel = i;
            send(item(IdAniso), CbSetCurSel, aniso_sel, 0);
            const int lod = setting("NEO98_LOD_BIAS");
            unsigned lod_sel = 2;
            for (unsigned i = 0; i < 5; ++i) if (LodBiasValues[i] == lod) lod_sel = i;
            send(item(IdLodBias), CbSetCurSel, lod_sel, 0);
            send(item(IdProfile), CbSetCurSel, setting("NEO98_D3D_PROFILE") > 0 ? 1u : 0u, 0);
            send(item(IdFpsOsd), BmSetCheck, setting("NEO98_FPS_OSD") > 0 ? 1 : 0, 0);
            send(item(IdSplash), BmSetCheck, setting("NEO98_GLIDE_SPLASH") > 0 ? 1 : 0, 0);
            char reg_buf[32];
            const int glide_en = GlideRegistryString("NEO98_GLIDE_ENABLE", reg_buf, sizeof reg_buf) ? atoi(reg_buf) : 1;
            const int minigl_en = GlideRegistryString("NEO98_3DFX_MINIGL", reg_buf, sizeof reg_buf) ? atoi(reg_buf) : 1;
            const int vsync_en = GlideRegistryString("NEO98_VSYNC", reg_buf, sizeof reg_buf) ? atoi(reg_buf) : 1;
            send(item(IdGlideEnable), BmSetCheck, glide_en != 0 ? 1 : 0, 0);
            send(item(IdMiniGlEnable), BmSetCheck, minigl_en != 0 ? 1 : 0, 0);
            send(item(IdVsync), BmSetCheck, vsync_en != 0 ? 1 : 0, 0);
        };
        auto load_color = [&]() {
            const int gam = setting("NEO98_GAMMA");
            unsigned gsel = 2;
            for (unsigned i = 0; i < 6; ++i) if (GammaValues[i] == gam) gsel = i;
            send(item(IdGamma), CbSetCurSel, gsel, 0);
            const int bri = setting("NEO98_BRIGHTNESS");
            unsigned bsel = 2;
            for (unsigned i = 0; i < 5; ++i) if (BrightnessValues[i] == bri) bsel = i;
            send(item(IdBrightness), CbSetCurSel, bsel, 0);
            const int con = setting("NEO98_CONTRAST");
            unsigned csel = 2;
            for (unsigned i = 0; i < 5; ++i) if (ContrastValues[i] == con) csel = i;
            send(item(IdContrast), CbSetCurSel, csel, 0);
        };
        auto set_page_kind = [&](unsigned kind) {
            const unsigned args[] = {window, 0xffffffebu /* GWL_USERDATA */, kind};
            Api("SetWindowLongA", args);
        };
        auto get_page_kind = [&]() {
            const unsigned args[] = {window, 0xffffffebu /* GWL_USERDATA */};
            return Api("GetWindowLongA", args);
        };
        if (message == WmPaint)
        {
            const unsigned ps = Allocate(64);
            const unsigned bi = Allocate(40);
            const unsigned px = Allocate(sizeof(GlideBanner::Pixels));
            if (ps && bi && px)
            {
                const unsigned bp_args[] = {window, ps};
                const unsigned hdc = Api("BeginPaint", bp_args);
                if (hdc)
                {
                    unsigned hdr[10] = {40, GlideBanner::Width, GlideBanner::Height, 0x00180001u, 0, sizeof(GlideBanner::Pixels), 0, 0, 0, 0};
                    Store(bi, hdr, sizeof hdr);
                    Store(px, GlideBanner::Pixels, sizeof(GlideBanner::Pixels));
                    const unsigned dib_args[] = {hdc, 10, 10, GlideBanner::Width, GlideBanner::Height,
                                                 0, 0, 0, GlideBanner::Height, px, bi, 0};
                    Api("SetDIBitsToDevice", dib_args);
                    const unsigned ep_args[] = {window, ps};
                    Api("EndPaint", ep_args);
                }
            }
            if (px) Free(px);
            if (bi) Free(bi);
            if (ps) Free(ps);
            return 0;
        }
        if (message == WmInitDialog)
        {
            const unsigned kind = lp ? Read32(lp + 28) /* PROPSHEETPAGEA::lParam */ : PageKind3D;
            set_page_kind(kind);
            const unsigned text = Allocate(512);
            if (!text) return 1;
            auto fill_combo = [&](unsigned id, const char *const *choices, unsigned n) {
                const unsigned combo = item(id);
                for (unsigned i = 0; i < n; ++i)
                {
                    PutString(text, choices[i]);
                    send(combo, CbAddString, 0, text);
                }
            };
            if (kind == PageKind3D)
            {
                fill_combo(IdScale, ScaleChoices, 9);
                fill_combo(IdAniso, AnisoChoices, 5);
                fill_combo(IdLodBias, LodBiasChoices, 5);
                fill_combo(IdProfile, ProfileChoices, 2);
                load_3d();
            }
            else if (kind == PageKindColor)
            {
                fill_combo(IdGamma, GammaChoices, 6);
                fill_combo(IdBrightness, BrightnessChoices, 5);
                fill_combo(IdContrast, ContrastChoices, 5);
                load_color();
            }
            else if (kind == PageKindInfo)
            {
                char info[640];
                const int aniso = setting("NEO98_ANISOTROPY");
                const int lod = setting("NEO98_LOD_BIAS");
                const int gam = setting("NEO98_GAMMA");
                const bool ff = setting("NEO98_D3D_PROFILE") > 0;
                snprintf(info, sizeof info,
                         "Driver: Neo98 3D Display Driver (GLIDEPAG / NEO98DX)\r\n"
                         "Backend: %s\r\n"
                         "Max Point Size: %.0f px | Anisotropy: %s | LOD: %.1f\r\n"
                         "Profile: %s | Gamma: %.2f\r\n\r\n"
                         "Supported 3D APIs:\r\n"
                         "  - DirectDraw & Direct3D 5 / 6 / 7 / 8 / 9\r\n"
                         "  - OpenGL (NEO98GL32.DLL)\r\n"
                         "  - 3dfx MiniGL (3DFXVGL.DLL): %s\r\n"
                         "  - 3dfx Glide 2/3 (GLIDE2X/3X.DLL): %s",
                         gpu_backend ? gpu_backend->Name() : "Software / None",
                         gpu_backend ? gpu_backend->MaxPointSize() : 1.0f,
                         aniso > 1 ? (aniso == 16 ? "16x" : aniso == 8 ? "8x" : aniso == 4 ? "4x" : "2x") : "Auto",
                         float(lod) / 10.0f,
                         ff ? "Fixed-function (GF2 MX)" : "PS 1.4 / VS 1.1",
                         float(gam > 0 ? gam : 100) / 100.0f,
                         GlideMiniGlEnabled() ? "Enabled" : "Disabled",
                         GlideEnabled() ? "Enabled" : "Disabled");
                PutString(text, info);
                const unsigned st_args[] = {item(IdInfoText), text};
                Api("SetWindowTextA", st_args);
                const unsigned combo = item(IdAdapter);
                PutString(text, "Auto (prefer dedicated GPU)");
                send(combo, CbAddString, 0, text);
                const unsigned count = gpu_backend ? gpu_backend->AdapterCount() : 0;
                const char *pref = gpu_backend ? gpu_backend->PreferredAdapter() : "";
                unsigned sel = 0;
                for (unsigned i = 0; i < count; ++i)
                {
                    const char *aname = gpu_backend->AdapterName(i);
                    PutString(text, aname);
                    send(combo, CbAddString, 0, text);
                    if (pref && *pref && strstr(aname, pref))
                        sel = i + 1;
                }
                send(combo, CbSetCurSel, sel, 0);
            }
            Free(text);
            return 1;
        }
        if (message == WmCommand)
        {
            const unsigned id = wp & 0xffff, code = wp >> 16;
            const unsigned parent_args[] = {window};
            if (id == IdReset && code == 0)
            {
                load_3d();
                return 0;
            }
            if (id == IdDefaults && code == 0)
            {
                send(item(IdScale), CbSetCurSel, 0, 0);
                send(item(IdSmooth), BmSetCheck, 0, 0);
                send(item(IdAniso), CbSetCurSel, 0, 0);
                send(item(IdLodBias), CbSetCurSel, 2, 0);
                send(item(IdProfile), CbSetCurSel, 0, 0);
                send(item(IdFpsOsd), BmSetCheck, 0, 0);
                send(item(IdSplash), BmSetCheck, 0, 0);
                send(item(IdGlideEnable), BmSetCheck, 1, 0);
                send(item(IdMiniGlEnable), BmSetCheck, 1, 0);
                send(item(IdVsync), BmSetCheck, 1, 0);
                send(Api("GetParent", parent_args), PsmChanged, window, 0);
                return 0;
            }
            if (id == IdColorDefaults && code == 0)
            {
                send(item(IdGamma), CbSetCurSel, 2, 0);
                send(item(IdBrightness), CbSetCurSel, 2, 0);
                send(item(IdContrast), CbSetCurSel, 2, 0);
                send(Api("GetParent", parent_args), PsmChanged, window, 0);
                return 0;
            }
            const bool combo_changed = (id == IdScale || id == IdAniso || id == IdLodBias || id == IdProfile ||
                                        id == IdGamma || id == IdBrightness || id == IdContrast || id == IdAdapter) && code == 1;
            const bool check_changed = (id == IdSmooth || id == IdFpsOsd || id == IdSplash ||
                                        id == IdGlideEnable || id == IdMiniGlEnable || id == IdVsync) && code == 0;
            if (combo_changed || check_changed)
                send(Api("GetParent", parent_args), PsmChanged, window, 0);
            return 0;
        }
        if (message == WmNotify && lp && Read32(lp + 8) == PsnApply)
        {
            const unsigned kind = get_page_kind();
            bool stored = true;
            const unsigned text = Allocate(600);
            auto write_key_int = [&](unsigned key, const char *name, int val) {
                char number[16];
                snprintf(number, sizeof number, "%d", val);
                PutString(text + 300, name);
                PutString(text + 340, number);
                const unsigned args[] = {key, text + 300, 0, 1, text + 340, unsigned(strlen(number) + 1)};
                return !Api("RegSetValueExA", args);
            };
            if (kind == PageKind3D)
            {
                const int choice = int(send(item(IdScale), CbGetCurSel, 0, 0));
                const bool smooth = send(item(IdSmooth), BmGetCheck, 0, 0) == 1;
                stored = GlidePageStore(choice < 0 ? 0 : choice, smooth);
                if (text)
                {
                    PutString(text, "System\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide");
                    const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 400, text + 404};
                    if (!Api("RegCreateKeyExA", create))
                    {
                        const unsigned key = Read32(text + 400);
                        const int ai = int(send(item(IdAniso), CbGetCurSel, 0, 0));
                        const int li = int(send(item(IdLodBias), CbGetCurSel, 0, 0));
                        const int pi = int(send(item(IdProfile), CbGetCurSel, 0, 0));
                        const int aniso_val = AnisoValues[ai >= 0 && ai < 5 ? ai : 0];
                        const int lod_val = LodBiasValues[li >= 0 && li < 5 ? li : 2];
                        stored = write_key_int(key, "NEO98_ANISOTROPY", aniso_val) && stored;
                        stored = write_key_int(key, "NEO98_LOD_BIAS", lod_val) && stored;
                        stored = write_key_int(key, "NEO98_D3D_PROFILE", pi > 0 ? 1 : 0) && stored;
                        stored = write_key_int(key, "NEO98_FPS_OSD", send(item(IdFpsOsd), BmGetCheck, 0, 0) == 1 ? 1 : 0) && stored;
                        stored = write_key_int(key, "NEO98_GLIDE_SPLASH", send(item(IdSplash), BmGetCheck, 0, 0) == 1 ? 1 : 0) && stored;
                        stored = write_key_int(key, "NEO98_GLIDE_ENABLE", send(item(IdGlideEnable), BmGetCheck, 0, 0) == 1 ? 1 : 0) && stored;
                        stored = write_key_int(key, "NEO98_3DFX_MINIGL", send(item(IdMiniGlEnable), BmGetCheck, 0, 0) == 1 ? 1 : 0) && stored;
                        const bool vsync_checked = send(item(IdVsync), BmGetCheck, 0, 0) == 1;
                        stored = write_key_int(key, "NEO98_VSYNC", vsync_checked ? 1 : 0) && stored;
                        if (glide) glide->vsync_enabled = vsync_checked;
                        if (gpu_backend)
                        {
                            gpu_backend->SetSamplerOverrides(unsigned(aniso_val), float(lod_val) / 10.0f);
                            gpu_backend->SetShaderProfile(pi > 0);
                            gpu_backend->SetFpsOsd(send(item(IdFpsOsd), BmGetCheck, 0, 0) == 1);
                        }
                        const unsigned close[] = {key};
                        Api("RegCloseKey", close);
                    }
                }
            }
            else if (kind == PageKindColor && text)
            {
                PutString(text, "System\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide");
                const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 400, text + 404};
                if (!Api("RegCreateKeyExA", create))
                {
                    const unsigned key = Read32(text + 400);
                    const int gi = int(send(item(IdGamma), CbGetCurSel, 0, 0));
                    const int bi = int(send(item(IdBrightness), CbGetCurSel, 0, 0));
                    const int ci = int(send(item(IdContrast), CbGetCurSel, 0, 0));
                    const int g_val = GammaValues[gi >= 0 && gi < 6 ? gi : 2];
                    const int b_val = BrightnessValues[bi >= 0 && bi < 5 ? bi : 2];
                    const int c_val = ContrastValues[ci >= 0 && ci < 5 ? ci : 2];
                    stored = write_key_int(key, "NEO98_GAMMA", g_val);
                    stored = write_key_int(key, "NEO98_BRIGHTNESS", b_val) && stored;
                    stored = write_key_int(key, "NEO98_CONTRAST", c_val) && stored;
                    if (gpu_backend)
                        gpu_backend->SetColorAdjustment(float(g_val) / 100.0f, float(b_val) / 100.0f, float(c_val) / 100.0f);
                    const unsigned close[] = {key};
                    Api("RegCloseKey", close);
                }
            }
            else if (kind == PageKindInfo && gpu_backend)
            {
                const int sel = int(send(item(IdAdapter), CbGetCurSel, 0, 0));
                const char *chosen = sel > 0 && unsigned(sel - 1) < gpu_backend->AdapterCount()
                    ? gpu_backend->AdapterName(unsigned(sel - 1))
                    : "";
                gpu_backend->SetPreferredAdapter(chosen);
                if (text)
                {
                    PutString(text, "System\\CurrentControlSet\\Services\\3Dfx\\Device0\\glide");
                    const unsigned create[] = {0x80000002u, text, 0, 0, 0, 0xf003f, 0, text + 400, text + 404};
                    if (!Api("RegCreateKeyExA", create))
                    {
                        const unsigned key = Read32(text + 400);
                        PutString(text + 300, "NEO98_VULKAN_DEVICE");
                        PutString(text + 340, chosen);
                        const unsigned args[] = {key, text + 300, 0, 1, text + 340, unsigned(strlen(chosen) + 1)};
                        stored = !Api("RegSetValueExA", args);
                        const unsigned close[] = {key};
                        Api("RegCloseKey", close);
                    }
                }
            }
            if (text) Free(text);
            const unsigned result[] = {window, 0, stored ? 0u : 2u};
            Api("SetWindowLongA", result);
            return 1;
        }
        return 0;
    }
    default:
        Fail("GLIDEPAG.DLL: unknown entry");
        return ENotImpl;
    }
}
