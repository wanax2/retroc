// ide.h - RetroC IDE: application, windows and commands
#pragma once
#include "editor.h"
#include "widgets.h"
#include "debugger.h"
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ide {

// ---------------------------------------------------------------- commands
enum AppCmd {
    // ≡
    cmAbout = cmUser, cmClearDesktop, cmRepaint,
    // File
    cmNew, cmOpen, cmSave, cmSaveAs, cmSaveAll, cmChDir, cmPrint, cmShell, cmExit,
    cmRecent0, cmRecent9 = cmRecent0 + 9,
    // Edit
    cmUndo, cmRedo, cmCut, cmCopy, cmPaste, cmClear, cmCopyExample, cmShowClip, cmSelectAll,
    // Search
    cmFind, cmReplace, cmSearchAgain, cmGotoLine, cmPrevMsg, cmNextMsg, cmLocateFunc, cmMatchPair,
    // Run
    cmRun, cmReset, cmGotoCursor, cmTrace, cmStep, cmArgs,
    // Compile
    cmCompile, cmMake, cmLink, cmBuild, cmInfo, cmRemoveMsgs,
    // Debug (not available)
    cmInspect, cmEvaluate, cmCallStack, cmAddWatch, cmBreakpoint, cmBreakpoints,
    // Project
    cmOpenPrj, cmClosePrj, cmAddItem, cmDelItem, cmPrjNotes,
    // Options
    cmOptCompiler, cmOptLinker, cmOptDirs, cmOptPrefs, cmOptEditor, cmOptRun, cmOptSave, cmOptColors,
    // Window
    cmSizeMove, cmZoom, cmTile, cmCascade, cmNextWin, cmPrevWin, cmCloseWin, cmCloseAll,
    cmMessageWin, cmProjectWin, cmUserScreen, cmListWin,
    // Help
    cmHelpContents, cmHelpIndex, cmTopicSearch, cmPrevTopic, cmHelpOnHelp, cmHelpKeyboard,
    // internal
    cmReplaceFile, cmOpenAtCursor, cmReadBlock, cmWriteBlock, cmPrintBlock,
    // debugger windows and options
    cmWatchWin, cmRegisterWin, cmOptDebugger
};

// ---------------------------------------------------------------- settings
struct Settings {
    int target = 0;                 // 0 DOS 16-bit, 1 Windows x64 console
    int model = 1;                  // 0..5 tiny..huge
    int intSize = 0;                // 0 default, 1 = 16, 2 = 32 (Windows only)
    int personality = 0;            // 0 auto, 1.. = kPersonalities[i-1]
    bool forceCpp = false, wordAlign = false, warnings = true, oldForScope = false;
    bool mapFile = false, guiSubsystem = false;
    bool sourceDebug = true;        // compile with debug information (-v)
    std::string defines, includeDirs, outputDir;
    std::string runArgs;
    std::string dosRunner, winRunner;
    bool autoSaveEditor = true, autoSaveDesktop = true, autoSaveConfig = true;
    std::vector<std::string> recent;
    std::vector<std::string> findHistory, replaceHistory, openHistory, argHistory, gotoHistory;
};

struct PersonalityInfo { const char* opt; const char* name; };
extern const PersonalityInfo kPersonalities[9];
extern const char* const kModelNames[6];

// ---------------------------------------------------------------- windows
enum WinKind { WK_EDIT, WK_MESSAGE, WK_HELP, WK_PROJECT, WK_WATCH, WK_REGS };

class App;

class Window {
public:
    Rect r, saved;
    bool zoomed = false;
    int number = 0;
    virtual ~Window() {}
    virtual WinKind kind() const = 0;
    virtual std::string title() const = 0;
    virtual void drawContent(Screen& s, const Rect& in, bool active) = 0;
    virtual int key(const Event& e) { (void)e; return 0; }               // 0 = not handled
    virtual void mouseContent(const Event& e, int lx, int ly, bool drag) { (void)e; (void)lx; (void)ly; (void)drag; }
    virtual bool vscroll(int* total, int* pos, int* page) { (void)total; (void)pos; (void)page; return false; }
    virtual void setVScroll(int pos) { (void)pos; }
    virtual bool hscroll(int* total, int* pos, int* page) { (void)total; (void)pos; (void)page; return false; }
    virtual void setHScroll(int pos) { (void)pos; }
    virtual std::string bottomInfo() const { return ""; }
    virtual uint8_t frameAttr(bool active) const { return active ? col::WinFrame : col::WinPassive; }
    virtual uint8_t iconAttr() const { return col::WinIcon; }
    virtual uint8_t backAttr() const { return 0x1E; }
    Rect inner() const { return Rect(r.x + 1, r.y + 1, r.w - 2, r.h - 2); }
    void draw(Screen& s, bool active);
};

class EditWindow : public Window {
public:
    Editor ed;
    std::string path;               // full path; empty for untitled
    std::string untitledName;
    bool isClipboard = false;
    WinKind kind() const override { return WK_EDIT; }
    std::string title() const override;
    std::string displayName() const;
    void drawContent(Screen& s, const Rect& in, bool active) override;
    int key(const Event& e) override;
    void mouseContent(const Event& e, int lx, int ly, bool drag) override;
    bool vscroll(int* total, int* pos, int* page) override;
    void setVScroll(int pos) override;
    bool hscroll(int* total, int* pos, int* page) override;
    void setHScroll(int pos) override;
    std::string bottomInfo() const override;
};

struct Message {
    std::string text;               // as displayed
    std::string file;               // full path (empty for informational lines)
    int line = 0;
    int kind = 0;                   // 0 info, 1 warning, 2 error, 3 header
};

class MessageWindow : public Window {
public:
    std::vector<Message> msgs;
    int sel = 0, top = 0, left = 0;
    WinKind kind() const override { return WK_MESSAGE; }
    std::string title() const override { return "Message"; }
    void drawContent(Screen& s, const Rect& in, bool active) override;
    int key(const Event& e) override;
    void mouseContent(const Event& e, int lx, int ly, bool drag) override;
    bool vscroll(int* total, int* pos, int* page) override;
    void setVScroll(int pos) override { top = pos; }
    bool hscroll(int* total, int* pos, int* page) override;
    void setHScroll(int pos) override { left = pos; }
    uint8_t frameAttr(bool active) const override { return active ? col::MsgFrame : col::MsgPassive; }
    uint8_t iconAttr() const override { return col::MsgIcon; }
    uint8_t backAttr() const override { return col::MsgBack; }
    void select(int i, bool track);
    int viewH = 5;
};

struct HelpLink { int line, start, len; std::string topic; };

class HelpWindow : public Window {
public:
    std::string topic;
    std::vector<std::string> lines;
    std::vector<HelpLink> links;
    std::vector<std::pair<std::string, int>> history;   // previous topics and their scroll positions
    int top = 0, sel = -1, viewH = 10;
    std::string example;
    WinKind kind() const override { return WK_HELP; }
    std::string title() const override { return "Help"; }
    void show(const std::string& t, bool push = true);
    void drawContent(Screen& s, const Rect& in, bool active) override;
    int key(const Event& e) override;
    void mouseContent(const Event& e, int lx, int ly, bool drag) override;
    bool vscroll(int* total, int* pos, int* page) override;
    void setVScroll(int pos) override { top = pos; }
    uint8_t frameAttr(bool active) const override { return active ? col::HelpFrame : 0x37; }
    uint8_t iconAttr() const override { return 0x3A; }
    uint8_t backAttr() const override { return col::HelpBack; }
    void ensureSelVisible();
};

class ProjectWindow : public Window {
public:
    int sel = 0, top = 0, viewH = 5;
    WinKind kind() const override { return WK_PROJECT; }
    std::string title() const override;
    void drawContent(Screen& s, const Rect& in, bool active) override;
    int key(const Event& e) override;
    void mouseContent(const Event& e, int lx, int ly, bool drag) override;
    bool vscroll(int* total, int* pos, int* page) override;
    void setVScroll(int pos) override { top = pos; }
    uint8_t frameAttr(bool active) const override { return active ? col::MsgFrame : col::MsgPassive; }
    uint8_t iconAttr() const override { return col::MsgIcon; }
    uint8_t backAttr() const override { return col::MsgBack; }
};

class WatchWindow : public Window {
public:
    int sel = 0, top = 0, viewH = 3;
    WinKind kind() const override { return WK_WATCH; }
    std::string title() const override { return "Watch"; }
    void drawContent(Screen& s, const Rect& in, bool active) override;
    int key(const Event& e) override;
    void mouseContent(const Event& e, int lx, int ly, bool drag) override;
    bool vscroll(int* total, int* pos, int* page) override;
    void setVScroll(int pos) override { top = pos; }
    uint8_t frameAttr(bool active) const override { return active ? col::MsgFrame : col::MsgPassive; }
    uint8_t iconAttr() const override { return col::MsgIcon; }
    uint8_t backAttr() const override { return col::MsgBack; }
};

class RegisterWindow : public Window {
public:
    WinKind kind() const override { return WK_REGS; }
    std::string title() const override { return "Registers"; }
    void drawContent(Screen& s, const Rect& in, bool active) override;
    uint8_t frameAttr(bool active) const override { return active ? col::MsgFrame : col::MsgPassive; }
    uint8_t iconAttr() const override { return col::MsgIcon; }
    uint8_t backAttr() const override { return col::MsgBack; }
};

// ---------------------------------------------------------------- application
struct Project {
    std::string path;               // .prj file
    std::vector<std::string> files; // relative to the project directory or absolute
    bool open() const { return !path.empty(); }
};

class App {
public:
    std::vector<std::unique_ptr<Window>> wins;      // z-order: back() is the active window
    MenuBar menu;
    Settings set;
    Project prj;
    std::string clip;
    FindOptions find;
    bool findValid = false;
    std::string configPath;
    std::string home;               // RetroC home (include/, lib/)
    std::string rccPath;
    int untitledCount = 0;
    bool quit = false;
    bool scripted = false;
    std::string lastExe;            // last program built
    int lastBuildLines = 0, lastErrors = 0, lastWarnings = 0;
    bool buildNoWait = false;       // Run / debugger: no "Press any key" after a clean build

    void init(int argc, char** argv);
    void run();
    void buildMenu();
    void drawBase(Screen& s);
    void drawStatus(Screen& s);
    Rect desktop() const;
    void handleEvent(const Event& e);
    bool globalKey(const Event& e);
    void execute(int cmd);
    bool enabled(int cmd);

    // windows
    Window* active() { return wins.empty() ? nullptr : wins.back().get(); }
    EditWindow* activeEditor();
    EditWindow* topEditor();
    void activate(Window* w);
    void addWindow(Window* w, bool activateIt = true);
    bool closeWindow(Window* w);
    int freeNumber();
    void zoom(Window* w);
    void tile();
    void cascade();
    void sizeMove(Window* w);
    void windowList();
    MessageWindow* messageWindow(bool create);
    HelpWindow* helpWindow(bool create);
    ProjectWindow* projectWindow(bool create);
    Window* windowAt(int x, int y);
    void mouseOnWindow(Window* w, const Event& e);

    // files
    EditWindow* openFile(const std::string& path, bool replaceActive = false);
    EditWindow* findEditor(const std::string& path);
    EditWindow* newEditor();
    bool saveEditor(EditWindow* w, bool askName);
    bool saveAll();
    bool confirmClose(EditWindow* w);
    void addRecent(const std::string& path);
    std::string fileDialog(const std::string& title, const std::string& mask, bool forSave, int* cmdOut = nullptr);
    void changeDir();

    // search
    bool findDialog(bool replace);
    void doFind(bool again);
    void doReplace();
    void gotoLine();
    void locateFunction();

    // build
    std::vector<std::string> buildFiles(std::string* exe, std::string* main);
    std::string exeFor(const std::string& src) const;
    std::string compilerArgs() const;
    bool build(bool compileOnly, bool force);
    bool upToDate(const std::vector<std::string>& files, const std::string& exe);
    void runProgram();
    void parseMessages(const std::string& out, const std::string& dir, MessageWindow* mw);
    void gotoMessage(const Message& m, bool focusEditor);
    void nextMessage(int dir);
    void compileInfo();

    // options & config
    void optCompiler();
    void optLinker();
    void optDirs();
    void optPrefs();
    void optEditor();
    void optRun();
    void loadConfig();
    void saveConfig();
    void applyKeyValue(const std::string& k, const std::string& v);
    std::string settingsText(bool includeEnv) const;
    void saveDesktop();
    bool loadDesktop();

    // project
    void openProject(const std::string& path);
    void closeProject();
    void saveProject();
    void addProjectItem();
    void deleteProjectItem(int idx);
    std::string projectDir() const;
    std::string projectFilePath(int i) const;

    // help
    void showHelp(const std::string& topic);
    void topicSearch();
    void helpIndex();
    void about();
    std::string lookupLibrary(const std::string& name);

    void userScreen();
    void shell();

    // debugger (debugui.cpp)
    dbg::Session dbgs;
    std::vector<std::string> watches;
    std::map<std::string, std::set<int>> closedBreakpoints;   // breakpoints of files without an editor
    bool debugCommand(int c);
    bool debugStart(bool* stopped);
    void debugOutcome(dbg::Session::Outcome o);
    void showExecBar();
    void clearExecBar();
    void debugReset();
    void toggleBreakpoint();
    void breakpointsDialog();
    std::vector<std::pair<std::string, int>> allBreakpoints();
    std::set<uint64_t> resolveBreakpoints(std::string* warn);
    void addWatch();
    void evaluateDialog();
    void callStackDialog();
    void inspect();
    void optDebugger();
    WatchWindow* watchWindow(bool create);
    RegisterWindow* registerWindow(bool create);
    bool dosUserScreen(bool untilKey);
    void drawDosScreen(Screen& s);
    bool debugSourceChanged();
    bool debugging() const { return dbgs.running; }
    bool winUserMode = false;       // the console belongs to the Windows program being debugged
    void setClipboard(const std::string& s);
    std::string getClipboard();
};

extern App* g_app;

// help text
const std::map<std::string, std::string>& helpTopics();

// file helpers
std::string absPath(const std::string& p);
std::string dirOf(const std::string& p);
std::string fileName(const std::string& p);
std::string extOf(const std::string& p);
std::string joinPath(const std::string& d, const std::string& f);
bool exists(const std::string& p);
bool isDir(const std::string& p);
long long fileTime(const std::string& p);
long long fileSize(const std::string& p);
std::string currentDir();
bool setCurrentDir(const std::string& d);
std::string exePath();
bool wildMatch(const std::string& mask, const std::string& name);
std::string quoteArg(const std::string& s);
std::string toUpperStr(std::string s);
std::string toLowerStr(std::string s);
std::string trim(const std::string& s);
extern const char kSep;

} // namespace ide
