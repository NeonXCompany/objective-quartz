// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : borrow checker (kepemilikan memori) + logic checker
#pragma once
#include "frontend.hpp"

namespace oqc {

enum class Own { None, Owned, Freed, Moved };

struct FuncSig {
  string name, file;
  int n = 0, line = 0;
  bool obh = false, used = false, retPtr = false;
};
struct VarI {
  string name, type, file;
  bool isConst = false, used = false, isParam = false, floatish = false, unsignedT = false, intT = false, strT = false;
  int line = 0;
  Own st = Own::None;
  int kind = 0;  // 1 new, 2 new[], 3 malloc, 4 Buf
  long long bufLen = -1;
};

inline bool typeHas(const string& t, const char* w) {
  for (auto& k : lex(t))
    if (k.t == TT::Id && k.s == w) return true;
  return false;
}

inline bool isHeap(int k) { return (k >= 1 && k <= 3) || k == 5; }

class Analyzer {
 public:
  Analyzer(Program& p, Diags& d) : P(p), D(d) {}
  void run() {
    collectFuncs();
    scopes.assign(1, {});
    for (int i = 0; i < (int)P.st.size(); ++i) {
      if (traceSink()) traceStmt(i);
      else onStmt(i);
    }
    for (auto& kv : funcs)
      if (!kv.second.used && !kv.second.obh)
        D.err(kv.second.file, kv.second.line, "L12", "func '" + kv.first + "' is never called (bloat)");
  }

 private:
  struct Sc {
    vector<int> ids;
  };
  struct Fr {
    K kind;
    int open = 0, scope = 0;
    vector<Own> snap;
    vector<vector<Own>> ends, breaks;
    bool div = false, hasDefault = false, armOpen = true, exits = false, infinite = false;
    int cnt = 0;
    vector<string> conds, vals;
  };
  Program& P;
  Diags& D;
  std::deque<VarI> pool;
  vector<Sc> scopes;
  vector<Fr> fr;
  std::map<string, FuncSig> funcs;
  std::unordered_map<string, long long> constVals;
  string curFunc;
  const Stmt* cs = nullptr;
  struct Saved {
    vector<Sc> scopes;
    vector<Fr> fr;
    string fn;
  };
  vector<Saved> saved;

  void E(const char* code, const string& msg) { D.err(cs->file, cs->line, code, msg); }
  void E(const Stmt& s, const char* code, const string& msg) { D.err(s.file, s.line, code, msg); }

  // --------------------------------------------------------------- util state
  vector<Own> snapshot() const {
    vector<Own> v;
    v.reserve(pool.size());
    for (auto& x : pool) v.push_back(x.st);
    return v;
  }
  void restore(const vector<Own>& v) {
    for (size_t i = 0; i < v.size() && i < pool.size(); ++i) pool[i].st = v[i];
  }
  int resolve(const string& n) const {
    for (int s = (int)scopes.size() - 1; s >= 0; --s)
      for (int j = (int)scopes[s].ids.size() - 1; j >= 0; --j)
        if (pool[scopes[s].ids[j]].name == n) return scopes[s].ids[j];
    return -1;
  }
  int declare(VarI v, bool shadowCheck = true) {
    if (!scopes.empty()) {
      for (int id : scopes.back().ids)
        if (pool[id].name == v.name) {
          E("L13", "variable '" + v.name + "' is already declared in this scope (line " + std::to_string(pool[id].line) + ")");
          break;
        }
      if (shadowCheck)
        for (size_t s = 1; s + 1 < scopes.size(); ++s)
          for (int id : scopes[s].ids)
            if (pool[id].name == v.name) {
              E("M19", "'" + v.name + "' hides a variable from an outer scope (line " + std::to_string(pool[id].line) + ")");
              s = scopes.size();
              break;
            }
    }
    v.line = cs->line;
    v.file = cs->file;
    classify(v);
    pool.push_back(v);
    int id = (int)pool.size() - 1;
    scopes.back().ids.push_back(id);
    return id;
  }
  static void classify(VarI& v) {
    const string& t = v.type;
    v.floatish = typeHas(t, "float") || typeHas(t, "double") || typeHas(t, "number") || typeHas(t, "f32") || typeHas(t, "f64");
    v.unsignedT = typeHas(t, "unsigned") || typeHas(t, "u8") || typeHas(t, "u16") || typeHas(t, "u32") || typeHas(t, "u64") ||
                  typeHas(t, "size_t") || typeHas(t, "uint8_t") || typeHas(t, "uint16_t") || typeHas(t, "uint32_t") ||
                  typeHas(t, "uint64_t");
    v.intT = !v.floatish && (typeHas(t, "int") || typeHas(t, "i8") || typeHas(t, "i16") || typeHas(t, "i32") || typeHas(t, "i64") ||
                             typeHas(t, "long") || typeHas(t, "short") || v.unsignedT || typeHas(t, "int8_t") ||
                             typeHas(t, "int16_t") || typeHas(t, "int32_t") || typeHas(t, "int64_t"));
    v.strT = typeHas(t, "strings") || typeHas(t, "string");
  }
  void openScope() { scopes.push_back({}); }
  void closeScope(bool leakCheck) {
    Sc sc = scopes.back();
    for (int id : sc.ids) {
      VarI& v = pool[id];
      if (leakCheck && v.st == Own::Owned && isHeap(v.kind))
        D.err(v.file, v.line, "M02",
              "leak: '" + v.name + "' is allocated here but never released (delete/free/move) before leaving scope");
      if (!v.used && !v.isParam && !v.name.empty() && v.name[0] != '_')
        D.err(v.file, v.line, "M18", "variable '" + v.name + "' is never used (bloat)");
    }
    scopes.pop_back();
  }
  void openFrame(K k, int idx) {
    Fr f;
    f.kind = k;
    f.open = idx;
    f.snap = snapshot();
    f.armOpen = (k != K::When);
    fr.push_back(std::move(f));
  }
  void leakCheck(const Stmt& s, int fromScope, int exceptId, const char* code, const char* what) {
    for (size_t sc = fromScope; sc < scopes.size(); ++sc)
      for (int id : scopes[sc].ids) {
        VarI& v = pool[id];
        if (id != exceptId && v.st == Own::Owned && isHeap(v.kind))
          E(s, code,
            string("leak: '") + v.name + "' (allocated at line " + std::to_string(v.line) + ") is still alive at " + what);
      }
  }
  void markExit() {
    for (auto& f : fr)
      if (isLoopK(f.kind)) f.exits = true;
  }
  static string normCond(const string& s) { return stripSpaces(s); }

  // ---------------------------------------------------------------- fungsi
  void collectFuncs() {
    for (auto& s : P.st)
      if (s.k == K::FuncOpen) {
        auto it = funcs.find(s.a);
        if (it != funcs.end()) {
          D.err(s.file, s.line, "L11", "func '" + s.a + "' is already defined at " + it->second.file + ":" + std::to_string(it->second.line));
          continue;
        }
        funcs[s.a] = {s.a, s.file, (int)s.params.size(), s.line, s.obh, false, endsWith(trim(s.ret), "*")};
      }
  }

  // ------------------------------------------------------- pemeriksaan ekspresi
  void touch(const vector<Tok>& tk, const string& skipName = "") {
    bool skipped = false;
    for (size_t i = 0; i < tk.size(); ++i) {
      if (tk[i].t != TT::Id) continue;
      if (i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->" || tk[i - 1].s == "::")) continue;
      const string& n = tk[i].s;
      int id = resolve(n);
      if (id < 0) {
        auto f = funcs.find(n);
        if (f != funcs.end() && n != curFunc) f->second.used = true;
        continue;
      }
      VarI& v = pool[id];
      if (!skipped && n == skipName) {
        skipped = true;
        continue;
      }
      if (v.st == Own::Freed) E("M04", "'" + n + "' used after delete/free (use-after-free)");
      else if (v.st == Own::Moved) E("M13", "'" + n + "' used after being moved");
      v.used = true;
    }
  }
  static bool isFloatLit(const string& s) {
    if (s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) return false;
    return s.find_first_of(".eE") != string::npos;
  }
  bool floatOperand(const vector<Tok>& tk, long i) {
    if (i < 0 || i >= (long)tk.size()) return false;
    const Tok& t = tk[i];
    if (t.t == TT::Num) return isFloatLit(t.s);
    if (t.t == TT::Id) {
      if (i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->" || tk[i - 1].s == "::")) return false;
      if (i + 1 < (long)tk.size() && (tk[i + 1].s == "(" || tk[i + 1].s == "[" || tk[i + 1].s == ".")) return false;
      int id = resolve(t.s);
      return id >= 0 && pool[id].floatish;
    }
    return false;
  }
  bool isCmp(const Tok& t) const {
    return t.t == TT::Op && (t.s == "==" || t.s == "!=" || t.s == "<" || t.s == ">" || t.s == "<=" || t.s == ">=");
  }
  void callChecks(const vector<Tok>& tk) {
    for (size_t i = 0; i + 1 < tk.size(); ++i) {
      if (tk[i].t != TT::Id || tk[i + 1].t != TT::Open || tk[i + 1].s != "(") continue;
      if (i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->" || tk[i - 1].s == "::")) continue;
      auto f = funcs.find(tk[i].s);
      if (f == funcs.end() || resolve(tk[i].s) >= 0) continue;
      size_t c = matchClose(tk, i + 1);
      if (c == string::npos) continue;
      int n = 0, depth = 0;
      bool any = false;
      for (size_t j = i + 2; j < c; ++j) {
        any = true;
        if (tk[j].t == TT::Open) ++depth;
        else if (tk[j].t == TT::Close) --depth;
        else if (depth == 0 && tk[j].t == TT::Op && tk[j].s == ",") ++n;
      }
      n = any ? n + 1 : 0;
      if (n != f->second.n)
        E("L10", "func '" + f->first + "' needs " + std::to_string(f->second.n) + " arguments, called with " + std::to_string(n));
    }
  }

  // cond: true bila ekspresi adalah kondisi (if/while/elseif/check)
  void exprChecks(const string& expr, bool cond, K kind, const string& skipName = "") {
    string e = trim(expr);
    if (e.empty()) return;
    auto tk = lex(e);
    touch(tk, skipName);
    callChecks(tk);
    for (size_t i = 0; i + 3 < tk.size(); ++i)
      if (tk[i].t == TT::Id && tk[i].s == "move" && tk[i + 1].t == TT::Open && tk[i + 1].s == "(" && tk[i + 2].t == TT::Id && tk[i + 3].t == TT::Close) {
        int id = resolve(tk[i + 2].s);
        if (id >= 0 && pool[id].st == Own::Owned && isHeap(pool[id].kind)) pool[id].st = Own::Moved;
      }
    bool streamCtx = false;
    for (auto& t : tk)
      if (t.t == TT::Id && (t.s == "cout" || t.s == "cin" || t.s == "cerr" || t.s == "clog" || t.s == "ostream" ||
                            t.s == "istream" || t.s == "stringstream" || t.s == "ostringstream" || t.s == "ofstream" ||
                            t.s == "ifstream"))
        streamCtx = true;
    // L01 pembagian nol
    for (size_t i = 0; i + 1 < tk.size(); ++i) {
      if (tk[i].t == TT::Op && (tk[i].s == "/" || tk[i].s == "%" || tk[i].s == "/=" || tk[i].s == "%=")) {
        bool zero = false;
        if (tk[i + 1].t == TT::Num) {
          auto v = parseNumLit(tk[i + 1].s);
          zero = v && v->num() == 0.0;
        } else if (tk[i + 1].t == TT::Open && tk[i + 1].s == "(") {
          size_t c = matchClose(tk, i + 1);
          if (c != string::npos) {
            auto v = evalConst(e.substr(tk[i + 1].b + 1, tk[c].b - tk[i + 1].b - 1));
            zero = v && v->num() == 0.0;
          }
        }
        if (zero) E("L01", "constant division/modulo by zero");
      }
    }
    for (size_t i = 0; i < tk.size(); ++i) {
      const Tok& t = tk[i];
      if (t.t != TT::Op) continue;
      // L05 == / != pada pecahan
      if (t.s == "==" || t.s == "!=") {
        long r = (long)i + 1;
        if (r < (long)tk.size() && tk[r].t == TT::Op && tk[r].s == "-") ++r;
        if (floatOperand(tk, (long)i - 1) || floatOperand(tk, r))
          E("L05", "comparison '" + t.s + "' on floating-point numbers is unreliable - use oq::near(a, b)");
      }
      // L04 operand sama
      static const std::set<string> same = {"==", "!=", "<", ">", "<=", ">=", "-", "/", "^", "%"};
      if (same.count(t.s) && i > 0 && i + 1 < tk.size() && tk[i - 1].t == TT::Id && tk[i + 1].t == TT::Id &&
          tk[i - 1].s == tk[i + 1].s && tk[i - 1].s != "true" && tk[i - 1].s != "false") {
        bool memberL = i > 1 && tk[i - 2].t == TT::Op && (tk[i - 2].s == "." || tk[i - 2].s == "->" || tk[i - 2].s == "::");
        bool callR = i + 2 < tk.size() && (tk[i + 2].s == "(" || tk[i + 2].s == "[" || tk[i + 2].s == "." || tk[i + 2].s == "->" ||
                                           tk[i + 2].s == "::" || tk[i + 2].s == "++" || tk[i + 2].s == "--");
        if (!memberL && !callR) E("L04", "same operand on both sides of '" + t.s + "' (" + tk[i - 1].s + " " + t.s + " " + tk[i + 1].s + ")");
      }
      // L09 shift
      if ((t.s == "<<" || t.s == ">>") && !streamCtx && i + 1 < tk.size() && i > 0 && tk[i - 1].t != TT::Str) {
        long long cnt = -1;
        size_t k = i + 1;
        bool neg = false;
        if (tk[k].t == TT::Op && tk[k].s == "-" && k + 1 < tk.size()) { neg = true; ++k; }
        if (tk[k].t == TT::Num) {
          auto v = parseNumLit(tk[k].s);
          if (v && !v->d) cnt = neg ? -v->i : v->i;
        }
        if (cnt >= 0 || neg) {
          long long lim = 64;
          if (tk[i - 1].t == TT::Id) {
            int id = resolve(tk[i - 1].s);
            if (id >= 0 && pool[id].intT && (typeHas(pool[id].type, "int") || typeHas(pool[id].type, "i32") || typeHas(pool[id].type, "u32") || typeHas(pool[id].type, "unsigned")) && !typeHas(pool[id].type, "long")) lim = 32;
          }
          if (neg || cnt >= lim) E("L09", "shift " + t.s + " sebesar " + std::to_string(neg ? -cnt : cnt) + " is outside the bit width (" + std::to_string(lim) + ")");
        }
      }
      // L28 unsigned
      if ((t.s == "<" || t.s == ">=") && i > 0 && i + 1 < tk.size() && tk[i - 1].t == TT::Id && tk[i + 1].t == TT::Num) {
        auto v = parseNumLit(tk[i + 1].s);
        int id = resolve(tk[i - 1].s);
        if (v && !v->d && v->i == 0 && id >= 0 && pool[id].unsignedT)
          E("L28", "'" + tk[i - 1].s + "' is unsigned: comparison '" + t.s + " 0' " + (t.s == "<" ? "selalu false" : "selalu true"));
      }
    }
    // M15 indeks literal buffer
    for (size_t i = 0; i + 3 < tk.size(); ++i)
      if (tk[i].t == TT::Id && tk[i + 1].t == TT::Open && tk[i + 1].s == "[" && tk[i + 2].t == TT::Num && tk[i + 3].t == TT::Close) {
        int id = resolve(tk[i].s);
        auto v = parseNumLit(tk[i + 2].s);
        if (id >= 0 && pool[id].kind == 4 && pool[id].bufLen >= 0 && v && !v->d && v->i >= pool[id].bufLen)
          E("M15", "index " + std::to_string(v->i) + " is outside the bounds of buffer '" + tk[i].s + "' (length " + std::to_string(pool[id].bufLen) + ")");
      }
    // L22 perbandingan berantai, L24, L25 (bukan untuk C++ mentah yang mengandung template)
    if (kind != K::Raw) {
      struct G { int rel = 0, eqc = 0; };
      vector<G> g(1);
      // kurung sudut template (static_cast<T>(x), std::vector<int>{...}) bukan operator perbandingan
      std::set<size_t> angle;
      for (size_t i = 1; i < tk.size(); ++i)
        if (tk[i].t == TT::Op && tk[i].s == "<" && tk[i - 1].t == TT::Id) {
          int depth = 0;
          for (size_t j = i; j < tk.size(); ++j) {
            const Tok& u = tk[j];
            if (u.t == TT::Op && u.s == "<") ++depth;
            else if (u.t == TT::Op && u.s == ">") {
              if (--depth == 0) {
                if (j + 1 < tk.size() && (tk[j + 1].s == "(" || tk[j + 1].s == "{" || tk[j + 1].s == "::")) { angle.insert(i); angle.insert(j); }
                break;
              }
            } else if (!(u.t == TT::Id || u.t == TT::Num || (u.t == TT::Op && (u.s == "::" || u.s == "," || u.s == "*" || u.s == "&")))) break;
          }
        }
      for (size_t i = 0; i < tk.size(); ++i) {
        if (angle.count(i)) continue;
        const Tok& t = tk[i];
        if (t.t == TT::Open) g.push_back({});
        else if (t.t == TT::Close) { if (g.size() > 1) g.pop_back(); }
        else if (t.t == TT::Id && (t.s == "and" || t.s == "or")) g.back() = {};
        else if (t.t == TT::Op) {
          if (t.s == "&&" || t.s == "||" || t.s == "," || t.s == "?" || t.s == ":") g.back() = {};
          else if (t.s == "<" || t.s == ">" || t.s == "<=" || t.s == ">=") {
            if (++g.back().rel >= 2) { E("L22", "chained comparison (a < b < c) is mathematically wrong - split it with 'and'"); g.back().rel = 0; }
          } else if (t.s == "==" || t.s == "!=") {
            if (++g.back().eqc >= 2) { E("L22", "chained comparison (a == b == c) is mathematically wrong"); g.back().eqc = 0; }
          }
        }
      }
      for (size_t i = 0; i + 2 < tk.size(); ++i)
        if (tk[i].t == TT::Op && tk[i].s == "!" && (tk[i + 1].t == TT::Id || tk[i + 1].t == TT::Num) && isCmp(tk[i + 2]) &&
            !(i + 2 < tk.size() && (tk[i + 2].s == "(" || tk[i + 2].s == "[")))
          E("L24", "'!" + tk[i + 1].s + " " + tk[i + 2].s + " ...' is read as (!" + tk[i + 1].s + ") " + tk[i + 2].s + " b - use !(a " + tk[i + 2].s + " b)");
      for (size_t i = 1; i + 1 < tk.size(); ++i)
        if (tk[i].t == TT::Op && (tk[i].s == "&" || tk[i].s == "|") &&
            (tk[i - 1].t == TT::Id || tk[i - 1].t == TT::Num || tk[i - 1].t == TT::Close)) {
          int d = 0;
          bool cmp = false;
          for (long j = (long)i - 1; j >= 0; --j) {
            if (tk[j].t == TT::Close) ++d;
            else if (tk[j].t == TT::Open) { if (d == 0) break; --d; }
            else if (d == 0 && tk[j].t == TT::Op && (tk[j].s == "&&" || tk[j].s == "||" || tk[j].s == "," || tk[j].s == "?" || tk[j].s == "=")) break;
            else if (d == 0 && tk[j].t == TT::Id && (tk[j].s == "and" || tk[j].s == "or")) break;
            else if (d == 0 && isCmp(tk[j])) cmp = true;
          }
          d = 0;
          for (size_t j = i + 1; j < tk.size(); ++j) {
            if (tk[j].t == TT::Open) ++d;
            else if (tk[j].t == TT::Close) { if (d == 0) break; --d; }
            else if (d == 0 && tk[j].t == TT::Op && (tk[j].s == "&&" || tk[j].s == "||" || tk[j].s == "," || tk[j].s == "?")) break;
            else if (d == 0 && tk[j].t == TT::Id && (tk[j].s == "and" || tk[j].s == "or")) break;
            else if (d == 0 && isCmp(tk[j])) cmp = true;
          }
          if (cmp) E("L25", string("'") + tk[i].s + "' used between comparisons - wrong precedence; use " + (tk[i].s == "&" ? "&&" : "||"));
        }
    }
    if (cond) {
      for (auto& t : tk)
        if (t.t == TT::Op && t.s == "=") { E("L02", "assignment '=' inside a condition - did you mean '=='?"); break; }
      auto v = evalConst(e);
      if (v) {
        bool alwaysLoop = (kind == K::While && v->truth());
        if (!alwaysLoop)
          E("L03", string("constant condition (always ") + (v->truth() ? "true" : "false") + "): " + e);
      }
    }
  }

  // ----------------------------------------------------------------- tipe vs literal
  void typeCheckInit(const string& type, const string& init) {
    auto tk = lex(init);
    VarI tv;
    tv.type = type;
    classify(tv);
    bool boolT = typeHas(type, "bool");
    bool autoT = typeHas(type, "auto") || typeHas(type, "array");
    if (tk.size() == 1 && (tk[0].t == TT::Str)) {
      if (!tv.strT && !autoT && !typeHas(type, "char") && !typeHas(type, "string_view"))
        E("L17", "type '" + type + "' does not match the string value " + tk[0].s);
    } else if (tv.strT && tk.size() >= 1 && (tk[0].t == TT::Num || (tk[0].t == TT::Op && tk[0].s == "-" && tk.size() == 2 && tk[1].t == TT::Num)) && tk.size() <= 2) {
      E("L17", "type strings does not match the numeric value " + init);
    }
    if (tv.floatish && tk.size() == 1 && tk[0].t == TT::Str) E("L17", "floating-point type does not match a string");
    std::optional<CV> v;
    if (tk.size() == 1 && tk[0].t == TT::Num) v = parseNumLit(tk[0].s);
    else if (tk.size() == 2 && tk[0].t == TT::Op && tk[0].s == "-" && tk[1].t == TT::Num) {
      v = parseNumLit(tk[1].s);
      if (v) { if (v->d) v->f = -v->f; else v->i = -v->i; }
    } else v = evalConst(init);
    if (v && tk.size() <= 2 && !boolT) {
      if (tv.intT && v->d) E("L17", "integer type '" + type + "' was given a floating-point value " + init + " (presisi hilang)");
      if (tv.intT && !v->d) {
        long long lo = LLONG_MIN, hi = LLONG_MAX;
        bool un = tv.unsignedT;
        if (typeHas(type, "i8") || typeHas(type, "int8_t")) { lo = -128; hi = 127; }
        else if (typeHas(type, "u8") || typeHas(type, "uint8_t")) { lo = 0; hi = 255; }
        else if (typeHas(type, "i16") || typeHas(type, "int16_t") || typeHas(type, "short")) { lo = -32768; hi = 32767; }
        else if (typeHas(type, "u16") || typeHas(type, "uint16_t")) { lo = 0; hi = 65535; }
        else if (typeHas(type, "u32") || typeHas(type, "uint32_t") || (typeHas(type, "unsigned") && !typeHas(type, "long"))) { lo = 0; hi = 4294967295LL; }
        else if (typeHas(type, "i32") || typeHas(type, "int32_t") || (typeHas(type, "int") && !typeHas(type, "long") && !typeHas(type, "i64"))) { lo = INT_MIN; hi = INT_MAX; }
        else if (un) lo = 0;
        if (v->i < lo || v->i > hi) E("L08", "value " + init + " is outside the range of type '" + type + "' [" + std::to_string(lo) + ", " + std::to_string(hi) + "]");
      }
    } else if (!v && tk.size() == 1 && tk[0].t == TT::Num && tv.intT) {
      // literal besar (di luar long long) atau berakhiran: periksa kasar
      if (isFloatLit(tk[0].s)) E("L17", "integer type '" + type + "' was given a floating-point value " + init);
    }
    if (tv.floatish)
      for (size_t i = 0; i + 2 < tk.size() || (i + 2 == tk.size() - 0 && false); ++i)
        if (tk[i].t == TT::Num && tk[i + 1].t == TT::Op && tk[i + 1].s == "/" && tk[i + 2].t == TT::Num && !isFloatLit(tk[i].s) &&
            !isFloatLit(tk[i + 2].s)) {
          auto a = parseNumLit(tk[i].s), b = parseNumLit(tk[i + 2].s);
          if (a && b && b->i != 0 && a->i % b->i != 0)
            E("L26", "pembagian integer " + tk[i].s + "/" + tk[i + 2].s + " is truncated before becoming floating point - write " + tk[i].s + ".0/" + tk[i + 2].s);
        }
  }

  // --------------------------------------------------------- pernyataan C++ mentah
  void doDelete(VarI& v, bool arrayForm, const char* what) {
    if (v.kind == 4) { E("M26", "'" + v.name + "' is an own buffer (released automatically) - do not " + what); return; }
    if (v.st == Own::Freed) E("M03", "double " + string(what) + ": '" + v.name + "' was already released");
    else if (v.st == Own::Moved) E("M05", string(what) + " on '" + v.name + "' which was already moved (no longer the owner)");
    else if (v.st == Own::None) E("M05", string(what) + " on '" + v.name + "' which is not an owner (not allocated here)");
    else {
      bool del = string(what) == "delete";
      if (v.kind == 5) {}
      else if (del && v.kind == 3) E("M12", "'" + v.name + "' was allocated with malloc - release it with free()");
      else if (!del && (v.kind == 1 || v.kind == 2)) E("M12", "'" + v.name + "' was allocated with new - release it with delete");
      else if (del && v.kind == 1 && arrayForm) E("M11", "'" + v.name + "' was allocated with new - use delete, not delete[]");
      else if (del && v.kind == 2 && !arrayForm) E("M11", "'" + v.name + "' was allocated with new[] - use delete[]");
      v.st = Own::Freed;
    }
    v.used = true;
  }
  int allocKindX(const string& rhs) const {
    int k = allocKind(rhs);
    if (k) return k;
    std::smatch m;
    string r = trim(rhs);
    if (rx(r, R"(^([A-Za-z_]\w*)\s*\(.*\)$)", m)) {
      auto f = funcs.find(m[1].str());
      if (f != funcs.end() && f->second.retPtr && resolve(m[1].str()) < 0) return 5;
    }
    return 0;
  }
  static int allocKind(const string& rhs) {
    string r = trim(rhs);
    std::smatch m;
    if (startsWord(r, "new")) return std::regex_search(r, R(R"(^new\s+[^(;]*\[)")) ? 2 : 1;
    if (std::regex_search(r, R(R"(^(?:\([^)]*\)\s*)?(?:std::)?(?:malloc|calloc)\s*\()"))) return 3;
    return 0;
  }
  static bool isReallocOf(const string& rhs, const string& name) {
    std::smatch m;
    string r = trim(rhs);
    if (std::regex_search(r, m, R(R"(^(?:\([^)]*\)\s*)?(?:std::)?realloc\s*\(\s*([A-Za-z_]\w*)\s*,)"))) return m[1].str() == name;
    return false;
  }
  static bool plainId(const string& s) { return std::regex_match(s, R(R"(^[A-Za-z_]\w*$)")); }
  static bool isMove(const string& r, string& src) {
    std::smatch m;
    if (rx(trim(r), R"(^(?:std::)?move\s*\(\s*([A-Za-z_]\w*)\s*\)$)", m)) { src = m[1].str(); return true; }
    return false;
  }

  void rawChecks(const Stmt& s) {
    string t = s.text;
    while (!t.empty() && (t.back() == ';' || std::isspace((unsigned char)t.back()))) t.pop_back();
    if (t.empty() || t == "{" || t == "}" || t[0] == '}' || startsWith(t, "case ") || startsWith(t, "default")) {
      if (!t.empty() && t[0] == '}') touchLine(t);
      return;
    }
    auto tk = lex(t);
    // fungsi / konstruksi terlarang
    for (size_t i = 0; i < tk.size(); ++i) {
      if (tk[i].t != TT::Id) continue;
      const string& n = tk[i].s;
      bool call = i + 1 < tk.size() && tk[i + 1].t == TT::Open && tk[i + 1].s == "(";
      bool member = i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->");
      if (member) continue;
      if (n == "std" && i + 2 < tk.size() && isOp(tk, i + 1, "::") && tk[i + 2].t == TT::Id &&
          (tk[i + 2].s == "list" || tk[i + 2].s == "function" || tk[i + 2].s == "shared_ptr" || tk[i + 2].s == "make_shared"))
        D.warn(s.file, s.line, "S13", "std::" + tk[i + 2].s + " is slow (extra allocation/indirection) - consider array / templates / own");
      if (n == "goto") E("M23", "goto is forbidden (it skips memory cleanup)");
      else if ((n == "setjmp" || n == "longjmp") && call) E("M23", n + "() is forbidden (it skips memory cleanup)");
      else if (n == "reinterpret_cast") E("M24", "reinterpret_cast is forbidden (unsafe aliasing)");
      else if (call && (n == "gets" || n == "strcpy" || n == "strcat" || n == "sprintf" || n == "vsprintf" || n == "alloca"))
        E("M22", n + "() is unsafe (overflow/stack) - use snprintf / std::string / alloc()");
      else if (call && (n == "scanf" || n == "sscanf" || n == "fscanf"))
        for (auto& x : tk)
          if (x.t == TT::Str && std::regex_search(x.s, R(R"(%s)"))) { E("M29", n + " with %s and no width causes a buffer overflow"); break; }
    }
    std::smatch m;
    // delete / free
    if (rx(t, R"(^delete\s*(\[\s*\])?\s*(.+)$)", m)) {
      string target = trim(m[2].str());
      bool arr = m[1].matched;
      if (!plainId(target)) { E("M05", "delete is only allowed on plain owner variables, not '" + target + "'"); touchLine(target); return; }
      int id = resolve(target);
      if (id < 0) E("M05", "delete on '" + target + "' which is not known as an owner (not allocated with var ... = new)");
      else doDelete(pool[id], arr, "delete");
      return;
    }
    if (rx(t, R"(^(?:std::)?free\s*\(\s*(.+?)\s*\)$)", m)) {
      string target = trim(m[1].str());
      if (!plainId(target)) { E("M05", "free() is only allowed on plain owner variables"); touchLine(target); return; }
      int id = resolve(target);
      if (id < 0) E("M05", "free() on '" + target + "' which is not known as an owner");
      else doDelete(pool[id], false, "free");
      return;
    }
    // exit / abort
    if (rx(t, R"(^(?:std::)?(exit|_Exit|quick_exit|abort|_exit)\s*\(.*\)$)", m)) {
      touchLine(t);
      leakCheck(s, 1, -1, "M07", "exit()/abort()");
      markExit();
      fr.back().div = true;
      return;
    }
    // assignment / inc / dec
    string lhs, op, rhs;
    bool haveAssign = false;
    if (tk.size() >= 2 && tk[0].t == TT::Id && tk[1].t == TT::Op) {
      static const std::set<string> aops = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "++", "--"};
      if (aops.count(tk[1].s)) {
        lhs = tk[0].s;
        op = tk[1].s;
        rhs = trim(t.substr(tk[1].e));
        haveAssign = true;
      }
    } else if (tk.size() >= 2 && tk[0].t == TT::Op && (tk[0].s == "++" || tk[0].s == "--") && tk[1].t == TT::Id) {
      lhs = tk[1].s;
      op = tk[0].s;
      haveAssign = true;
    }
    if (haveAssign) {
      int id = resolve(lhs);
      if (id >= 0) {
        VarI& v = pool[id];
        if (v.isConst) E("L16", "'" + lhs + "' is const - it cannot be changed");
        if (op != "=") {
          if (v.st == Own::Owned && (op == "++" || op == "--" || op == "+=" || op == "-="))
            E("M30", "pointer arithmetic on owner '" + lhs + "' loses the original address (delete becomes wrong)");
          touchLine(t);
          return;
        }
        // op "="
        if (plainId(rhs) && rhs == lhs) E("L32", "assignment ke diri sendiri: " + lhs + " = " + lhs);
        int kind = allocKindX(rhs);
        string src;
        if (kind) {
          touchLineSkip(rhs, "");
          callChecks(lex(rhs));
          if (v.st == Own::Owned) E("M06", "'" + lhs + "' still holds an allocation (line " + std::to_string(v.line) + ") and is then overwritten - leak");
          v.st = Own::Owned;
          v.kind = kind;
          v.used = true;
          return;
        }
        if (isReallocOf(rhs, lhs)) {
          E("M25", "'" + lhs + " = realloc(" + lhs + ", ...)' leaks the old block on failure - use a temporary pointer");
          return;
        }
        if (isMove(rhs, src)) {
          int sid = resolve(src);
          if (sid < 0 || pool[sid].st != Own::Owned) {
            E("M14", "move from '" + src + "' which is not an active owner");
          } else {
            if (v.st == Own::Owned) E("M06", "'" + lhs + "' still holds an allocation and is then overwritten by move() - leak");
            v.st = Own::Owned;
            v.kind = pool[sid].kind;
            pool[sid].st = Own::Moved;
            pool[sid].used = true;
            v.used = true;
          }
          return;
        }
        if (rhs == "nullptr" || rhs == "NULL" || rhs == "0") {
          if (v.st == Own::Owned) E("M06", "'" + lhs + "' still holds an allocation (line " + std::to_string(v.line) + ") and is then set to null - leak");
          v.st = Own::None;
          v.used = true;
          return;
        }
        if (plainId(rhs)) {
          int sid = resolve(rhs);
          if (sid >= 0 && pool[sid].st == Own::Owned && isHeap(pool[sid].kind)) {
            E("M14", "copying owning pointer '" + rhs + "' ke '" + lhs + "' (two owners means double free) - use move(" + rhs + ")");
            return;
          }
        }
        exprChecks(rhs, false, K::Raw);
        if (v.st == Own::Owned) E("M06", "'" + lhs + "' holds an allocation (line " + std::to_string(v.line) + ") and is then overwritten - leak");
        if (v.st != Own::Moved || true) v.st = Own::None;
        v.used = true;
        return;
      }
      if (op != "=" ) { touchLine(t); return; }
    }
    // deklarasi array C++ mentah: M20 / M21 / M31
    static const std::set<string> kw = {"return", "delete", "else", "case", "new", "goto", "throw", "using", "typedef"};
    if (rx(t, R"(^((?:static\s+|const\s+|constexpr\s+)*[A-Za-z_][\w:<>]*(?:\s*\*)*)\s+([A-Za-z_]\w*)\s*\[\s*([^\]]+?)\s*\]\s*(?:=.*)?$)", m) &&
        !kw.count(trim(m[1].str()))) {
      string typ = m[1].str(), sz = m[3].str();
      std::optional<CV> n = evalConst(sz);
      if (!n && plainId(sz) && constVals.count(sz)) { CV c; c.i = constVals[sz]; n = c; }
      if (!n) {
        if (!startsWith(trim(typ), "static") ) E("M21", "variable-length array '" + m[2].str() + "[" + sz + "]' on the stack (VLA) - use own " + m[2].str() + " = alloc(type, " + sz + ")");
      } else if (!n->d) {
        long long el = 8;
        if (typeHas(typ, "char") || typeHas(typ, "i8") || typeHas(typ, "u8") || typeHas(typ, "bool") || typeHas(typ, "int8_t") || typeHas(typ, "uint8_t")) el = 1;
        else if (typeHas(typ, "short") || typeHas(typ, "i16") || typeHas(typ, "u16")) el = 2;
        else if (typeHas(typ, "int") || typeHas(typ, "float") || typeHas(typ, "i32") || typeHas(typ, "u32") || typeHas(typ, "unsigned")) el = 4;
        if (n->i * el > (1LL << 20) && !startsWord(trim(typ), "static"))
          E("M20", "stack array of " + std::to_string(n->i * el) + " bytes (> 1 MiB) risks stack overflow - use alloc()");
        if (n->i <= 0) E("M28", "array size <= 0");
      }
    }
    // new yang tidak terlacak
    bool smart = std::regex_search(t, R(R"(unique_ptr|shared_ptr|make_unique|make_shared|\.reset\s*\(|::operator\s+new|placement)"));
    bool hasNew = false;
    for (size_t i = 0; i < tk.size(); ++i)
      if (tk[i].t == TT::Id && tk[i].s == "new" && !(i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->"))) hasNew = true;
    if (hasNew && !smart) {
      if (std::regex_search(t, R(R"(^[A-Za-z_][\w:<>\s\*&]*\s*[\*]\s*[A-Za-z_]\w*\s*=\s*new\b)")))
        E("M31", "new in a raw C++ declaration is not tracked - write: var name = new ...  (+ set(name == type*) = true)");
      else E("M01", "new must be bound directly to a variable (var p = new T / p = new T); do not use it as an argument/expression");
    }
    // L33 perbandingan sebagai pernyataan
    {
      int d = 0;
      bool eqTop = false, other = false;
      for (auto& x : tk) {
        if (x.t == TT::Open) ++d;
        else if (x.t == TT::Close) --d;
        else if (d == 0 && x.t == TT::Op) {
          if (x.s == "==" || x.s == "!=") eqTop = true;
          else if (x.s != "." && x.s != "->" && x.s != "::" && x.s != "!") other = true;
        }
      }
      if (eqTop && !other && !tk.empty() && !(tk[0].t == TT::Id && (tk[0].s == "return" || tk[0].s == "co_return")))
        E("L33", "comparison used as a statement (no effect): " + t);
    }
    exprChecks(t, false, K::Raw);
  }
  void touchLine(const string& t) { touch(lex(t)); }
  void touchLineSkip(const string& t, const string& skip) { touch(lex(t), skip); }

  // ------------------------------------------------------------- level atas
  void top(Stmt& s) {
    cs = &s;
    if (s.k == K::Var) {
      VarI v;
      v.name = s.a;
      v.type = s.d;
      v.isConst = true;
      v.used = true;
      auto c = evalConst(s.b);
      if (c && !c->d) constVals[s.a] = c->i;
      if (s.b.empty()) E("M17", "variable '" + s.a + "' has no initial value");
      else typeCheckInit(s.d, s.b);
      declare(v, false);
    }
  }

  // ------------------------------------------------------------------ arm
  void finishArm(Fr& f, const Stmt& at) {
    if (f.cnt == 0 && f.armOpen) E(at, "L21", "empty block (no statements)");
    closeScope(!f.div);
    if (!f.div) f.ends.push_back(snapshot());
    f.armOpen = false;
  }
  void mergeStates(const vector<vector<Own>>& c, size_t n, const Stmt& s, const char* what) {
    if (c.empty()) return;
    for (size_t i = 0; i < n && i < pool.size(); ++i)
      for (size_t j = 1; j < c.size(); ++j)
        if (c[j][i] != c[0][i]) {
          E(s, "M09", "ownership state of '" + pool[i].name + "' differs between " + what + " - leak or double free on some paths");
          goto done;
        }
  done:
    restore(c[0]);
  }

  // ---------------------------------------------------- jejak proses (see-proces)
  static const char* stName(Own o) {
    return o == Own::None ? "None(not an owner)" : o == Own::Owned ? "Owned" : o == Own::Freed ? "Freed" : "Moved";
  }
  static const char* kindWhat(int k) {
    return k == 1 ? "new" : k == 2 ? "new[]" : k == 3 ? "malloc" : k == 4 ? "own buffer (RAII)" : k == 5 ? "owner from function/param" : "-";
  }
  void traceStmt(int i) {
    const Stmt& s = P.st[i];
    auto& out = traceSink();
    if (s.k == K::Include || s.k == K::Set) { onStmt(i); return; }
    size_t poolBefore = pool.size(), scBefore = scopes.size(), frBefore = fr.size(), dBefore = D.v.size();
    auto before = snapshot();
    K topKind = fr.empty() ? K::Raw : fr.back().kind;
    onStmt(i);
    string txt = s.text.size() > 76 ? s.text.substr(0, 73) + "..." : s.text;
    char head[64];
    std::snprintf(head, sizeof head, "  L%-4d %-10s ", s.line, kindName(s.k));
    out(string(head) + txt + "\n");
    for (size_t j = poolBefore; j < pool.size(); ++j) {
      const VarI& v = pool[j];
      string extra = v.kind ? string(", ownership: ") + stName(v.st) + " [" + kindWhat(v.kind) + "]" : "";
      out("           + declare '" + v.name + "' : " + (v.type.empty() ? "auto" : v.type) + extra + (v.isConst ? ", const" : "") + "\n");
    }
    for (size_t j = 0; j < before.size() && j < pool.size(); ++j)
      if (pool[j].st != before[j])
        out(string("           ~ '") + pool[j].name + "': " + stName(before[j]) + " -> " + stName(pool[j].st) + "\n");
    if (s.k == K::FuncOpen) out("           > function context entered\n");
    else if (s.k == K::End && topKind == K::FuncOpen) out("           < function context left\n");
    else if (s.k == K::MainOpen) out("           > main context entered\n");
    else {
      if (scopes.size() > scBefore) out("           > scope opened (depth " + std::to_string(scopes.size() - 1) + ")\n");
      if (scopes.size() < scBefore) out("           < scope closed (leak + unused check run here)\n");
      if (fr.size() > frBefore && s.k != K::MainOpen) out(string("           > ") + kindName(s.k) + " block: ownership snapshot taken\n");
      if (fr.size() < frBefore && s.k == K::End) out("           < block ended: branch/iteration ownership states merged and compared\n");
    }
    if (isArm(s.k)) out("           ~ new arm: ownership restored to the snapshot taken at block start\n");
    for (size_t k = dBefore; k < D.v.size(); ++k)
      out(string("           ! ") + (D.v[k].warn ? "warning" : "ERROR") + " [" + D.v[k].code + "] " + D.v[k].msg + "\n");
  }

  // ----------------------------------------------------------------- utama
  void onStmt(int idx) {
    Stmt& s = P.st[idx];
    cs = &s;
    if (s.ctx == 0 && s.k != K::FuncOpen && s.k != K::MainOpen) {
      top(s);
      return;
    }
    bool arm = isArm(s.k), closer = s.k == K::End || s.k == K::MainClose;
    if (!arm && !closer && s.k != K::Set && !fr.empty()) {
      if (fr.back().div) {
        E("L06", "unreachable code (after return/stop/next/exit)");
        fr.back().div = false;
      }
      fr.back().cnt++;
    }
    switch (s.k) {
      case K::FuncOpen: case K::MainOpen: {
        if (s.k == K::FuncOpen && !fr.empty()) {  // func di dalam main: di-hoist, tidak melihat variabel lokal main
          saved.push_back({scopes, fr, curFunc});
          fr.clear();
        }
        curFunc = s.k == K::MainOpen ? "main" : s.a;
        scopes.resize(1);
        openFrame(s.k, idx);
        openScope();
        fr.back().scope = (int)scopes.size() - 1;
        for (auto& p : s.params) {
          VarI v;
          v.name = p.name;
          v.type = p.type;
          v.isParam = true;
          v.used = true;
          if (p.own) { v.st = Own::Owned; v.kind = 5; }
          declare(v, false);
        }
        break;
      }
      case K::If: case K::While: case K::For: case K::When: case K::Loop: case K::Repeat: case K::Range: case K::Bench: {
        headerChecks(s);
        openFrame(s.k, idx);
        openScope();
        Fr& f = fr.back();
        f.scope = (int)scopes.size() - 1;
        if (s.k == K::If) f.conds.push_back(normCond(s.a));
        if (s.k == K::Loop) f.infinite = true;
        if (s.k == K::While) { auto v = evalConst(s.a); if (v && v->truth()) f.infinite = true; }
        if (s.k == K::Range) {
          VarI v;
          v.name = s.args[0];
          v.type = "i64";
          v.used = true;
          declare(v, false);
        }
        break;
      }
      case K::ElseIf: case K::Else: case K::Is: {
        if (fr.empty()) break;
        Fr& f = fr.back();
        if (f.armOpen) finishArm(f, s);
        restore(f.snap);
        f.div = false;
        f.cnt = 0;
        f.armOpen = true;
        openScope();
        if (s.k == K::ElseIf) {
          exprChecks(s.a, true, K::If);
          string n = normCond(s.a);
          if (std::find(f.conds.begin(), f.conds.end(), n) != f.conds.end()) E("L29", "duplicate elseif condition: " + s.a);
          f.conds.push_back(n);
        } else if (s.k == K::Else) {
          f.hasDefault = true;
        } else {
          for (auto& v : s.args) {
            exprChecks(v, false, K::Raw);
            string n = normCond(v);
            if (std::find(f.vals.begin(), f.vals.end(), n) != f.vals.end()) E("L30", "value 'is " + v + "' is duplicated in when");
            f.vals.push_back(n);
          }
        }
        break;
      }
      case K::End: case K::MainClose: endBlock(s);
        break;
      case K::Var: varStmt(s); break;
      case K::Own: {
        exprChecks(s.c, false, K::Raw);
        auto n = evalConst(s.c);
        VarI v;
        v.name = s.a;
        v.type = "Buf<" + s.b + ">";
        v.kind = 4;
        v.st = Own::None;
        if (n && !n->d) {
          v.bufLen = n->i;
          if (n->i <= 0) E("M28", "alloc() with literal size " + std::to_string(n->i) + " (must be > 0)");
        }
        declare(v);
        break;
      }
      case K::Set: break;
      case K::Print:
        for (auto& a : s.args) {
          if (s.a != "write" || true) exprChecks(a, false, K::Print);
        }
        break;
      case K::Check:
        exprChecks(s.args[0], true, K::Check);
        if (s.args.size() > 1) touchLine(s.args[1]);
        break;
      case K::Return: {
        if (s.ctx == 1) E("L18", "'return' is not allowed inside main - end main with 'return end' or use exit(code)");
        int except = -1;
        if (!s.a.empty()) {
          exprChecks(s.a, false, K::Return);
          string rv = s.a, src;
          if (isMove(rv, src)) rv = src;
          if (plainId(rv)) { except = resolve(rv); }
          std::smatch m;
          if (rx(trim(s.a), R"(^&\s*([A-Za-z_]\w*)$)", m)) {
            int id = resolve(m[1].str());
            if (id >= 0 && id >= 0) E("M16", "return address of local variable '" + m[1].str() + "' (dangling pointer)");
          }
        }
        leakCheck(s, 1, except, "M07", "return");
        markExit();
        fr.back().div = true;
        break;
      }
      case K::Stop: case K::Next: {
        int li = -1;
        for (int i = (int)fr.size() - 1; i >= 0; --i)
          if (isLoopK(fr[i].kind)) { li = i; break; }
        if (li < 0) { E("L19", string(s.k == K::Stop ? "stop" : "next") + " outside a loop"); break; }
        leakCheck(s, fr[li].scope, -1, "M08", s.k == K::Stop ? "stop" : "next");
        if (s.k == K::Stop) {
          fr[li].breaks.push_back(snapshot());
          fr[li].exits = true;
        } else {
          auto cur = snapshot();
          for (size_t i = 0; i < fr[li].snap.size(); ++i)
            if (cur[i] != fr[li].snap[i]) { E("M10", "ownership state of '" + pool[i].name + "' changes per iteration (next)"); break; }
        }
        fr.back().div = true;
        break;
      }
      case K::Unreach: markExit(); fr.back().div = true; break;
      case K::Raw: rawChecks(s); break;
      default: break;
    }
  }

  void headerChecks(const Stmt& s) {
    switch (s.k) {
      case K::If: case K::While: exprChecks(s.a, true, s.k); break;
      case K::When: exprChecks(s.a, false, K::Raw); break;
      case K::Repeat: {
        exprChecks(s.a, false, K::Raw);
        auto v = evalConst(s.a);
        if (v && !v->d && v->i <= 0) E("L31", "repeat(" + s.a + ") never runs (count <= 0)");
        break;
      }
      case K::Range: {
        for (size_t i = 1; i < s.args.size(); ++i) exprChecks(s.args[i], false, K::Raw);
        auto a = evalConst(s.args[1]), b = evalConst(s.args[2]);
        if (s.args.size() == 4) {
          auto st = evalConst(s.args[3]);
          if (!st) E("L31", "range() step must be a constant literal");
          else if (!st->d && st->i == 0) E("L31", "range() step = 0 (infinite)");
          else if (a && b && !st->d && ((st->i > 0 && a->num() >= b->num()) || (st->i < 0 && a->num() <= b->num())))
            E("L31", "range() is empty (never runs)");
        } else if (a && b && a->num() >= b->num()) E("L31", "range() is empty: start " + s.args[1] + " >= end " + s.args[2]);
        break;
      }
      case K::For: forChecks(s); break;
      default: break;
    }
  }
  void forChecks(const Stmt& s) {
    auto parts = splitTop(s.a, ';');
    if (parts.size() != 3) { exprChecks(s.a, false, K::Raw); return; }
    string iv;
    std::smatch m;
    exprChecks(parts[0], false, K::Raw);
    if (rx(parts[0], R"(^(?:[\w:<>\s\*&]+?\s+)?([A-Za-z_]\w*)\s*=\s*(.+)$)", m)) iv = m[1].str();
    exprChecks(parts[2], false, K::Raw);
    if (!trim(parts[1]).empty()) exprChecks(parts[1], true, K::For);
    if (iv.empty()) return;
    string cmp;
    string c = trim(parts[1]);
    if (rx(c, ("^" + iv + R"(\s*(<=|>=|<|>|!=)\s*(.+)$)").c_str(), m)) {
      cmp = m[1].str();
      string rhs = m[2].str();
      if (cmp == "<=" && std::regex_search(rhs, R(R"(\.\s*(len|size)\s*\(\s*\)\s*$)")))
        E("L23", "off-by-one: '" + iv + " <= " + rhs + "' skips past the last element - use '<'");
    }
    string st = trim(parts[2]);
    int dir = 0;
    if (st == iv + "++" || st == "++" + iv || std::regex_match(st, R(("^" + iv + R"(\s*\+=\s*\d+$)").c_str()))) dir = 1;
    else if (st == iv + "--" || st == "--" + iv || std::regex_match(st, R(("^" + iv + R"(\s*-=\s*\d+$)").c_str()))) dir = -1;
    if (dir == -1 && (cmp == "<" || cmp == "<=")) E("L27", "loop '" + iv + "' dihitung turun tapi kondisinya '" + cmp + "' - infinite loop or wrap-around");
    if (dir == 1 && (cmp == ">" || cmp == ">=")) E("L27", "loop '" + iv + "' dihitung naik tapi kondisinya '" + cmp + "' - infinite loop or wrap-around");
  }

  void varStmt(Stmt& s) {
    VarI v;
    v.name = s.a;
    v.type = s.d;
    v.isConst = (s.c == "const" || s.c == "constexpr");
    if (s.b.empty()) {
      E("M17", "variable '" + s.a + "' has no initial value (garbage value) - write: var " + s.a + " = value");
    } else {
      string src;
      int kind = allocKindX(s.b);
      if (kind) {
        touchLine(s.b);
        callChecks(lex(s.b));
        v.st = Own::Owned;
        v.kind = kind;
      } else if (isMove(s.b, src)) {
        int sid = resolve(src);
        if (sid < 0 || pool[sid].st != Own::Owned) {
          E("M14", "move from '" + src + "' which is not an active owner");
        } else {
          v.st = Own::Owned;
          v.kind = pool[sid].kind;
          pool[sid].st = Own::Moved;
          pool[sid].used = true;
        }
      } else {
        if (plainId(s.b)) {
          int sid = resolve(s.b);
          if (sid >= 0 && pool[sid].st == Own::Owned && isHeap(pool[sid].kind))
            E("M14", "copying owning pointer '" + s.b + "' (two owners means double free) - use move(" + s.b + ")");
        }
        exprChecks(s.b, false, K::Var);
        typeCheckInit(s.d, s.b);
      }
      auto c = evalConst(s.b);
      if (v.isConst && c && !c->d) constVals[s.a] = c->i;
      if (isReallocOf(s.b, "")) {}
    }
    declare(v);
  }

  void endBlock(const Stmt& s) {
    if (fr.empty()) return;
    Fr f = std::move(fr.back());
    fr.pop_back();
    switch (f.kind) {
      case K::FuncOpen: case K::MainOpen:
        closeScope(!f.div);
        scopes.resize(1);
        if (f.kind == K::FuncOpen && !saved.empty() && fr.empty()) {
          scopes = saved.back().scopes;
          fr = saved.back().fr;
          curFunc = saved.back().fn;
          saved.pop_back();
        }
        break;
      case K::If: case K::When: {
        if (f.armOpen) finishArm(f, s);
        else if (f.kind == K::When && f.cnt == 0 && f.vals.empty()) E(s, "L21", "when without arms");
        if (f.kind == K::When && !f.hasDefault) E(P.st[f.open], "L30", "incomplete when: add an 'else:' arm");
        auto cand = f.ends;
        if (!f.hasDefault) cand.push_back(f.snap);
        if (cand.empty()) {
          restore(f.snap);
          if (!fr.empty()) fr.back().div = true;
        } else mergeStates(cand, f.snap.size(), s, "branches");
        break;
      }
      case K::Bench:
        closeScope(!f.div);
        if (f.div && !fr.empty()) fr.back().div = true;
        break;
      default: {  // loop
        if (f.cnt == 0) E(P.st[f.open], "L21", "empty loop block");
        if (!f.div) {
          auto cur = snapshot();
          for (size_t i = 0; i < f.snap.size(); ++i)
            if (cur[i] != f.snap[i]) {
              E(P.st[f.open], "M10", "ownership state of '" + pool[i].name + "' changes on every loop iteration (leak or double free) - allocate and release in the same iteration");
              break;
            }
        }
        closeScope(!f.div);
        auto cand = f.breaks;
        if (!f.infinite) cand.push_back(f.snap);
        if (f.infinite && !f.exits) E(P.st[f.open], "L07", "infinite loop with no exit (add stop / return / exit)");
        if (cand.empty()) {
          restore(f.snap);
          if (!fr.empty()) fr.back().div = true;
        } else mergeStates(cand, f.snap.size(), s, "stop and end of loop");
        break;
      }
    }
  }
};

inline void analyze(Program& P, Diags& D) {
  Analyzer a(P, D);
  a.run();
}

}  // namespace oqc
