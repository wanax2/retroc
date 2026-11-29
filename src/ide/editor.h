// editor.h - text buffer and editor view (Borland IDE style: WordStar + CUA keys)
#pragma once
#include "tui.h"
#include <string>
#include <vector>
#include <set>

namespace ide {

struct Pos {
    int line = 0, col = 0;          // col: byte index into the line
    Pos() {}
    Pos(int l, int c) : line(l), col(c) {}
    bool operator<(const Pos& o) const { return line < o.line || (line == o.line && col < o.col); }
    bool operator==(const Pos& o) const { return line == o.line && col == o.col; }
    bool operator!=(const Pos& o) const { return !(*this == o); }
    bool operator<=(const Pos& o) const { return !(o < *this); }
};

// editor-wide settings (shared by all edit windows)
struct EditorOptions {
    int tabSize = 8;
    bool autoIndent = true;
    bool useTabChar = false;        // Tab key inserts a tab character
    bool persistentBlocks = false;
    bool syntaxHighlight = true;
    bool backupFiles = true;
    bool cursorThroughTabs = true;
    bool insertMode = true;
};
extern EditorOptions g_edOpts;

struct FindOptions {
    std::string text, replaceWith;
    bool caseSensitive = false, wholeWords = false, regex = false;
    bool backward = false, selectedOnly = false, entireScope = false;
    bool promptReplace = true, replaceAll = false;
};

// commands an editor key may ask the application to perform
enum EdCommand {
    ED_NONE = 0, ED_HANDLED = 1,
    ED_SAVE = 1000, ED_FIND, ED_REPLACE, ED_SEARCH_AGAIN, ED_READ_BLOCK, ED_WRITE_BLOCK, ED_GOTO_LINE, ED_PRINT_BLOCK
};

// syntax colour classes
enum Syn : uint8_t { S_TEXT, S_KEYWORD, S_COMMENT, S_STRING, S_NUMBER, S_PREPROC, S_SYMBOL, S_ILLEGAL };

class Editor {
public:
    std::vector<std::string> lines{std::string()};
    bool crlf = true;              // line ending style found in the file
    bool ctrlZ = false;            // file had a trailing ^Z
    bool modified = false;
    bool readOnly = false;
    bool highlight = true;         // C/C++ syntax colouring for this buffer
    bool asmSyntax = false;        // colour as assembler source instead

    // cursor: (line, visual column); may sit beyond the end of the line
    int curLine = 0, curVCol = 0;
    int topLine = 0, leftCol = 0;   // scroll position
    int viewW = 78, viewH = 20;     // last drawn size
    // block
    bool hasSel = false;
    int selALine = 0, selAVCol = 0, selBLine = 0, selBVCol = 0;
    bool blockHidden = false;
    bool stickySel = false;        // WordStar block (Ctrl+K): survives cursor movement
    int markers[10][2];
    int prefix = 0;                // pending ^K / ^Q prefix
    int highlightLine = -1;        // message tracking highlight
    int execLine = -1;             // debugger execution bar
    std::set<int> bpLines;         // lines with breakpoints

    Editor();
    bool load(const std::string& path, std::string* err);
    bool save(const std::string& path, std::string* err);
    std::string text() const;
    void setText(const std::string& s);

    // primitives (recorded for undo)
    Pos insert(Pos p, const std::string& s);
    std::string erase(Pos a, Pos b);
    std::string getText(Pos a, Pos b) const;

    // visual column helpers
    int vcolOf(int line, int col) const;
    int colOf(int line, int vcol, bool* inside = nullptr) const;
    Pos cursorPos() const;                       // byte position, clamped to the line
    void setCursor(Pos p, bool select = false);
    void setCursorV(int line, int vcol, bool select = false);
    Pos materialize();                           // make the cursor position a real byte position (pads / splits tabs)

    // block
    bool selection(Pos* a, Pos* b) const;        // normalised byte range; false if none/empty
    void clearSel() { hasSel = false; }
    std::string selectedText() const;
    void deleteSelection();
    void selectAll();
    void selectWord();

    // editing commands
    void typeChar(int ch);
    void newLine();
    void backspace();
    void delChar();
    void delLine();
    void delToEol();
    void delWordRight();
    void tab();
    void indentBlock(int dir);
    void paste(const std::string& s);
    bool undo();
    bool redo();

    // movement
    void moveTo(int line, int vcol, bool select);
    void wordLeft(bool sel);
    void wordRight(bool sel);
    void ensureVisible();
    void scrollTo(int top, int left);
    bool matchBrace();

    // search
    bool find(const FindOptions& o, bool fromCursor, Pos* fa, Pos* fb);
    bool findInLine(const FindOptions& o, int line, int startCol, int endCol, bool backward, int* ma, int* mb) const;

    // key/mouse handling; returns an EdCommand
    int handleKey(const tui::Event& e);
    void mouse(const tui::Event& e, int lx, int ly, bool drag);

    // drawing
    void draw(tui::Screen& s, const tui::Rect& r, bool active);
    std::string prefixHint() const;

    // undo machinery
    struct UndoRec { bool ins; Pos a, b; std::string text; int curLine, curVCol; int group; };
    std::vector<UndoRec> undoStack, redoStack;
    int group = 1;
    bool lastWasTyping = false;
    void newGroup() { group++; lastWasTyping = false; }
    bool replaying = false;

    // highlight cache
    std::vector<uint8_t> lineState;      // state at line start (1 = inside block comment)
    int stateValid = 0;
    void invalidate(int line) { if (line < stateValid) stateValid = line; }
    void syntaxLine(int line, std::vector<uint8_t>& cls);
    int stateAt(int line);

    int lineCount() const { return (int)lines.size(); }
private:
    void selMoveBegin(bool select, int oldLine, int oldVCol);
};

bool isIdentChar(int c);
std::string wordAt(const std::string& line, int col);

} // namespace ide
