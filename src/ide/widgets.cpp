// widgets.cpp - dialogs, controls, menus
#include "widgets.h"
#include <algorithm>
#include <cctype>

namespace ide {

Terminal* g_term = nullptr;
Screen g_scr;
std::function<void(Screen&)> g_drawBase;
std::function<void()> g_onResize;
std::string g_statusHint;

static std::vector<std::function<void(Screen&)>> g_layers;

void pushLayer(std::function<void(Screen&)> f) { g_layers.push_back(std::move(f)); }
void popLayer() { if (!g_layers.empty()) g_layers.pop_back(); }

void redraw() {
    g_scr.clips.clear();
    g_scr.hideCursor();
    if (g_drawBase) g_drawBase(g_scr);
    for (auto& f : g_layers) { g_scr.clips.clear(); f(g_scr); }
    g_term->present(g_scr);
}

Event getEvent(int timeoutMs) {
    redraw();
    Event e = g_term->poll(timeoutMs);
    if (e.type == Event::RESIZE) {
        int w, h;
        g_term->getSize(&w, &h);
        w = std::max(w, 40); h = std::max(h, 12);
        g_scr.resize(w, h);
        if (g_onResize) g_onResize();
    }
    return e;
}

std::string hotStrip(const std::string& s) {
    std::string o;
    for (char c : s) if (c != '~') o += c;
    return o;
}
int hotChar(const std::string& s) {
    size_t p = s.find('~');
    if (p == std::string::npos || p + 1 >= s.size()) return 0;
    return toupper((unsigned char)s[p + 1]);
}
int hotLen(const std::string& s) { return (int)hotStrip(s).size(); }

// ---------------------------------------------------------------- scroll bars
static int thumbAt(int len, int total, int pos, int page) {
    int range = std::max(1, total - page);
    if (len < 3) return -1;
    int p = std::max(0, std::min(pos, range));
    return 1 + (int)((long long)(len - 3) * p / range);
}

void drawVScroll(Screen& s, int x, int y, int h, int total, int pos, int page, uint8_t attr) {
    if (h < 2) return;
    s.put(x, y, box::UP, attr);
    s.put(x, y + h - 1, box::DOWN, attr);
    for (int i = 1; i < h - 1; i++) s.put(x, y + i, box::SHADE1, attr);
    int t = thumbAt(h, total, pos, page);
    if (t > 0) s.put(x, y + t, box::SQUARE, attr);
}

void drawHScroll(Screen& s, int x, int y, int w, int total, int pos, int page, uint8_t attr) {
    if (w < 2) return;
    s.put(x, y, box::LEFT, attr);
    s.put(x + w - 1, y, box::RIGHT, attr);
    for (int i = 1; i < w - 1; i++) s.put(x + i, y, box::SHADE1, attr);
    int t = thumbAt(w, total, pos, page);
    if (t > 0) s.put(x + t, y, box::SQUARE, attr);
}

int scrollHit(int click, int len, int total, int pos, int page) {
    int maxPos = std::max(0, total - page);
    int np;
    if (click <= 0) np = pos - 1;
    else if (click >= len - 1) np = pos + 1;
    else {
        int t = thumbAt(len, total, pos, page);
        if (click < t) np = pos - page;
        else if (click > t) np = pos + page;
        else np = len > 3 ? (int)((long long)(click - 1) * maxPos / (len - 3)) : pos;
    }
    return std::max(0, std::min(np, maxPos));
}

// ---------------------------------------------------------------- controls
void Control::activateHot() { if (focusable && dlg) dlg->setFocus(this); }

Label::Label(int x, int y, const std::string& t, Control* l) {
    r = Rect(x, y, hotLen(t), 1);
    text = t;
    link = l;
    focusable = false;
}
void Label::draw(Screen& s, int ox, int oy, bool) {
    bool lf = link && dlg && dlg->focused() == link;
    s.hotText(ox + r.x, oy + r.y, text, lf ? col::LabelFocus : col::Label, col::LabelHot);
}
void Label::activateHot() { if (link && dlg) dlg->setFocus(link); }
bool Label::mouse(const Event& e, int, int) { if (e.down) activateHot(); return true; }

void StaticText::draw(Screen& s, int ox, int oy, bool) {
    int y = 0;
    size_t st = 0;
    while (st <= text.size() && y < r.h) {
        size_t nl = text.find('\n', st);
        std::string ln = text.substr(st, nl == std::string::npos ? std::string::npos : nl - st);
        int x = 0;
        if (!ln.empty() && ln[0] == '\x03') { ln = ln.substr(1); x = std::max(0, (r.w - (int)ln.size()) / 2); }
        s.fill(Rect(ox + r.x, oy + r.y + y, r.w, 1), ' ', attr);
        s.text(ox + r.x + x, oy + r.y + y, ln, attr, r.w - x);
        y++;
        if (nl == std::string::npos) break;
        st = nl + 1;
    }
}

void InputLine::draw(Screen& s, int ox, int oy, bool focused) {
    int fw = fieldW();
    int x = ox + r.x, y = oy + r.y;
    int inner = std::max(1, fw - 2);
    if (cur < first) first = cur;
    if (cur > first + inner) first = cur - inner;
    if (first < 0) first = 0;
    uint8_t a = col::Input;
    s.fill(Rect(x, y, fw, 1), ' ', a);
    bool sel = focused && selAll && !value.empty();
    for (int i = 0; i < inner && first + i < (int)value.size(); i++)
        s.put(x + 1 + i, y, (uint8_t)value[first + i], sel ? col::InputSel : a);
    if (first > 0) s.put(x, y, box::LEFT, col::InputArrow);
    if ((int)value.size() > first + inner) s.put(x + fw - 1, y, box::RIGHT, col::InputArrow);
    if (history) {
        s.put(x + fw, y, 0xDE, 0x72);
        s.put(x + fw + 1, y, 0x19, col::History);
        s.put(x + fw + 2, y, 0xDD, 0x72);
    }
    if (focused) s.setCursor(x + 1 + cur - first, y);
}

bool InputLine::key(const Event& e) {
    int k = e.key;
    bool ctrl = e.mods & M_CTRL;
    if (e.mods & M_ALT) return false;
    if (!ctrl && k >= 32 && k < 256) {
        if (selAll) { value.clear(); cur = 0; selAll = false; }
        if ((int)value.size() < maxLen) { value.insert(value.begin() + cur, (char)k); cur++; }
        if (onChange) onChange();
        return true;
    }
    bool changed = false;
    switch (k) {
    case K_LEFT: selAll = false; if (ctrl) { while (cur > 0 && value[cur - 1] == ' ') cur--; while (cur > 0 && value[cur - 1] != ' ') cur--; } else if (cur > 0) cur--; return true;
    case K_RIGHT: selAll = false; if (ctrl) { while (cur < (int)value.size() && value[cur] != ' ') cur++; while (cur < (int)value.size() && value[cur] == ' ') cur++; } else if (cur < (int)value.size()) cur++; return true;
    case K_HOME: selAll = false; cur = 0; return true;
    case K_END: selAll = false; cur = (int)value.size(); return true;
    case K_BS:
        if (selAll) { value.clear(); cur = 0; selAll = false; changed = true; }
        else if (cur > 0) { value.erase(cur - 1, 1); cur--; changed = true; }
        break;
    case K_DEL:
        if (selAll) { value.clear(); cur = 0; selAll = false; changed = true; }
        else if (cur < (int)value.size()) { value.erase(cur, 1); changed = true; }
        break;
    case K_DOWN:
        if (history) { showHistory(); return true; }
        return false;
    case 'Y':
        if (ctrl) { value.clear(); cur = 0; changed = true; break; }
        return false;
    default:
        return false;
    }
    if (changed && onChange) onChange();
    return true;
}

bool InputLine::mouse(const Event& e, int lx, int) {
    if (history && lx >= fieldW()) { if (e.down) showHistory(); return true; }
    if (e.down) {
        if (e.dbl) { selAll = true; return true; }
        selAll = false;
        cur = std::max(0, std::min((int)value.size(), first + lx - 1));
    }
    return true;
}

void InputLine::showHistory() {
    if (!history || history->empty() || !dlg) return;
    int n = (int)history->size();
    int h = std::min(n, 8) + 2;
    int ax = dlg->r.x + r.x, ay = dlg->r.y + r.y + 1;
    Dialog d(r.w + 1, h, "");
    d.r = Rect(ax, ay, r.w + 1, h);
    if (d.r.bottom() > g_scr.h - 1) d.r.y = std::max(1, g_scr.h - 1 - h);
    ListBox* lb = d.add(new ListBox(Rect(1, 1, r.w - 1, h - 2)));
    for (int i = n - 1; i >= 0; i--) lb->items.push_back((*history)[i]);
    lb->onActivate = [&] { d.end(cmOK); };
    if (d.run() == cmOK && lb->sel >= 0 && lb->sel < (int)lb->items.size()) {
        set(lb->items[lb->sel]);
        if (onChange) onChange();
    }
}

void Button::draw(Screen& s, int ox, int oy, bool focused) {
    int x = ox + r.x, y = oy + r.y;
    int fw = r.w - 1;
    uint8_t a = !enabled ? col::ButtonDis : focused ? col::ButtonFocus : isDefault ? col::ButtonDef : col::Button;
    uint8_t ha = !enabled ? col::ButtonDis : col::ButtonHot;
    s.fill(Rect(x, y, fw, 1), ' ', a);
    int tl = hotLen(text);
    s.hotText(x + std::max(0, (fw - tl) / 2), y, text, a, ha);
    if (focused && enabled) {
        s.put(x, y, box::RIGHT, a);
        s.put(x + fw - 1, y, box::LEFT, a);
    }
    s.put(x + fw, y, 0xDC, col::ButtonShadow);
    for (int i = 1; i <= fw; i++) s.put(x + i, y + 1, 0xDF, col::ButtonShadow);
}
void Button::press() { if (enabled && dlg) dlg->press(cmd); }
bool Button::key(const Event& e) {
    if (e.mods) return false;
    if (e.key == ' ' || e.key == K_ENTER) { press(); return true; }
    return false;
}
bool Button::mouse(const Event& e, int lx, int ly) {
    if (e.up && lx >= 0 && lx < r.w && ly == 0) press();
    return true;
}
void Button::activateHot() { press(); }

void Cluster::draw(Screen& s, int ox, int oy, bool focused) {
    int x = ox + r.x, y = oy + r.y;
    s.fill(Rect(x, y, r.w, r.h), ' ', col::Cluster);
    int rows = std::max(1, r.h), cw = colWidth();
    for (int i = 0; i < (int)items.size(); i++) {
        int cx = x + (i / rows) * cw, cy = y + i % rows;
        bool f = focused && i == sel;
        uint8_t a = f ? col::ClusterFocus : col::Cluster;
        std::string mark = radio ? (checked(i) ? " (\x07) " : " ( ) ") : (checked(i) ? " [X] " : " [ ] ");
        s.text(cx, cy, mark, a);
        s.hotText(cx + 5, cy, items[i], a, f ? col::ClusterFocus : col::ClusterHot, cw - 5);
        if (f) s.setCursor(cx + 2, cy);
    }
}
int Cluster::itemHot(int k) const {
    for (int i = 0; i < (int)items.size(); i++) if (hotChar(items[i]) == k) return i;
    return -1;
}
void Cluster::toggle(int i) {
    if (i < 0 || i >= (int)items.size()) return;
    if (radio) value = i;
    else value ^= 1u << i;
}
bool Cluster::key(const Event& e) {
    if (e.mods & (M_CTRL | M_ALT)) return false;
    int n = (int)items.size(), rows = std::max(1, r.h);
    switch (e.key) {
    case K_UP: sel = (sel + n - 1) % n; if (radio) value = sel; return true;
    case K_DOWN: sel = (sel + 1) % n; if (radio) value = sel; return true;
    case K_LEFT: if (sel - rows >= 0) sel -= rows; else sel = (sel + n - 1) % n; if (radio) value = sel; return true;
    case K_RIGHT: if (sel + rows < n) sel += rows; else sel = (sel + 1) % n; if (radio) value = sel; return true;
    case ' ': toggle(sel); return true;
    }
    if (e.key < 256 && e.key > 32) {
        int i = itemHot(toupper(e.key));
        if (i >= 0) { sel = i; toggle(i); return true; }
    }
    return false;
}
bool Cluster::mouse(const Event& e, int lx, int ly) {
    int rows = std::max(1, r.h);
    int i = (lx / std::max(1, colWidth())) * rows + ly;
    if (i >= 0 && i < (int)items.size()) {
        sel = i;
        if (e.up) toggle(i);
    }
    return true;
}

void ListBox::select(int i) {
    int n = (int)items.size();
    if (n == 0) { sel = 0; top = 0; return; }
    i = std::max(0, std::min(i, n - 1));
    bool ch = i != sel;
    sel = i;
    if (sel < top) top = sel;
    if (sel >= top + rows()) top = sel - rows() + 1;
    if (ch && onChange) onChange();
}

void ListBox::draw(Screen& s, int ox, int oy, bool focused) {
    int x = ox + r.x, y = oy + r.y;
    int cw = r.w - 1;
    int n = (int)items.size();
    if (top > std::max(0, n - rows())) top = std::max(0, n - rows());
    for (int i = 0; i < r.h; i++) {
        int idx = top + i;
        bool isSel = idx == sel && idx < n;
        uint8_t a = col::List;
        if (colorFn && idx < n) a = colorFn(idx, isSel, focused);
        else if (isSel) a = focused ? col::ListFocus : col::ListSel;
        s.fill(Rect(x, y + i, cw, 1), ' ', a);
        if (idx < n) s.text(x + 1, y + i, items[idx], a, cw - 1);
        if (isSel && focused) s.setCursor(x + 1, y + i);
    }
    drawVScroll(s, x + cw, y, r.h, n, top, r.h, col::Scroll);
    if (focused && n == 0) s.setCursor(x + 1, y);
}

bool ListBox::key(const Event& e) {
    if (e.mods & (M_CTRL | M_ALT)) return false;
    int n = (int)items.size();
    switch (e.key) {
    case K_UP: search.clear(); select(sel - 1); return true;
    case K_DOWN: search.clear(); select(sel + 1); return true;
    case K_PGUP: search.clear(); select(sel - rows() + 1); return true;
    case K_PGDN: search.clear(); select(sel + rows() - 1); return true;
    case K_HOME: search.clear(); select(0); return true;
    case K_END: search.clear(); select(n - 1); return true;
    case K_ENTER: if (onActivate && n) { onActivate(); return true; } return false;
    case K_BS: if (!search.empty()) search.pop_back(); return true;
    }
    if (e.key > 32 && e.key < 256) {
        std::string t = search + (char)e.key;
        for (int pass = 0; pass < 2; pass++) {
            for (int k = 0; k < n; k++) {
                int i = (pass == 0 ? sel + k : k) % n;
                const std::string& it = items[i];
                bool ok = it.size() >= t.size();
                for (size_t j = 0; ok && j < t.size(); j++) ok = tolower((unsigned char)it[j]) == tolower((unsigned char)t[j]);
                if (ok) { search = t; select(i); return true; }
            }
            if (pass == 0 && search.empty()) break;
            t = std::string(1, (char)e.key);
        }
        return true;
    }
    return false;
}

bool ListBox::mouse(const Event& e, int lx, int ly) {
    int n = (int)items.size();
    if (e.wheel) { top = std::max(0, std::min(top + e.wheel, std::max(0, n - rows()))); return true; }
    if (lx >= r.w - 1) {
        if (e.down || (e.move && e.buttonHeld)) top = scrollHit(ly, r.h, n, top, r.h);
        return true;
    }
    if (ly < 0) { if (e.move) select(sel - 1); return true; }
    if (ly >= r.h) { if (e.move) select(sel + 1); return true; }
    int idx = top + ly;
    if (idx < n && (e.down || e.move)) select(idx);
    if (e.down && e.dbl && idx < n && onActivate) onActivate();
    return true;
}

// ---------------------------------------------------------------- dialog
Dialog::Dialog(int w, int h, const std::string& t) {
    r = Rect(0, 0, w, h);
    title = t;
    center();
}

void Dialog::center() {
    r.x = std::max(0, (g_scr.w - r.w) / 2);
    r.y = std::max(1, (g_scr.h - r.h) / 2);
}

void Dialog::draw(Screen& s) {
    s.hideCursor();
    s.fill(r, ' ', col::DlgBack);
    s.frame(r, col::DlgFrame, true);
    s.shadow(r);
    if (!title.empty()) {
        std::string t = " " + title + " ";
        s.text(r.x + std::max(1, (r.w - (int)t.size()) / 2), r.y, t, col::DlgFrame, r.w - 2);
    }
    if (r.w > 8 && !title.empty()) {
        s.put(r.x + 2, r.y, '[', col::DlgFrame);
        s.put(r.x + 3, r.y, box::SQUARE, col::DlgIcon);
        s.put(r.x + 4, r.y, ']', col::DlgFrame);
    }
    for (int i = 0; i < (int)controls.size(); i++) controls[i]->draw(s, r.x, r.y, i == focus);
}

Button* Dialog::defaultButton() {
    for (auto& c : controls) if (auto* b = dynamic_cast<Button*>(c.get())) if (b->isDefault && b->enabled) return b;
    return nullptr;
}

void Dialog::press(int cmd) {
    if (onCommand && onCommand(*this, cmd)) return;
    end(cmd);
}

void Dialog::focusNext(int dir) {
    int n = (int)controls.size();
    if (n == 0) return;
    int i = focus < 0 ? 0 : focus;
    for (int k = 0; k < n; k++) {
        i = (i + dir + n) % n;
        if (controls[i]->focusable && controls[i]->enabled) { setFocus(controls[i].get()); return; }
    }
}

void Dialog::setFocus(Control* c) {
    for (int i = 0; i < (int)controls.size(); i++)
        if (controls[i].get() == c && c->focusable && c->enabled) {
            if (focus != i) {
                focus = i;
                if (auto* il = dynamic_cast<InputLine*>(c)) { il->selAll = true; il->cur = (int)il->value.size(); }
                if (onFocusChange) onFocusChange(*this);
            }
            return;
        }
}

int Dialog::run() {
    pushLayer([this](Screen& s) { draw(s); });
    done = false;
    bool moving = false;
    int mdx = 0, mdy = 0;
    std::string savedHint = g_statusHint;
    while (!done) {
        Event e = getEvent();
        if (e.type == Event::RESIZE) {
            if (r.right() > g_scr.w || r.bottom() > g_scr.h) center();
            continue;
        }
        if (e.type == Event::KEY) {
            Control* f = focused();
            if (e.key == K_ESC && !e.mods) { end(cmCancel); break; }
            if (e.key == K_TAB && !(e.mods & (M_CTRL | M_ALT))) { focusNext((e.mods & M_SHIFT) ? -1 : 1); continue; }
            if (f && f->enabled && f->key(e)) continue;
            if (e.key == K_ENTER && !e.mods) {
                if (Button* b = defaultButton()) b->press();
                else press(cmOK);
                continue;
            }
            if (e.key == K_F1 && !e.mods) { press(cmHelp); continue; }
            int k = 0;
            if ((e.mods & M_ALT) && e.key < 256) k = toupper(e.key);
            else if (!e.mods && e.key > 32 && e.key < 256 && !(f && f->wantsLetters())) k = toupper(e.key);
            if (k) {
                for (auto& c : controls) {
                    if (!c->enabled) continue;
                    if (c->hotkey() == k) { c->activateHot(); break; }
                    if (auto* cl = dynamic_cast<Cluster*>(c.get())) {
                        int i = cl->itemHot(k);
                        if (i >= 0) { setFocus(cl); cl->sel = i; cl->toggle(i); break; }
                    }
                }
            }
            continue;
        }
        if (e.type == Event::MOUSE) {
            if (moving) {
                if (e.move || e.buttonHeld) {
                    r.x = std::max(0, std::min(e.mx - mdx, g_scr.w - r.w));
                    r.y = std::max(1, std::min(e.my - mdy, g_scr.h - r.h - 1));
                }
                if (e.up || !e.buttonHeld) moving = false;
                continue;
            }
            if (capture) {
                capture->mouse(e, e.mx - r.x - capture->r.x, e.my - r.y - capture->r.y);
                if (e.up || !e.buttonHeld) capture = nullptr;
                continue;
            }
            int lx = e.mx - r.x, ly = e.my - r.y;
            if (e.wheel) {
                for (int i = (int)controls.size() - 1; i >= 0; i--)
                    if (controls[i]->r.contains(lx, ly)) { controls[i]->mouse(e, lx - controls[i]->r.x, ly - controls[i]->r.y); break; }
                continue;
            }
            if (!e.down) continue;
            if (!r.contains(e.mx, e.my)) continue;
            if (ly == 0) {
                if (lx >= 2 && lx <= 4 && !title.empty()) { end(cmCancel); break; }
                moving = true; mdx = lx; mdy = ly;
                continue;
            }
            for (int i = (int)controls.size() - 1; i >= 0; i--) {
                Control* c = controls[i].get();
                // buttons include their shadow row
                if (c->r.contains(lx, ly) && c->enabled) {
                    if (c->focusable) setFocus(c);
                    c->mouse(e, lx - c->r.x, ly - c->r.y);
                    if (e.buttonHeld && !done) capture = c;
                    break;
                }
            }
        }
    }
    capture = nullptr;
    g_statusHint = savedHint;
    popLayer();
    return result;
}

// ---------------------------------------------------------------- canned dialogs
static std::vector<std::string> wrap(const std::string& text, int w) {
    std::vector<std::string> out;
    size_t st = 0;
    while (st <= text.size()) {
        size_t nl = text.find('\n', st);
        std::string para = text.substr(st, nl == std::string::npos ? std::string::npos : nl - st);
        bool center = !para.empty() && para[0] == '\x03';
        if (center) para = para.substr(1);
        while ((int)para.size() > w) {
            int cut = w;
            while (cut > 0 && para[cut] != ' ') cut--;
            if (cut == 0) cut = w;
            out.push_back((center ? "\x03" : "") + para.substr(0, cut));
            para = para.substr(cut);
            while (!para.empty() && para[0] == ' ') para.erase(0, 1);
        }
        out.push_back((center ? "\x03" : "") + para);
        if (nl == std::string::npos) break;
        st = nl + 1;
    }
    return out;
}

int messageBox(const std::string& text, int buttons, const std::string& title) {
    int tw = 36;
    for (auto& l : wrap(text, 60)) tw = std::max(tw, (int)l.size() - (l.size() && l[0] == '\x03' ? 1 : 0));
    tw = std::min(tw, 60);
    auto lines = wrap(text, tw);
    int w = tw + 6, h = (int)lines.size() + 6;
    Dialog d(w, h, title);
    std::string t;
    for (size_t i = 0; i < lines.size(); i++) t += (i ? "\n" : "") + lines[i];
    d.add(new StaticText(Rect(3, 2, tw, (int)lines.size()), t));
    std::vector<std::pair<std::string, int>> bs;
    switch (buttons) {
    case mbOKCancel: bs = {{"O~K~", cmOK}, {"Cancel", cmCancel}}; break;
    case mbYesNo: bs = {{"~Y~es", cmYes}, {"~N~o", cmNo}}; break;
    case mbYesNoCancel: bs = {{"~Y~es", cmYes}, {"~N~o", cmNo}, {"Cancel", cmCancel}}; break;
    default: bs = {{"O~K~", cmOK}}; break;
    }
    int bw = 10, gap = 2;
    int total = (int)bs.size() * bw + ((int)bs.size() - 1) * gap;
    int x = (w - total) / 2;
    Button* first = nullptr;
    for (size_t i = 0; i < bs.size(); i++) {
        Button* b = d.add(new Button(x + (int)i * (bw + gap), h - 3, bw, bs[i].first, bs[i].second, i == 0));
        if (!first) first = b;
    }
    d.setFocus(first);
    return d.run();
}

bool inputBox(const std::string& title, const std::string& label, std::string& value, std::vector<std::string>* history) {
    int w = std::max(48, hotLen(label) + 8);
    Dialog d(w, 8, title);
    InputLine* in = d.add(new InputLine(Rect(3, 3, w - 6 - (history ? 3 : 0), 1), value));
    in->history = history;
    d.add(new Label(2, 2, label, in));
    d.add(new Button(w / 2 - 12, 5, 10, "O~K~", cmOK, true));
    d.add(new Button(w / 2 + 2, 5, 10, "Cancel", cmCancel));
    d.setFocus(in);
    if (d.run() != cmOK) return false;
    value = in->value;
    if (history && !value.empty()) {
        history->erase(std::remove(history->begin(), history->end(), value), history->end());
        history->push_back(value);
        if (history->size() > 20) history->erase(history->begin());
    }
    return true;
}

static std::vector<Dialog*> g_infoBoxes;
void showInfoBox(Dialog* d) {
    g_infoBoxes.push_back(d);
    pushLayer([d](Screen& s) { d->draw(s); s.hideCursor(); });
    redraw();
}
void closeInfoBox() {
    if (!g_infoBoxes.empty()) { g_infoBoxes.pop_back(); popLayer(); }
}

// ---------------------------------------------------------------- menus
struct MenuLevel {
    std::vector<MenuItem>* items;
    Rect r;
    int sel;
};

static int firstSelectable(const std::vector<MenuItem>& it) {
    for (int i = 0; i < (int)it.size(); i++) if (!it[i].sep) return i;
    return 0;
}

static MenuLevel makeLevel(std::vector<MenuItem>* items, int x, int y) {
    int cw = 0;
    for (auto& m : *items) {
        if (m.sep) continue;
        int w = hotLen(m.text) + (m.key.empty() ? 0 : (int)m.key.size() + 3) + (m.sub.empty() ? 0 : 2);
        cw = std::max(cw, w);
    }
    MenuLevel l;
    l.items = items;
    l.r = Rect(x, y, cw + 4, (int)items->size() + 2);
    if (l.r.right() + 2 > g_scr.w) l.r.x = std::max(0, g_scr.w - l.r.w - 2);
    if (l.r.bottom() + 1 > g_scr.h - 1) l.r.y = std::max(1, g_scr.h - 2 - l.r.h);
    l.sel = firstSelectable(*items);
    return l;
}

static void drawLevel(Screen& s, const MenuLevel& l, const std::function<bool(int)>& enabled) {
    const Rect& r = l.r;
    s.fill(r, ' ', col::MenuBar);
    s.frame(r, col::MenuBar, false);
    s.shadow(r);
    for (int i = 0; i < (int)l.items->size(); i++) {
        const MenuItem& m = (*l.items)[i];
        int y = r.y + 1 + i;
        if (m.sep) {
            s.put(r.x, y, box::LT, col::MenuBar);
            for (int x = r.x + 1; x < r.right() - 1; x++) s.put(x, y, box::SH, col::MenuBar);
            s.put(r.right() - 1, y, box::RT, col::MenuBar);
            continue;
        }
        bool en = m.cmd == 0 || !enabled || enabled(m.cmd);
        bool sel = i == l.sel;
        uint8_t a = sel ? (en ? col::MenuSel : col::MenuSelDis) : (en ? col::MenuBar : col::MenuDis);
        uint8_t ha = en ? (sel ? col::MenuSelHot : col::MenuHot) : a;
        s.fill(Rect(r.x + 1, y, r.w - 2, 1), ' ', a);
        s.hotText(r.x + 2, y, m.text, a, ha);
        if (!m.key.empty()) s.text(r.right() - 2 - (int)m.key.size(), y, m.key, a);
        if (!m.sub.empty()) s.put(r.right() - 3, y, box::RIGHT, a);
    }
}

int MenuBar::barX(int i) const {
    int x = 1;
    for (int k = 0; k < i; k++) x += hotLen(items[k].text) + 2;
    return x;
}

int MenuBar::itemAt(int x) const {
    for (int i = 0; i < (int)items.size(); i++) {
        int bx = barX(i);
        if (x >= bx && x < bx + hotLen(items[i].text) + 2) return i;
    }
    return -1;
}

int MenuBar::findHot(int k) const {
    for (int i = 0; i < (int)items.size(); i++) if (hotChar(items[i].text) == k) return i;
    return -1;
}

void MenuBar::draw(Screen& s, int hl) const {
    s.fill(Rect(0, 0, s.w, 1), ' ', col::MenuBar);
    for (int i = 0; i < (int)items.size(); i++) {
        int x = barX(i);
        bool sel = i == hl;
        uint8_t a = sel ? col::MenuSel : col::MenuBar;
        s.fill(Rect(x, 0, hotLen(items[i].text) + 2, 1), ' ', a);
        s.hotText(x + 1, 0, items[i].text, a, sel ? col::MenuSelHot : col::MenuHot);
    }
}

static int runMenu(MenuBar* bar, int cur, bool open, std::vector<MenuItem>* root, int px, int py, const Event* mev,
                   const std::function<bool(int)>& enabled) {
    std::vector<MenuLevel> stack;
    auto openDrop = [&]() {
        stack.clear();
        if (bar) {
            if (!bar->items[cur].sub.empty()) stack.push_back(makeLevel(&bar->items[cur].sub, bar->barX(cur), 1));
        } else stack.push_back(makeLevel(root, px, py));
    };
    if (!bar) open = true;
    if (open) openDrop();
    auto updateHint = [&]() {
        if (!stack.empty()) {
            const MenuLevel& l = stack.back();
            g_statusHint = (*l.items)[l.sel].help;
        } else if (bar) g_statusHint = bar->items[cur].help;
        if (g_statusHint.empty()) g_statusHint = " ";
    };
    std::string savedHint = g_statusHint;
    pushLayer([&](Screen& s) {
        if (bar) bar->draw(s, cur);
        for (auto& l : stack) drawLevel(s, l, enabled);
        s.hideCursor();
    });
    auto isEnabled = [&](const MenuItem& m) { return m.cmd == 0 || !enabled || enabled(m.cmd); };
    int result = 0;
    bool finished = false;
    // choose the item under the cursor; returns true when an item should execute
    auto activate = [&](int level) -> bool {
        MenuLevel& l = stack[level];
        MenuItem& m = (*l.items)[l.sel];
        if (m.sep) return false;
        if (!m.sub.empty()) {
            stack.resize(level + 1);
            stack.push_back(makeLevel(&m.sub, l.r.x + std::min(l.r.w - 4, 12), l.r.y + l.sel + 2));
            return false;
        }
        if (!isEnabled(m)) return false;
        result = m.cmd;
        finished = true;
        return true;
    };
    bool mouseMode = mev != nullptr;
    Event pendingMouse;
    if (mev) pendingMouse = *mev;
    // the click that opened the menu has already been handled (it chose `cur`)
    bool havePending = mev != nullptr && !(bar && mev->my == 0);
    while (!finished) {
        updateHint();
        Event e;
        if (havePending) { e = pendingMouse; havePending = false; }
        else e = getEvent();
        if (e.type == Event::KEY) {
            mouseMode = false;
            int k = e.key;
            if (k == K_F10) { finished = true; break; }
            if (k == K_ESC) {
                if (!stack.empty()) {
                    stack.pop_back();
                    if (stack.empty()) { if (!bar) finished = true; else open = false; }
                } else finished = true;
                continue;
            }
            if ((e.mods & M_ALT) && bar && k < 256) {
                int i = bar->findHot(toupper(k));
                if (i >= 0) { cur = i; open = true; openDrop(); }
                else if (k == ' ' ) { cur = 0; open = true; openDrop(); }
                continue;
            }
            if (stack.empty()) {
                // on the bar
                if (k == K_LEFT) cur = (cur + (int)bar->items.size() - 1) % (int)bar->items.size();
                else if (k == K_RIGHT) cur = (cur + 1) % (int)bar->items.size();
                else if (k == K_DOWN || k == K_ENTER) { open = true; openDrop(); }
                else if (k > 32 && k < 256 && !e.mods) {
                    int i = bar->findHot(toupper(k));
                    if (i >= 0) { cur = i; open = true; openDrop(); }
                }
                continue;
            }
            MenuLevel& l = stack.back();
            int n = (int)l.items->size();
            if (k == K_UP) { do l.sel = (l.sel + n - 1) % n; while ((*l.items)[l.sel].sep); }
            else if (k == K_DOWN) { do l.sel = (l.sel + 1) % n; while ((*l.items)[l.sel].sep); }
            else if (k == K_HOME) { l.sel = firstSelectable(*l.items); }
            else if (k == K_END) { l.sel = n - 1; while ((*l.items)[l.sel].sep) l.sel--; }
            else if (k == K_ENTER) activate((int)stack.size() - 1);
            else if (k == K_LEFT) {
                if (stack.size() > 1) stack.pop_back();
                else if (bar) { cur = (cur + (int)bar->items.size() - 1) % (int)bar->items.size(); openDrop(); }
            } else if (k == K_RIGHT) {
                if (!(*l.items)[l.sel].sub.empty()) activate((int)stack.size() - 1);
                else if (bar) { cur = (cur + 1) % (int)bar->items.size(); openDrop(); }
            } else if (k > 32 && k < 256 && !(e.mods & M_CTRL)) {
                for (int i = 0; i < n; i++)
                    if (!(*l.items)[i].sep && hotChar((*l.items)[i].text) == toupper(k)) { l.sel = i; activate((int)stack.size() - 1); break; }
            }
            continue;
        }
        if (e.type == Event::MOUSE) {
            if (e.wheel) continue;
            bool press = e.down || (e.move && e.buttonHeld);
            if (!e.down && !e.up && !(e.move && e.buttonHeld)) continue;
            mouseMode = true;
            // inside a popup?
            int hitLevel = -1;
            for (int i = (int)stack.size() - 1; i >= 0; i--) if (stack[i].r.contains(e.mx, e.my)) { hitLevel = i; break; }
            if (hitLevel >= 0) {
                MenuLevel& l = stack[hitLevel];
                int idx = e.my - l.r.y - 1;
                if (idx >= 0 && idx < (int)l.items->size() && !(*l.items)[idx].sep) {
                    l.sel = idx;
                    stack.resize(hitLevel + 1);
                    if (!(*l.items)[idx].sub.empty() && press) activate(hitLevel);
                    else if (e.up) activate(hitLevel);
                }
                continue;
            }
            if (bar && e.my == 0) {
                int i = bar->itemAt(e.mx);
                if (i >= 0) {
                    if (e.down && open && i == cur && !stack.empty()) { finished = true; break; }
                    if (i != cur || stack.empty()) { cur = i; open = true; openDrop(); }
                }
                continue;
            }
            if (e.down) { finished = true; break; }
        }
    }
    (void)mouseMode;
    popLayer();
    g_statusHint = savedHint;
    return result;
}

int MenuBar::run(int startItem, bool dropDown, const Event* mouseEv) {
    return runMenu(this, startItem, dropDown, nullptr, 0, 0, mouseEv, enabled);
}

int popupMenu(int x, int y, std::vector<MenuItem>& items, std::function<bool(int)> enabled) {
    return runMenu(nullptr, 0, true, &items, x, y, nullptr, enabled);
}

} // namespace ide
