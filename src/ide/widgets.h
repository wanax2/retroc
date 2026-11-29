// widgets.h - dialogs, controls and menus in the style of the Borland IDE (Turbo Vision look)
#pragma once
#include "tui.h"
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ide {
using namespace tui;

// ---------------------------------------------------------------- colours
namespace col {
enum : uint8_t {
    Desktop = 0x71,
    MenuBar = 0x70, MenuHot = 0x74, MenuSel = 0x20, MenuSelHot = 0x24, MenuDis = 0x78, MenuSelDis = 0x28,
    Status = 0x70, StatusHot = 0x74, StatusSel = 0x20,
    DlgBack = 0x70, DlgFrame = 0x7F, DlgPassive = 0x78, DlgIcon = 0x7A,
    Label = 0x70, LabelHot = 0x7E, LabelFocus = 0x7F,
    Input = 0x1F, InputSel = 0x2F, InputArrow = 0x1A,
    Button = 0x20, ButtonHot = 0x2E, ButtonDef = 0x2B, ButtonFocus = 0x2F, ButtonShadow = 0x70, ButtonDis = 0x28,
    Cluster = 0x30, ClusterHot = 0x3E, ClusterFocus = 0x3F,
    List = 0x30, ListFocus = 0x2F, ListSel = 0x3E,
    Scroll = 0x31,
    History = 0x2A,
    WinFrame = 0x1F, WinPassive = 0x17, WinIcon = 0x1A,
    MsgBack = 0x30, MsgFrame = 0x3F, MsgPassive = 0x37, MsgIcon = 0x3A, MsgSel = 0x1F,
    HelpBack = 0x30, HelpLink = 0x3E, HelpLinkSel = 0x1E, HelpFrame = 0x3F,
};
}

// commands returned by dialogs and menus
enum Cmd {
    cmNone = 0, cmOK = 1, cmCancel = 2, cmYes = 3, cmNo = 4, cmHelp = 5,
    cmUser = 100
};

// ---------------------------------------------------------------- global UI state
extern Terminal* g_term;
extern Screen g_scr;
extern std::function<void(Screen&)> g_drawBase;      // draws the desktop, windows, menu bar and status line
extern std::function<void()> g_onResize;
extern std::string g_statusHint;                     // replaces the status line keys while set

void pushLayer(std::function<void(Screen&)> f);
void popLayer();
void redraw();
Event getEvent(int timeoutMs = 500);
std::string hotStrip(const std::string& s);          // remove '~'
int hotChar(const std::string& s);                   // uppercase hotkey letter or 0
int hotLen(const std::string& s);

// scroll bars: draw, and hit test returning the new position (or -1)
void drawVScroll(Screen& s, int x, int y, int h, int total, int pos, int page, uint8_t attr);
void drawHScroll(Screen& s, int x, int y, int w, int total, int pos, int page, uint8_t attr);
int scrollHit(int click, int len, int total, int pos, int page);    // click: offset along the bar

// ---------------------------------------------------------------- controls
struct Dialog;

struct Control {
    Rect r;                         // relative to the dialog's top-left corner
    Dialog* dlg = nullptr;
    bool focusable = true;
    bool enabled = true;
    virtual ~Control() {}
    virtual void draw(Screen& s, int ox, int oy, bool focused) = 0;
    virtual bool key(const Event& e) { (void)e; return false; }
    virtual bool mouse(const Event& e, int lx, int ly) { (void)e; (void)lx; (void)ly; return false; }
    virtual int hotkey() const { return 0; }
    virtual void activateHot();
    virtual bool wantsLetters() const { return false; }     // plain letters are input, not hotkeys
};

struct Label : Control {
    std::string text;
    Control* link = nullptr;
    Label(int x, int y, const std::string& t, Control* l);
    void draw(Screen& s, int ox, int oy, bool focused) override;
    int hotkey() const override { return hotChar(text); }
    void activateHot() override;
    bool mouse(const Event& e, int lx, int ly) override;
};

struct StaticText : Control {
    std::string text;               // '\n' separates lines; a line starting with '\x03' is centred
    uint8_t attr = col::DlgBack;
    StaticText(const Rect& rr, const std::string& t) { r = rr; text = t; focusable = false; }
    void draw(Screen& s, int ox, int oy, bool focused) override;
};

struct InputLine : Control {
    std::string value;
    int maxLen = 255;
    int cur = 0, first = 0;
    bool selAll = true;
    std::vector<std::string>* history = nullptr;
    std::function<void()> onChange;
    InputLine(const Rect& rr, const std::string& v, int maxl = 255) { r = rr; value = v; maxLen = maxl; cur = (int)v.size(); }
    void draw(Screen& s, int ox, int oy, bool focused) override;
    bool key(const Event& e) override;
    bool mouse(const Event& e, int lx, int ly) override;
    bool wantsLetters() const override { return true; }
    void set(const std::string& v) { value = v; cur = (int)v.size(); first = 0; selAll = true; }
    int fieldW() const { return r.w - (history ? 3 : 0); }
    void showHistory();
};

struct Button : Control {
    std::string text;
    int cmd;
    bool isDefault = false;
    bool pressedLook = false;
    Button(int x, int y, int w, const std::string& t, int c, bool def = false) { r = Rect(x, y, w, 2); text = t; cmd = c; isDefault = def; }
    void draw(Screen& s, int ox, int oy, bool focused) override;
    bool key(const Event& e) override;
    bool mouse(const Event& e, int lx, int ly) override;
    int hotkey() const override { return hotChar(text); }
    void activateHot() override;
    void press();
};

struct Cluster : Control {
    std::vector<std::string> items;
    unsigned value = 0;             // bit mask (check boxes) or index (radio buttons)
    int sel = 0;
    bool radio = false;
    Cluster(const Rect& rr, const std::vector<std::string>& it, bool rad) { r = rr; items = it; radio = rad; }
    void draw(Screen& s, int ox, int oy, bool focused) override;
    bool key(const Event& e) override;
    bool mouse(const Event& e, int lx, int ly) override;
    int hotkey() const override { return 0; }
    int itemHot(int k) const;
    void toggle(int i);
    bool checked(int i) const { return radio ? (int)value == i : (value >> i) & 1; }
    void setChecked(int i, bool on) { if (radio) { if (on) value = i; } else if (on) value |= 1u << i; else value &= ~(1u << i); }
    int columns() const { int rows = std::max(1, r.h); return ((int)items.size() + rows - 1) / rows; }
    int colWidth() const { return r.w / std::max(1, columns()); }
};

struct ListBox : Control {
    std::vector<std::string> items;
    int sel = 0, top = 0;
    bool focusedOnce = false;
    std::function<void()> onChange;
    std::function<void()> onActivate;
    std::function<uint8_t(int idx, bool selected, bool focused)> colorFn;
    ListBox(const Rect& rr) { r = rr; }
    void draw(Screen& s, int ox, int oy, bool focused) override;
    bool key(const Event& e) override;
    bool mouse(const Event& e, int lx, int ly) override;
    bool wantsLetters() const override { return true; }
    void select(int i);
    int rows() const { return r.h; }
    std::string search;
};

// ---------------------------------------------------------------- dialog
struct Dialog {
    Rect r;
    std::string title;
    std::vector<std::unique_ptr<Control>> controls;
    int focus = -1;
    int result = 0;
    bool done = false;
    Control* capture = nullptr;
    std::function<bool(Dialog&, int)> onCommand;    // return true to keep the dialog open
    std::function<void(Dialog&)> onFocusChange;
    std::string helpTopic;

    Dialog(int w, int h, const std::string& t);
    template <class T> T* add(T* c) {
        c->dlg = this;
        controls.emplace_back(c);
        if (focus < 0 && c->focusable) focus = (int)controls.size() - 1;
        return c;
    }
    void center();
    int run();
    void draw(Screen& s);
    void end(int cmd) { result = cmd; done = true; }
    void press(int cmd);
    void focusNext(int dir);
    void setFocus(Control* c);
    Control* focused() { return focus >= 0 ? controls[focus].get() : nullptr; }
    Button* defaultButton();
};

// ---------------------------------------------------------------- canned dialogs
enum { mbOK = 1, mbOKCancel = 2, mbYesNo = 3, mbYesNoCancel = 4 };
int messageBox(const std::string& text, int buttons = mbOK, const std::string& title = "Information");
bool inputBox(const std::string& title, const std::string& label, std::string& value, std::vector<std::string>* history = nullptr);
// shows a non-modal box (e.g. "Compiling"): draw it then return; call closeInfoBox() when done
void showInfoBox(Dialog* d);
void closeInfoBox();

// ---------------------------------------------------------------- menus
struct MenuItem {
    std::string text, key, help;
    int cmd = 0;
    std::vector<MenuItem> sub;
    bool sep = false;
    static MenuItem item(const std::string& t, int c, const std::string& k = "", const std::string& h = "") {
        MenuItem m; m.text = t; m.cmd = c; m.key = k; m.help = h; return m;
    }
    static MenuItem submenu(const std::string& t, std::vector<MenuItem> s, const std::string& h = "") {
        MenuItem m; m.text = t; m.sub = std::move(s); m.help = h; return m;
    }
    static MenuItem separator() { MenuItem m; m.sep = true; return m; }
};

class MenuBar {
public:
    std::vector<MenuItem> items;
    std::function<bool(int)> enabled;               // command enabled?
    std::function<bool(int)> checked;
    void draw(Screen& s, int highlighted = -1) const;
    int itemAt(int x) const;
    // run the menu; returns a command or 0
    int run(int startItem, bool dropDown, const Event* mouseEv = nullptr);
    int barX(int i) const;
    int findHot(int k) const;
    int findShortcut(const std::string& keyText) const;
};

// pop up a free-standing menu (e.g. local menu on right click); returns a command or 0
int popupMenu(int x, int y, std::vector<MenuItem>& items, std::function<bool(int)> enabled);

} // namespace ide
