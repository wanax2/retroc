// pp.h - tokenizer and C preprocessor (Turbo C dialect)
#pragma once
#include "util.h"

enum TokKind { TK_IDENT, TK_PUNCT, TK_NUM, TK_STR, TK_CHAR, TK_EOF };

typedef std::shared_ptr<const std::set<std::string>> HideSet;

struct Token {
    TokKind kind = TK_EOF;
    std::string text;      // spelling (strings/chars include quotes)
    SrcLoc loc;
    bool bol = false;      // first token on a line
    bool space = false;    // preceded by whitespace
    HideSet hide;
    bool is(const char* s) const { return (kind == TK_PUNCT || kind == TK_IDENT) && text == s; }
};

std::vector<Token> tokenizeBuffer(const std::string& src, const std::string* file);

struct Macro {
    bool funcLike = false;
    bool variadic = false;
    std::vector<std::string> params;
    std::vector<Token> body;
    int builtin = 0; // 1=__LINE__ 2=__FILE__
};

struct TokStack {
    std::vector<Token> v; // back() is next token
    bool empty() const { return v.empty(); }
    Token pop() { Token t = std::move(v.back()); v.pop_back(); return t; }
    const Token& peek() const { return v.back(); }
    void pushFront(const std::vector<Token>& toks) { for (size_t i = toks.size(); i-- > 0;) v.push_back(toks[i]); }
    void push(const Token& t) { v.push_back(t); }
};

class Preprocessor {
public:
    std::vector<std::string> userIncludeDirs;
    std::vector<std::string> sysIncludeDirs;
    std::map<std::string, Macro> macros;
    std::vector<std::string> dependencies;

    void define(const std::string& name, const std::string& value);
    void undefine(const std::string& name);
    std::vector<Token> run(const std::string& path);

private:
    struct CondState { bool active; bool anyTaken; bool inElse; bool parentActive; };
    std::vector<CondState> conds;
    std::set<std::string> onceFiles;
    int includeDepth = 0;

    bool expandMacro(TokStack& in, Token& tok);
    std::vector<Token> readLine(TokStack& in);
    void directive(TokStack& in, const Token& hash, std::vector<Token>& out);
    long long evalIf(std::vector<Token> line, const SrcLoc& loc);
    void includeFile(TokStack& in, std::vector<Token> line, const Token& at);
    std::vector<Token> fullyExpand(const std::vector<Token>& toks);
    bool readMacroArgs(TokStack& in, const Macro& m, const std::string& name, std::vector<std::vector<Token>>& args, Token& rparen);
    std::vector<Token> substitute(const Macro& m, const std::vector<std::vector<Token>>& args, const SrcLoc& loc);
    bool currentActive() const { return conds.empty() || conds.back().active; }
    void pushFile(TokStack& in, const std::string& path);
};

std::string stringifyTokens(const std::vector<Token>& toks);
