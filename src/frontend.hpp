// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : frontend (loader, klasifikasi pernyataan, struktur blok, pengikatan tipe)
#pragma once
#include "common.hpp"

namespace oqc {

enum class K {
  Include, Use, MainOpen, MainClose, Var, Own, Set, FuncOpen, End, If, ElseIf, Else, While, For, When, Is,
  Loop, Repeat, Range, Bench, Return, Stop, Next, Check, Unreach, Print, Raw
};
inline const char* kindName(K k) {
  static const char* n[] = {"Include", "Use", "MainOpen", "MainClose", "Var", "Own", "Set", "Func", "End", "If", "ElseIf", "Else", "While", "For",
                            "When", "Is", "Loop", "Repeat", "Range", "Bench", "Return", "Stop", "Next", "Check", "Unreachable", "Print", "Raw"};
  return n[(int)k];
}
inline bool isOpener(K k) {
  switch (k) {
    case K::If: case K::While: case K::For: case K::When: case K::Loop: case K::Repeat:
    case K::Range: case K::Bench: case K::FuncOpen:
      return true;
    default:
      return false;
  }
}
inline bool isArm(K k) { return k == K::ElseIf || k == K::Else || k == K::Is; }
inline bool isLoopK(K k) { return k == K::While || k == K::For || k == K::Loop || k == K::Repeat || k == K::Range; }

struct Param {
  string type, name;
  bool own = false;
};
struct Stmt {
  K k = K::Raw;
  int line = 0;
  string file;
  string text;  // pernyataan tanpa komentar
  // Var: a=nama b=init c=qualifier d=tipe(set) | Own: a=nama b=tipe elemen c=jumlah
  // Set: a=nama b=tipe c="bound" | Func: a=nama ret=tipe kembali | Print: a=jenis b="n" | cond: a=kondisi
  string a, b, c, d, ret, bad;
  vector<string> args;
  vector<Param> params;
  bool implicitParam = false, obh = false;
  int depth = 0, match = -1, ctx = 0;
  bool dead = false;  // dihapus optimizer
};

struct SrcLine {
  string file;
  int no;
  string text;
  bool obh;
};

struct Program {
  vector<Stmt> st;
  string mainFile;
  bool hasMain = false;
  vector<string> includes;
  vector<string> usedFiles;
};

// ------------------------------------------------------------------ komentar
inline string stripComments(const string& s, bool& inBlock) {
  string o;
  char q = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (inBlock) {
      if (c == '*' && i + 1 < s.size() && s[i + 1] == '/') {
        inBlock = false;
        ++i;
      }
      continue;
    }
    if (q) {
      o += c;
      if (c == '\\' && i + 1 < s.size()) o += s[++i];
      else if (c == q) q = 0;
      continue;
    }
    if (c == '"' || (c == '\'' && !(i > 0 && std::isalnum((unsigned char)s[i - 1])))) {
      q = c;
      o += c;
      continue;
    }
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') break;
    if (c == '\\' && i + 1 < s.size() && s[i + 1] == '\\') break;
    if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
      inBlock = true;
      ++i;
      continue;
    }
    o += c;
  }
  return o;
}

inline bool loadFile(const string& path, vector<SrcLine>& out, Diags& D, vector<string>& stack, vector<string>& used,
                     int useLine = 0, const string& useFile = "") {
  string canon = fs::weakly_canonical(path).string();
  if (std::find(stack.begin(), stack.end(), canon) != stack.end()) {
    D.err(useFile, useLine, "E-USE", "circular #use: " + path);
    return false;
  }
  std::ifstream in(path);
  if (!in) {
    D.err(useFile.empty() ? path : useFile, useLine, "E-USE", "file not found: " + path);
    return false;
  }
  stack.push_back(canon);
  if (std::find(used.begin(), used.end(), canon) == used.end()) used.push_back(canon);
  bool obh = endsWith(path, ".obh");
  string raw;
  int no = 0;
  bool inBlock = false;
  while (std::getline(in, raw)) {
    ++no;
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    string t = trim(stripComments(raw, inBlock));
    if (t.empty()) continue;
    std::smatch m;
    if (rx(t, R"(^#use\s*\(\s*([^)]+?)\s*\)\s*;?$)", m)) {
      fs::path p = fs::path(path).parent_path() / m[1].str();
      loadFile(p.string(), out, D, stack, used, no, path);
      continue;
    }
    out.push_back({path, no, t, obh});
  }
  if (inBlock) D.err(path, no, "L19", "unterminated /* comment");
  stack.pop_back();
  return true;
}

// ------------------------------------------------------------ klasifikasi
inline Stmt classify(const string& t) {
  Stmt s;
  s.text = t;
  std::smatch m;
  auto word = [&](const char* w) { return startsWord(t, w); };
  if (startsWith(t, "#")) {
    s.k = startsWith(t, "#include") ? K::Include : K::Raw;
    return s;
  }
  if (rx(t, R"(^int\s+main\s*:$)", m)) { s.k = K::MainOpen; return s; }
  if (rx(t, R"(^return\s+end\s*;?$)", m)) { s.k = K::MainClose; return s; }
  if (rx(t, R"(^end\s*;?$)", m)) { s.k = K::End; return s; }
  if (word("var") || word("const") || word("constexpr") || word("consterpx") || word("consteprx")) {
    if (rx(t, R"(^(?:(const|constexpr|consterpx|consteprx)\s+)?var\s+([A-Za-z_]\w*)\s*(?:=\s*(.+?))?\s*;?$)", m)) {
      s.k = K::Var;
      s.c = m[1].str();
      if (s.c == "consterpx" || s.c == "consteprx") s.c = "constexpr";
      s.a = m[2].str();
      s.b = m[3].matched ? trim(m[3].str()) : "";
      return s;
    }
    if (word("var")) { s.bad = "var syntax: var name = value"; return s; }
    return s;  // 'const int x = 1;' dll = C++ murni
  }
  if (word("own")) {
    if (rx(t, R"(^own\s+([A-Za-z_]\w*)\s*=\s*alloc\s*\(\s*(.+?)\s*,\s*(.+)\)\s*;?$)", m)) {
      s.k = K::Own; s.a = m[1].str(); s.b = trim(m[2].str()); s.c = trim(m[3].str());
      return s;
    }
    s.bad = "own syntax: own name = alloc(type, count)";
    return s;
  }
  if (word("set")) {
    if (rx(t, R"(^set\s*\(\s*([A-Za-z_]\w*)\s*==\s*(.+?)\s*\)\s*=\s*(\w+)\s*;?$)", m)) {
      s.k = K::Set; s.a = m[1].str(); s.b = trim(m[2].str()); s.c = m[3].str();
      return s;
    }
    s.bad = "set syntax: set(name == type) = true";
    return s;
  }
  if (word("func")) {
    if (rx(t, R"(^func\s*\(\s*(.*)\s*\)\s*(?:->\s*(.+?))?\s*:$)", m)) {
      string inner = trim(m[1].str());
      s.ret = m[2].matched ? trim(m[2].str()) : "";
      std::smatch n;
      if (rx(inner, R"(^([A-Za-z_]\w*)\s*(?:\((.*)\))?$)", n)) {
        s.k = K::FuncOpen;
        s.a = n[1].str();
        if (!n[2].matched) {
          s.implicitParam = true;
          s.params.push_back({"auto", s.a});
        } else {
          for (auto p : splitTop(n[2].str(), ',')) {
            if (p.empty() || p == "void") continue;
            bool own = false;
            if (startsWord(p, "own")) { own = true; p = trim(p.substr(3)); }
            size_t e = p.size();
            while (e > 0 && isIdChar(p[e - 1])) --e;
            string name = p.substr(e), type = trim(p.substr(0, e));
            if (name.empty() || (e == 0)) { type = "auto"; name = name.empty() ? "_p" : name; }
            if (type.empty()) type = "auto";
            s.params.push_back({type, name, own});
          }
        }
        return s;
      }
    }
    s.bad = "func syntax: func(name(type a, type b)) -> type:";
    return s;
  }
  if (word("elseif") || startsWith(t, "else if")) {
    if (rx(t, R"(^else\s*if\b\s*(.+):$)", m) || rx(t, R"(^elseif\b\s*(.+):$)", m)) {
      s.k = K::ElseIf; s.a = stripOuterParens(m[1].str());
      return s;
    }
    s.bad = "elseif syntax: elseif condition:";
    return s;
  }
  if (rx(t, R"(^else\s*:$)", m)) { s.k = K::Else; return s; }
  if (word("if") && endsWith(t, ":") && rx(t, R"(^if\b\s*(.+):$)", m)) { s.k = K::If; s.a = stripOuterParens(m[1].str()); return s; }
  if (word("while") && endsWith(t, ":") && rx(t, R"(^while\b\s*(.+):$)", m)) { s.k = K::While; s.a = stripOuterParens(m[1].str()); return s; }
  if (word("for") && endsWith(t, ":") && rx(t, R"(^for\b\s*(.+):$)", m)) { s.k = K::For; s.a = stripOuterParens(m[1].str()); return s; }
  if (word("when")) {
    if (rx(t, R"(^when\b\s*(.+):$)", m)) { s.k = K::When; s.a = stripOuterParens(m[1].str()); return s; }
    s.bad = "when syntax: when expression:";
    return s;
  }
  if (word("is") && endsWith(t, ":")) {
    if (rx(t, R"(^is\s+(.+):$)", m)) {
      s.k = K::Is;
      s.args = splitTop(m[1].str(), ',');
      return s;
    }
  }
  if (rx(t, R"(^loop\s*:$)", m)) { s.k = K::Loop; return s; }
  if (word("loop")) { s.bad = "loop syntax: loop:"; return s; }
  if (word("repeat")) {
    if (rx(t, R"(^repeat\s*\((.+)\)\s*:$)", m)) { s.k = K::Repeat; s.a = trim(m[1].str()); return s; }
    s.bad = "repeat syntax: repeat(n):";
    return s;
  }
  if (word("range")) {
    if (rx(t, R"(^range\s*\((.+)\)\s*:$)", m)) {
      auto a = splitTop(m[1].str(), ',');
      if ((a.size() == 3 || a.size() == 4) && !a[0].empty() && std::regex_match(a[0], R(R"(^[A-Za-z_]\w*$)"))) {
        s.k = K::Range; s.args = a;
        return s;
      }
    }
    s.bad = "range syntax: range(i, start, end[, step]):";
    return s;
  }
  if (rx(t, R"(^bench\s*:$)", m)) { s.k = K::Bench; return s; }
  if (rx(t, R"(^stop\s*;?$)", m)) { s.k = K::Stop; return s; }
  if (rx(t, R"(^next\s*;?$)", m)) { s.k = K::Next; return s; }
  if (rx(t, R"(^unreachable\s*;?$)", m)) { s.k = K::Unreach; return s; }
  if (word("check")) {
    if (rx(t, R"(^check\s*\((.+)\)\s*;?$)", m)) {
      s.args = splitTop(m[1].str(), ',');
      if (s.args.size() == 1 || s.args.size() == 2) { s.k = K::Check; return s; }
    }
    s.bad = "check syntax: check(condition[, \"message\"])";
    return s;
  }
  if (word("return")) {
    s.k = K::Return;
    s.a = trim(replaceAll(t.substr(6), ";", ""));
    if (!s.a.empty() && endsWith(t, ";")) s.a = trim(t.substr(6, t.size() - 7));
    return s;
  }
  if (rx(t, R"(^(printf|print|println|write)(/n)?\s*\((.*)\)\s*;?$)", m)) {
    string head = m[1].str() + (m[2].matched ? "/n" : "");
    size_t op = head.size();
    while (op < t.size() && t[op] != '(') ++op;
    auto tk = lex(t.substr(op));
    if (!tk.empty() && matchClose(tk, 0) != string::npos) {
      size_t close = matchClose(tk, 0);
      bool tailOk = true;
      for (size_t j = close + 1; j < tk.size(); ++j)
        if (!(tk[j].t == TT::Op && tk[j].s == ";")) tailOk = false;
      if (tailOk) {
        s.k = K::Print;
        s.a = m[1].str() == "println" ? "print" : m[1].str();
        s.b = (m[2].matched || m[1].str() == "println") ? "n" : "";
        string inner = t.substr(op + 1 + 0);
        inner = inner.substr(0, tk[close].b - 1);  // posisi ')' relatif op
        // pecah argumen: koma, atau dua operand berurutan (spasi)
        auto it = lex(inner);
        static const std::set<string> opw = {"and", "or", "not", "xor", "bitand", "bitor", "compl", "sizeof", "new", "delete",
                                             "and_eq", "or_eq", "xor_eq", "not_eq", "return", "typeid", "co_await"};
        auto endsOperand = [&](const Tok& x) {
          return x.t == TT::Num || x.t == TT::Str || x.t == TT::Chr || x.t == TT::Close || (x.t == TT::Id && !opw.count(x.s));
        };
        auto startsOperand = [&](const Tok& x) {
          return x.t == TT::Num || x.t == TT::Str || x.t == TT::Chr || (x.t == TT::Id && !opw.count(x.s));
        };
        string cur;
        int depth = 0;
        size_t last = 0;
        for (size_t j = 0; j < it.size(); ++j) {
          const Tok& x = it[j];
          if (x.t == TT::Open) ++depth;
          if (x.t == TT::Close) --depth;
          bool split = false;
          if (depth == 0 && x.t == TT::Op && x.s == ",") {
            s.args.push_back(trim(inner.substr(last, x.b - last)));
            last = x.e;
            continue;
          }
          if (depth == 0 && j > 0 && startsOperand(x) && endsOperand(it[j - 1])) split = true;
          if (split) {
            s.args.push_back(trim(inner.substr(last, x.b - last)));
            last = x.b;
          }
        }
        string tail = trim(inner.substr(last));
        if (!tail.empty() || !s.args.empty()) s.args.push_back(tail);
        for (auto& a : s.args)
          if (a.empty()) { s.bad = "empty argument in print"; }
        return s;
      }
    }
    s.bad = "invalid print syntax";
    return s;
  }
  s.k = K::Raw;
  return s;
}

// ------------------------------------------------------------ struktur blok
struct BlockRec {
  K k;
  int idx;
  bool hasElse = false;
  int prevCtx = 0;
};

inline void parseProgram(const vector<SrcLine>& lines, Program& P, Diags& D, bool needMain) {
  vector<BlockRec> stk;
  int ctx = 0;
  bool afterMainClose = false;
  for (auto& L : lines) {
    Stmt s = classify(L.text);
    s.line = L.no;
    s.file = L.file;
    s.obh = L.obh;
    s.ctx = ctx;
    auto E = [&](const char* code, const string& msg) { D.err(s.file, s.line, code, msg); };
    if (!s.bad.empty()) { E("E-SYNTAX", s.bad); continue; }
    if (afterMainClose && s.k != K::Include && s.k != K::FuncOpen && s.k != K::Var && s.k != K::Set) {
      if (!(s.k == K::Raw && !s.obh)) E("L19", "code after 'return end' (main is already closed)");
    }
    int idx = (int)P.st.size();
    s.depth = (int)stk.size();
    switch (s.k) {
      case K::MainOpen:
        if (ctx != 0) E("L19", "'int main:' is not allowed inside another block");
        else if (P.hasMain) E("L19", "main didefinisikan dua kali");
        else if (s.obh) E("E-OBH", "a .obh file may only contain functions (func) - no main");
        P.hasMain = true;
        ctx = 1;
        stk.push_back({K::MainOpen, idx});
        break;
      case K::MainClose:
        if (stk.empty() || stk.back().k != K::MainOpen) {
          E("L19", stk.empty() ? "'return end' without 'int main:'" : "'return end' before all blocks were closed with 'end'");
        } else {
          P.st[stk.back().idx].match = idx;
          s.match = stk.back().idx;
          stk.pop_back();
          ctx = 0;
          afterMainClose = true;
        }
        s.depth = (int)stk.size();
        break;
      case K::FuncOpen: {
        bool directInMain = ctx == 1 && !stk.empty() && stk.back().k == K::MainOpen;
        if (ctx != 0 && !directInMain) E("L19", "func is only allowed at top level or directly inside main (not inside another func/block)");
        stk.push_back({K::FuncOpen, idx, false, ctx});
        ctx = 2;
        break;
      }
      case K::End:
        if (stk.empty() || stk.back().k == K::MainOpen) {
          E("L19", "extra 'end' (no block to close)");
        } else {
          if (stk.back().k == K::FuncOpen) ctx = stk.back().prevCtx;
          P.st[stk.back().idx].match = idx;
          s.match = stk.back().idx;
          stk.pop_back();
        }
        s.depth = (int)stk.size();
        break;
      case K::ElseIf: case K::Else:
        if (stk.empty() || (stk.back().k != K::If && !(s.k == K::Else && stk.back().k == K::When))) {
          E("L20", string(s.k == K::Else ? "else" : "elseif") + " without a matching 'if'");
        } else {
          if (stk.back().hasElse) E("L20", "no arm is allowed after 'else' (else already used)");
          if (s.k == K::Else) stk.back().hasElse = true;
        }
        s.depth = stk.empty() ? 0 : (int)stk.size() - 1;
        break;
      case K::Is:
        if (stk.empty() || stk.back().k != K::When) E("L20", "'is' is only allowed inside 'when'");
        else if (stk.back().hasElse) E("L20", "'is' after 'else' in when");
        s.depth = stk.empty() ? 0 : (int)stk.size() - 1;
        break;
      case K::If: case K::While: case K::For: case K::When: case K::Loop: case K::Repeat: case K::Range: case K::Bench:
        if (ctx == 0) E("E-TOP", "control blocks are only allowed inside main or func");
        stk.push_back({s.k, idx});
        break;
      default:
        if (ctx == 0) {
          bool ok = s.k == K::Include || s.k == K::Set || (s.k == K::Var && (s.c == "const" || s.c == "constexpr"));
          if (s.k == K::Raw && !s.obh) ok = true;  // C++ murni di level atas (struct, using, ...)
          if (!ok) {
            if (s.obh) E("E-OBH", "file .obh hanya boleh berisi func, #include, #use, dan const");
            else if (s.k == K::Var) E("M27", "global variables must be const/constexpr (mutable globals are forbidden)");
            else E("E-TOP", "statement outside main/func: '" + s.text + "'");
          }
        }
        break;
    }
    if (s.k == K::Include) P.includes.push_back(s.text);
    P.st.push_back(std::move(s));
  }
  if (!stk.empty()) {
    auto& b = stk.back();
    D.err(P.st[b.idx].file, P.st[b.idx].line, "L19", "unclosed block (missing 'end' / 'return end')");
  }
  if (needMain && !P.hasMain)
    D.err(P.mainFile, 1, "L19", "program has no 'int main:' ... 'return end'");
}

// --------------------------------------------------------- pengikatan tipe set()
inline bool validTypeText(const string& t) {
  return std::regex_match(t, R(R"(^[A-Za-z_][\w:<>,\s\*&]*$)"));
}
// Setiap 'var' wajib punya set(nama == tipe) = true pada blok yang sama (setelah deklarasi).
inline void bindTypes(Program& P, Diags& D) {
  int n = (int)P.st.size();
  for (int i = 0; i < n; ++i) {
    Stmt& s = P.st[i];
    if (s.k != K::Var) continue;
    int level = 0;
    bool found = false;
    for (int j = i + 1; j < n; ++j) {
      Stmt& t = P.st[j];
      if (isOpener(t.k)) ++level;
      else if (t.k == K::End || t.k == K::MainClose) {
        if (level == 0) break;
        --level;
      } else if (level == 0 && isArm(t.k)) break;
      if (level == 0 && t.k == K::Var && t.a == s.a) break;  // deklarasi ulang: set berikutnya milik var itu
      if (level == 0 && t.k == K::Set && t.a == s.a) {
        if (found) {
          D.err(t.file, t.line, "L15", "duplicate set() for variable '" + s.a + "' in the same block");
          continue;
        }
        found = true;
        s.d = t.b;
        if (t.c != "true") D.err(t.file, t.line, "L14", "set(" + t.a + " == ...) must be '= true'");
        t.c = "bound";
      }
    }
    if (!found)
      D.err(s.file, s.line, "E-TYPE",
            "type '" + s.a + "' has no manual type declaration - write: set(" + s.a + " == int) = true");
  }
  for (auto& s : P.st) {
    if (s.k != K::Set) continue;
    if (s.c != "bound" && s.c != "true" && s.c != "false") continue;
    if (s.c == "false") { D.err(s.file, s.line, "L14", "set(" + s.a + " == ...) must be '= true'"); continue; }
    if (s.c == "true") {
      D.err(s.file, s.line, "L14", "set() for '" + s.a + "' has no earlier 'var " + s.a + "' in the same block");
      continue;
    }
    if (!validTypeText(s.b)) D.err(s.file, s.line, "L14", "invalid type in set(): " + s.b);
  }
  for (auto& s : P.st)
    if (s.k == K::Set && s.c != "bound" && s.c != "true" && s.c != "false")
      D.err(s.file, s.line, "L14", "set(" + s.a + " == ...) must be '= true'");
}

}  // namespace oqc
