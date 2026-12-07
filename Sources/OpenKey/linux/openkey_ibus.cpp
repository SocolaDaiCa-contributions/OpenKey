// OpenKey IBus engine for Linux.
// Never uses preedit (that is what draws the underline): keys are swallowed and
// the result is sent as backspaces + commit_text.
#include <ibus.h>
#include <glib.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <deque>
#include <vector>
#include <unistd.h>
#include <dlfcn.h>
#include <X11/Xlib.h>
extern "C" int XTestFakeKeyEvent(Display*, unsigned int, int, unsigned long); // libXtst, no -dev header needed
#include "../engine/Engine.h"

// ---- globals the shared engine expects (see Engine.h) ----
int vLanguage = 1, vInputType = 0, vFreeMark = 0, vCodeTable = 0, vSwitchKeyStatus = 0,
    vCheckSpelling = 1, vUseModernOrthography = 0, vQuickTelex = 0, vRestoreIfWrongSpelling = 1,
    vFixRecommendBrowser = 0, vUseMacro = 0, vUseMacroInEnglishMode = 0, vAutoCapsMacro = 0,
    vUseSmartSwitchKey = 0, vUpperCaseFirstChar = 0, vTempOffSpelling = 0, vAllowConsonantZFWJ = 0,
    vQuickStartConsonant = 0, vQuickEndConsonant = 0, vRememberCode = 0, vOtherLanguage = 0,
    vTempOffOpenKey = 0;

static vKeyHookState* pData;
static bool gDebug = getenv("OPENKEY_DEBUG") != NULL;
#define DBG(...) do { if (gDebug) { fprintf(stderr, "%8.1f ", g_get_monotonic_time() / 1000.0); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } } while (0)

typedef struct { IBusEngine parent; guint caps; } OpenKeyEngine;
typedef struct { IBusEngineClass parent; } OpenKeyEngineClass;
G_DEFINE_TYPE(OpenKeyEngine, openkey_engine, IBUS_TYPE_ENGINE)

// Backspaces go out as real X key events (same ordered stream as user keys). The text is
// committed only after the last of them has come back through process_key_event, otherwise
// commit_text can overtake the backspaces and corrupt the word.
static Display* gDpy;
static gint64 gLastOwnEdit; // GTK apps (gedit) send reset right after our own edits; ignore those
static bool gHasSurround; // app really delivers surrounding text (gedit yes, Chromium/VSCode no)
static int gPendingBS = 0;
static std::u32string gPendingText;
struct QKey { guint keyval, keycode, state; };
static bool gPendingFwd; static QKey gPendingFwdKey; // control key (Enter, Tab...) to re-send after the restore
static IBusEngine* gPendingEngine;

static void send_backspaces(int n) {
    if (!gDpy) gDpy = XOpenDisplay(NULL);
    for (int i = 0; i < n; i++) {
        XTestFakeKeyEvent(gDpy, 22, True, 0);
        XTestFakeKeyEvent(gDpy, 22, False, 0);
    }
    XFlush(gDpy);
}

// XTest mode: backspaces AND the new text are injected as X key events, so everything stays
// in one ordered stream with the user's keys (no round trip to wait for). Characters are typed
// through spare keycodes that we remap on the fly.
static bool gXTest = getenv("OPENKEY_MODE") && !strcmp(getenv("OPENKEY_MODE"), "xtest"); // opt-in: remapping spare keycodes makes Chromium reload its keymap (slow)
static std::vector<int> gPool; static std::vector<KeySym> gPoolSym; static size_t gPoolNext = 0;
static int gFakeBS = 0;

static void init_pool() {
    int lo, hi; XDisplayKeycodes(gDpy, &lo, &hi);
    int per; KeySym* m = XGetKeyboardMapping(gDpy, lo, hi - lo + 1, &per);
    for (int k = lo; k <= hi && gPool.size() < 48; k++) {
        bool empty = true;
        for (int j = 0; j < per; j++) if (m[(k - lo) * per + j]) empty = false;
        if (empty && k > 150) { gPool.push_back(k); gPoolSym.push_back(0); }
    }
    XFree(m);
    DBG("xtest pool size=%zu", gPool.size());
}
static bool is_fake_key(int xkeycode) { for (int k : gPool) if (k == xkeycode) return true; return false; }

static bool xtest_type(int bs, const std::u32string& s) {
    if (!gDpy) gDpy = XOpenDisplay(NULL);
    if (gPool.empty()) init_pool();
    if (gPool.empty()) return false;
    for (int i = 0; i < bs; i++) {
        gFakeBS++;
        XTestFakeKeyEvent(gDpy, 22, True, 0);
        XTestFakeKeyEvent(gDpy, 22, False, 0);
    }
    for (char32_t c : s) {
        KeySym ks = c < 0x100 ? (KeySym)c : 0x1000000 + (KeySym)c;
        // reuse the slot already mapped to this char (no remap => no race); else least recently assigned
        size_t i = 0; bool found = false;
        for (size_t j = 0; j < gPool.size(); j++) if (gPoolSym[j] == ks) { i = j; found = true; break; }
        if (!found) i = gPoolNext++ % gPool.size();
        if (gPoolSym[i] != ks) {
            KeySym two[2] = {ks, ks};
            XChangeKeyboardMapping(gDpy, gPool[i], 2, two, 1);
            gPoolSym[i] = ks;
        }
        XTestFakeKeyEvent(gDpy, gPool[i], True, 0);
        XTestFakeKeyEvent(gDpy, gPool[i], False, 0);
    }
    XFlush(gDpy);
    return true;
}

static void commit_unichars(IBusEngine* e, const std::u32string& s) {
    std::string out;
    char buf[8];
    for (char32_t c : s) out.append(buf, g_unichar_to_utf8(c, buf));
    if (!out.empty()) ibus_engine_commit_text(e, ibus_text_new_from_string(out.c_str()));
}

// Self-check used by `openkey-ibus --selftest`: Telex "tieengs" -> "tiếng".
static int selftest() {
    startNewSession();
    const char* seq = "tieengs";
    std::u32string word;
    for (const char* p = seq; *p; p++) {
        Uint16 kc = 0;
        switch (*p) { case 't': kc = KEY_T; break; case 'i': kc = KEY_I; break; case 'e': kc = KEY_E; break;
                      case 'n': kc = KEY_N; break; case 'g': kc = KEY_G; break; case 's': kc = KEY_S; break; }
        vKeyHandleEvent(Keyboard, KeyDown, kc, 0, false);
        if (pData->code == vDoNothing) { word += (char32_t)*p; continue; }
        word.resize(word.size() - pData->backspaceCount);
        for (int i = pData->newCharCount - 1; i >= 0; i--) {
            Uint32 d = pData->charData[i];
            word += (d & PURE_CHARACTER_MASK) ? (char32_t)(d & CHAR_MASK)
                  : (d & CHAR_CODE_MASK) ? (char32_t)(d & CHAR_MASK) : (char32_t)keyCodeToCharacter(d);
        }
    }
    bool ok = word == U"tiếng";
    printf("selftest: %s\n", ok ? "OK" : "FAIL");
    return ok ? 0 : 1;
}

static std::deque<QKey> gQueue; // keys typed while a replacement is in flight
static bool gFlushScheduled = false;
static gboolean process_key_event(IBusEngine*, guint, guint, guint);

static void forward_key(IBusEngine* e, const QKey& k) {
    ibus_engine_forward_key_event(e, k.keyval, k.keycode, k.state);
    ibus_engine_forward_key_event(e, k.keyval, k.keycode, k.state | IBUS_RELEASE_MASK);
}

static gboolean flush_pending(gpointer) {
    gLastOwnEdit = g_get_monotonic_time();
    DBG("flush commit");
    gFlushScheduled = false;
    commit_unichars(gPendingEngine, gPendingText);
    gPendingText.clear();
    if (gPendingFwd) { gPendingFwd = false; forward_key(gPendingEngine, gPendingFwdKey); }
    while (!gQueue.empty() && gPendingBS == 0 && !gFlushScheduled) {
        QKey k = gQueue.front(); gQueue.pop_front();
        if (!process_key_event(gPendingEngine, k.keyval, k.keycode, k.state)) {
            ibus_engine_forward_key_event(gPendingEngine, k.keyval, k.keycode, k.state);
            ibus_engine_forward_key_event(gPendingEngine, k.keyval, k.keycode, k.state | IBUS_RELEASE_MASK);
        }
    }
    return G_SOURCE_REMOVE;
}

static gboolean process_key_event(IBusEngine* e, guint keyval, guint keycode, guint state) {
    if (gXTest) { // our own injected keys: let them through untouched
        if (is_fake_key(keycode + 8)) return FALSE;
        if (keycode + 8 == 22 && gFakeBS > 0) { if (!(state & IBUS_RELEASE_MASK)) gFakeBS--; return FALSE; }
    }
    if (keyval == IBUS_KEY_BackSpace && gPendingBS > 0 && !(state & IBUS_CONTROL_MASK)) {
        gLastOwnEdit = g_get_monotonic_time();
        DBG("fake bs %s pending=%d", (state & IBUS_RELEASE_MASK) ? "release" : "press", gPendingBS);
        if (state & IBUS_RELEASE_MASK) { // our fake backspace: count on release, then commit
            if (--gPendingBS == 0) // let the app apply the backspaces first
                gFlushScheduled = true, g_timeout_add(getenv("OPENKEY_DELAY") ? atoi(getenv("OPENKEY_DELAY")) : 2, flush_pending, NULL);
        }
        return FALSE;
    }
    if (state & IBUS_RELEASE_MASK) return FALSE;
    if (!vLanguage) return FALSE; // English mode (tray toggle)
    if (gPendingBS > 0 || gFlushScheduled) { gQueue.push_back({keyval, keycode, state}); return TRUE; }
    if (keyval >= IBUS_KEY_Shift_L && keyval <= IBUS_KEY_Hyper_R) return FALSE; // bare modifiers
    DBG("key keyval=0x%x keycode=%u state=0x%x", keyval, keycode, state);
    if (state & (IBUS_CONTROL_MASK | IBUS_MOD1_MASK | IBUS_SUPER_MASK | IBUS_HYPER_MASK | IBUS_META_MASK)) {
        startNewSession();
        return FALSE;
    }
    Uint16 xkey = keycode + 8; // IBus gives evdev codes, engine uses X keycodes
    Uint8 caps = (state & IBUS_SHIFT_MASK) ? 1 : (state & IBUS_LOCK_MASK) ? 2 : 0;
    vKeyHandleEvent(Keyboard, KeyDown, xkey, caps, false);

    if (pData->code == vDoNothing) return FALSE;
    if (pData->code == vReplaceMaro) return FALSE; // macros not supported on Linux yet

    std::u32string s;
    for (int i = pData->newCharCount - 1; i >= 0; i--) {
        Uint32 d = pData->charData[i];
        if (d & PURE_CHARACTER_MASK || d & CHAR_CODE_MASK) s += (char32_t)(d & CHAR_MASK);
        else if (Uint16 c = keyCodeToCharacter(d)) s += (char32_t)c;
    }
    bool restore = pData->code == vRestore || pData->code == vRestoreAndStartNewSession;
    bool passKey = false;
    if (restore) {
        Uint16 c = keyCodeToCharacter(xkey | (caps ? CAPS_MASK : 0));
        if (c) s += (char32_t)c; else passKey = true;
    }
    int bs = pData->backspaceCount < MAX_BUFF ? pData->backspaceCount : 0; // read before startNewSession() zeroes it
    if (pData->code == vRestoreAndStartNewSession) startNewSession();
    DBG("commit bs=%d n=%zu restore=%d", bs, s.size(), restore);
    gLastOwnEdit = g_get_monotonic_time();
    if (gHasSurround && bs > 0) { // synchronous and ordered with commit_text
        ibus_engine_delete_surrounding_text(e, -bs, bs);
        commit_unichars(e, s);
        if (passKey) forward_key(e, {keyval, keycode, state});
        return TRUE;
    }
    if (gXTest && xtest_type(bs, s)) {
        if (passKey) {
            ibus_engine_forward_key_event(e, keyval, keycode, state);
            ibus_engine_forward_key_event(e, keyval, keycode, state | IBUS_RELEASE_MASK);
        }
        return TRUE;
    }
    if (bs > 0) {
        gPendingBS += bs; gPendingText += s; gPendingEngine = e;
        if (passKey) gPendingFwd = true, gPendingFwdKey = {keyval, keycode, state};
        send_backspaces(bs);
        return TRUE;
    }
    commit_unichars(e, s);
    if (passKey) forward_key(e, {keyval, keycode, state});
    return TRUE;
}

static void reset_session(IBusEngine*) {
    if (g_get_monotonic_time() - gLastOwnEdit < 150000) { DBG("reset ignored (own edit)"); return; }
    DBG("reset/focus/enable event"); startNewSession(); gPendingBS = 0; gPendingText.clear(); gPendingFwd = false; gQueue.clear(); gFakeBS = 0; }
static void set_surrounding(IBusEngine*, IBusText*, guint, guint) { gHasSurround = true; }
static void focus_in(IBusEngine* e) { DBG("focus_in");
    gHasSurround = false;
    IBusText* t = NULL; guint c1, c2;
    ibus_engine_get_surrounding_text(e, &t, &c1, &c2); // makes the app start sending it
    startNewSession(); }
static void set_caps(IBusEngine* e, guint caps) {
    ((OpenKeyEngine*)e)->caps = caps;
    DBG("capabilities=0x%x surrounding=%d", caps, !!(caps & IBUS_CAP_SURROUNDING_TEXT));
}
static void openkey_engine_init(OpenKeyEngine*) {}
static void openkey_engine_class_init(OpenKeyEngineClass* k) {
    IBusEngineClass* c = IBUS_ENGINE_CLASS(k);
    c->process_key_event = process_key_event;
    c->reset = reset_session;
    c->focus_in = focus_in;
    c->focus_out = reset_session;
    c->enable = reset_session;
    c->disable = reset_session;
    c->set_capabilities = set_caps;
    c->set_surrounding_text = set_surrounding;
}


// ---- tray icon (top bar): loaded at run time so GTK / appindicator -dev packages are not needed ----
// shortcut: needs libayatana-appindicator3 + GNOME appindicator extension; without them there is just no icon.
static GMainLoop* gLoop;
static void* gInd;
static void* (*ai_set_icon)(void*, const char*, const char*);
static gboolean (*gtk_item_active)(void*);

static void on_toggle(void* item, gpointer) {
    vLanguage = gtk_item_active(item) ? 1 : 0;
    startNewSession();
    ai_set_icon(gInd, vLanguage ? "openkey-vi" : "openkey-en", "OpenKey");
}
static void on_quit(void*, gpointer) { g_main_loop_quit(gLoop); }

static void tray_init() {
    void* gtk = dlopen("libgtk-3.so.0", RTLD_LAZY);
    void* ai = dlopen("libayatana-appindicator3.so.1", RTLD_LAZY);
    if (!gtk || !ai) { DBG("tray: gtk/appindicator not found"); return; }
#define SYM(h, n) n##_t n = (n##_t)dlsym(h, #n); if (!n) return;
    typedef gboolean (*gtk_init_check_t)(int*, char***);
    typedef void* (*gtk_menu_new_t)();
    typedef void* (*gtk_check_menu_item_new_with_label_t)(const char*);
    typedef void* (*gtk_menu_item_new_with_label_t)(const char*);
    typedef void (*gtk_check_menu_item_set_active_t)(void*, gboolean);
    typedef void (*gtk_menu_shell_append_t)(void*, void*);
    typedef void (*gtk_widget_show_all_t)(void*);
    typedef void* (*app_indicator_new_with_path_t)(const char*, const char*, int, const char*);
    typedef void (*app_indicator_set_status_t)(void*, int);
    typedef void (*app_indicator_set_menu_t)(void*, void*);
    SYM(gtk, gtk_init_check) SYM(gtk, gtk_menu_new) SYM(gtk, gtk_check_menu_item_new_with_label)
    SYM(gtk, gtk_menu_item_new_with_label) SYM(gtk, gtk_check_menu_item_set_active) SYM(gtk, gtk_menu_shell_append)
    SYM(gtk, gtk_widget_show_all) SYM(ai, app_indicator_new_with_path) SYM(ai, app_indicator_set_status)
    SYM(ai, app_indicator_set_menu)
    ai_set_icon = (void* (*)(void*, const char*, const char*))dlsym(ai, "app_indicator_set_icon_full");
    gtk_item_active = (gboolean (*)(void*))dlsym(gtk, "gtk_check_menu_item_get_active");
    if (!ai_set_icon || !gtk_item_active || !gtk_init_check(NULL, NULL)) return;

    char exe[4096] = {0};
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    std::string dir = n > 0 ? std::string(exe, n) : "";
    dir = dir.substr(0, dir.rfind('/')) + "/icons";
    if (access((dir + "/openkey-vi.svg").c_str(), R_OK))
        dir = std::string(g_get_user_data_dir()) + "/openkey/icons";

    gInd = app_indicator_new_with_path("openkey", "openkey-vi", 0 /* APPLICATION_STATUS */, dir.c_str());
    void* menu = gtk_menu_new();
    void* toggle = gtk_check_menu_item_new_with_label("Gõ tiếng Việt");
    gtk_check_menu_item_set_active(toggle, vLanguage);
    void* quit = gtk_menu_item_new_with_label("Thoát");
    g_signal_connect(toggle, "toggled", G_CALLBACK(on_toggle), NULL);
    g_signal_connect(quit, "activate", G_CALLBACK(on_quit), NULL);
    gtk_menu_shell_append(menu, toggle);
    gtk_menu_shell_append(menu, quit);
    gtk_widget_show_all(menu);
    app_indicator_set_menu(gInd, menu);
    app_indicator_set_status(gInd, 1 /* ACTIVE */);
    DBG("tray: ready (icons: %s)", dir.c_str());
}

static void bus_disconnected(IBusBus*, gpointer loop) { g_main_loop_quit((GMainLoop*)loop); }

int main(int argc, char** argv) {
    pData = (vKeyHookState*)vKeyInit();
    if (argc > 1 && !strcmp(argv[1], "--selftest")) return selftest();
    ibus_init();
    IBusBus* bus = ibus_bus_new();
    if (!ibus_bus_is_connected(bus)) { fprintf(stderr, "openkey: cannot connect to ibus-daemon\n"); return 1; }
    GMainLoop* loop = gLoop = g_main_loop_new(NULL, FALSE);
    g_signal_connect(bus, "disconnected", G_CALLBACK(bus_disconnected), loop);

    IBusFactory* factory = ibus_factory_new(ibus_bus_get_connection(bus));
    ibus_factory_add_engine(factory, "openkey", openkey_engine_get_type());
    if (argc > 1 && !strcmp(argv[1], "--ibus")) {
        ibus_bus_request_name(bus, "org.freedesktop.IBus.OpenKey", 0);
    } else { // launched by hand: register the component live
        IBusComponent* comp = ibus_component_new("org.freedesktop.IBus.OpenKey", "OpenKey Vietnamese input",
            "1.0", "GPL", "OpenKey", "https://github.com/tuyenvm/OpenKey", "", "ibus-openkey");
        ibus_component_add_engine(comp, ibus_engine_desc_new("openkey", "OpenKey", "OpenKey Vietnamese (Telex)",
            "vi", "GPL", "OpenKey", "", "us"));
        ibus_bus_register_component(bus, comp);
    }
    tray_init();
    g_main_loop_run(loop);
    return 0;
}
