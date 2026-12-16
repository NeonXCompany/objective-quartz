// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : konstruksi kode C++ dari program yang sudah lolos pemeriksaan + pass optimasi
#pragma once
#include "analyze.hpp"

namespace oqc {

struct Report {
  int folded = 0, merged = 0, endl = 0, smallFuncs = 0, iterations = 0, funcs = 0, stmts = 0, params = 0;
};

// ------------------------------------------------------------ ekspresi -> C++
inline string tx(const string& e) {
  auto tk = lex(e);
  string out;
  size_t last = 0;
  vector<char> brk;
  for (size_t i = 0; i < tk.size(); ++i) {
    const Tok& t = tk[i];
    out += e.substr(last, t.b - last);
    last = t.e;
    bool member = i > 0 && tk[i - 1].t == TT::Op && (tk[i - 1].s == "." || tk[i - 1].s == "->" || tk[i - 1].s == "::");
    bool call = i + 1 < tk.size() && tk[i + 1].t == TT::Open && tk[i + 1].s == "(";
    if (t.t == TT::Id) {
      if (t.s == "std" && !member && i + 2 < tk.size() && isOp(tk, i + 1, "::") && tk[i + 2].t == TT::Id && tk[i + 2].s == "endl") {
        out += "'\\n'";
        last = tk[i + 2].e;
        i += 2;
        continue;
      }
      if (!member && call && t.s == "input") { out += "oq::input"; continue; }
      if (!member && call && t.s == "write") { out += "oq::put"; continue; }
      if (!member && call && t.s == "move") { out += "std::move"; continue; }
      out += t.s;
      continue;
    }
    if (t.t == TT::Open && t.s == "[") {
      static const std::set<string> attrs = {"nodiscard", "maybe_unused", "fallthrough", "likely", "unlikely", "noreturn",
                                             "deprecated", "carries_dependency", "gnu", "clang", "no_unique_address"};
      bool attr = i + 2 < tk.size() && tk[i + 1].t == TT::Open && tk[i + 1].s == "[" && tk[i + 2].t == TT::Id && attrs.count(tk[i + 2].s);
      bool index = false;
      if (i > 0) {
        const Tok& p = tk[i - 1];
        if (p.t == TT::Num || p.t == TT::Str || p.t == TT::Chr || p.t == TT::Close) index = true;
        if (p.t == TT::Id && p.s != "return" && p.s != "co_return" && p.s != "co_yield" && p.s != "case") index = true;
      }
      size_t j = matchClose(tk, i);
      bool lambda = j != string::npos && j + 1 < tk.size() && tk[j + 1].t == TT::Open && (tk[j + 1].s == "(" || tk[j + 1].s == "{");
      if (attr || index || lambda) {
        brk.push_back('N');
        out += "[";
      } else {
        brk.push_back('L');
        out += "oq::arr({";
      }
      continue;
    }
    if (t.t == TT::Close && t.s == "]") {
      char k = brk.empty() ? 'N' : brk.back();
      if (!brk.empty()) brk.pop_back();
      out += (k == 'L') ? "})" : "]";
      continue;
    }
    out += t.s;
  }
  return out;
}

inline string withSemi(const string& t) {
  if (t.empty()) return t;
  char c = t.back();
  if (t[0] == '#') return t;
  if (c == '}') {
    // satu baris utuh yang diakhiri '}' : inisialisasi / lambda / struct butuh ';', blok (if/else/for ... { }) tidak
    auto tk = lex(t);
    int d = 0;
    size_t firstBrace = tk.size();
    bool topAssign = false;
    for (size_t i = 0; i < tk.size(); ++i) {
      if (tk[i].t == TT::Open) {
        if (tk[i].s == "{" && d == 0 && firstBrace == tk.size()) firstBrace = i;
        ++d;
      } else if (tk[i].t == TT::Close) --d;
      else if (d == 0 && firstBrace == tk.size() && tk[i].t == TT::Op && tk[i].s == "=") topAssign = true;
    }
    if (d != 0 || firstBrace == tk.size() || firstBrace == 0) return t;  // '}' penutup biasa / tidak seimbang
    const Tok& before = tk[firstBrace - 1];
    static const std::set<string> blockKw = {"else", "do", "try", "noexcept", "override", "final", "const"};
    bool declLike = topAssign || (before.t == TT::Op && before.s == "=") || (before.t == TT::Id && !blockKw.count(before.s));
    if (before.t == TT::Id && (before.s == "else" || before.s == "do" || before.s == "try")) declLike = false;
    return declLike ? t + ";" : t;
  }
  if (c == ';' || c == '{' || c == ',' || c == '(' || c == '[' || c == ':') return t;
  if (std::strchr("+-*/%=&|<>!?^~", c)) {
    if ((c == '+' || c == '-') && t.size() >= 2 && t[t.size() - 2] == c) return t + ";";
    return t;
  }
  return t + ";";
}

// -------------------------------------------------------------- pass optimasi
inline bool allStrTokens(const string& a) {
  auto tk = lex(a);
  if (tk.empty()) return false;
  for (auto& t : tk)
    if (t.t != TT::Str) return false;
  return true;
}
inline int passFold(Program& P, Report& R) {  // S01
  int n = 0;
  for (auto& s : P.st) {
    if (s.dead || s.k != K::Var || s.b.empty()) continue;
    if (lex(s.b).size() <= 1) continue;
    auto v = evalConst(s.b);
    if (!v) continue;
    VarI t;
    t.type = s.d;
    bool intT = !(typeHas(s.d, "float") || typeHas(s.d, "double") || typeHas(s.d, "number") || typeHas(s.d, "f32") || typeHas(s.d, "f64")) &&
                (typeHas(s.d, "int") || typeHas(s.d, "i8") || typeHas(s.d, "i16") || typeHas(s.d, "i32") || typeHas(s.d, "i64") ||
                 typeHas(s.d, "long") || typeHas(s.d, "short") || typeHas(s.d, "unsigned") || typeHas(s.d, "u8") ||
                 typeHas(s.d, "u16") || typeHas(s.d, "u32") || typeHas(s.d, "u64"));
    if (v->d && intT) continue;
    if (typeHas(s.d, "bool") || typeHas(s.d, "char") || typeHas(s.d, "auto") || typeHas(s.d, "array")) continue;
    if (traceSink()) traceSink()("  [S01] L" + std::to_string(s.line) + ": var " + s.a + " = " + s.b + "   ->   " + cvToString(*v) + "\n");
    s.b = cvToString(*v);
    ++n;
    ++R.folded;
  }
  return n;
}
inline int passMerge(Program& P, Report& R) {  // S02
  int n = 0;
  auto foldable = [&](const Stmt& s) {
    return !s.dead && s.k == K::Print && s.args.size() == 1 && allStrTokens(s.args[0]);
  };
  int prev = -1;
  for (int i = 0; i < (int)P.st.size(); ++i) {
    Stmt& s = P.st[i];
    if (s.dead) continue;
    if (!foldable(s)) { prev = -1; continue; }
    if (prev >= 0) {
      Stmt& a = P.st[prev];
      string left = a.args[0] + (a.a != "write" && a.b == "n" ? " \"\\n\"" : "");
      string right = s.args[0];
      if (traceSink()) traceSink()("  [S02] L" + std::to_string(a.line) + " + L" + std::to_string(s.line) + ": two consecutive literal prints -> one oq::put (one fwrite)\n");
      a.args[0] = left + " " + right;
      a.a = "write";
      a.b = "";
      // pernyataan kedua: newline-nya (jika /n) harus ikut
      if (s.a != "write" && s.b == "n") a.args[0] += " \"\\n\"";
      s.dead = true;
      ++n;
      ++R.merged;
    } else prev = i;
    // jika baru menggabung, prev tetap menunjuk pernyataan pertama
  }
  return n;
}
inline int passEndl(Program& P, Report& R) {  // S03
  int n = 0;
  for (auto& s : P.st) {
    if (s.dead || s.k != K::Raw || s.text.find("endl") == string::npos) continue;
    auto tk = lex(s.text);
    string out;
    size_t last = 0;
    bool ch = false;
    for (size_t i = 0; i + 2 < tk.size(); ++i)
      if (tk[i].t == TT::Id && tk[i].s == "std" && isOp(tk, i + 1, "::") && tk[i + 2].t == TT::Id && tk[i + 2].s == "endl") {
        out += s.text.substr(last, tk[i].b - last) + "'\\n'";
        last = tk[i + 2].e;
        ch = true;
        ++n;
        ++R.endl;
      }
    if (ch && traceSink()) traceSink()("  [S03] L" + std::to_string(s.line) + ": std::endl -> '\\n'  (no forced flush)\n");
    if (ch) s.text = out + s.text.substr(last);
  }
  return n;
}
inline void optimize(Program& P, Report& R) {  // S14: ulangi sampai konvergen
  for (int it = 0; it < 500; ++it) {
    ++R.iterations;
    if (traceSink()) traceSink()("  -- iteration " + std::to_string(it + 1) + "\n");
    int c = passFold(P, R) + passMerge(P, R) + passEndl(P, R);
    if (traceSink()) traceSink()("     " + std::to_string(c) + " change(s)" + (c == 0 ? " -> converged, stop\n" : "\n"));
    if (c == 0) break;
  }
}

// ------------------------------------------------------------------ emitter
// Information the shared-library generator needs about one exported function.
struct ExportFn {
  string name, ret, doc;
  vector<Param> params;
  int line = 0;
};

class Gen {
 public:
  Gen(Program& p, Report& r) : P(p), R(r) {}
  // shared-library mode: functions live in namespace oqimpl and get extern "C" wrappers
  bool exportMode = false;
  string libName;
  vector<ExportFn> exports;

  string run() {
    std::ostringstream out;
    out << "// generated by CLLM (Objective-Quartz -> C++20). Do not edit.\n";
    {  // programs that also write to stdout through other APIs keep the plain stdio ordering (see runtime, "output")
      static const std::set<string> otherWriters = {"cout", "cerr", "clog", "printf", "fprintf", "puts", "putchar", "fputs", "fputc",
                                                    "putc", "fwrite", "fflush", "syscall", "system", "popen", "fork", "vprintf", "dprintf"};
      bool mixed = false;
      for (auto& st : P.st) {
        if (st.dead || st.k != K::Raw) continue;
        for (auto& t : lex(st.text))
          if (t.t == TT::Id && otherWriters.count(t.s)) mixed = true;
      }
      if (mixed || exportMode) out << "#define OQ_STDIO_SYNC 1\n";
      if (exportMode) out << "#define OQ_LIBRARY 1\n#define OQ_EXPORT __attribute__((visibility(\"default\")))\n";
    }
    out << "#include \"objq_runtime.hpp\"\n";
    std::set<string> seen;
    for (auto& s : P.st)
      if (!s.dead && s.k == K::Include) {
        string k = stripSpaces(s.text);
        if (seen.insert(k).second) out << s.text << "\n";
      }
    cur = &decls;
    for (int i = 0; i < (int)P.st.size(); ++i) stmt(i);
    if (exportMode) out << "namespace oqimpl {\n" << decls.str() << "}  // namespace oqimpl\n";
    else out << decls.str() << mainb.str();
    return out.str();
  }

 private:
  Program& P;
  Report& R;
  std::ostringstream decls, mainb;
  std::ostringstream* cur = nullptr;
  struct EB {
    K k;
    int id;
    int arms = 0;
    std::ostringstream* ret = nullptr;
  };
  vector<EB> eb;
  int uid = 0;

  void line(const Stmt& s) { *cur << "#line " << s.line << " " << cquote(s.file) << "\n"; }
  static string mapType(const string& t) {
    string x = trim(t);
    if (x == "array") return "auto";
    return x;
  }
  static string mapParam(const Param& p) {
    string t = trim(p.type);
    if (t == "strings") return "const std::string& " + p.name;
    if (t == "array" || t == "auto") return "auto&& " + p.name;
    return t + " " + p.name;
  }
  bool smallFunc(int idx) {
    const Stmt& f = P.st[idx];
    if (f.match < 0) return false;
    int cnt = 0;
    for (int j = idx + 1; j < f.match; ++j) {
      const Stmt& s = P.st[j];
      if (s.dead || s.k == K::Set) continue;
      if (isOpener(s.k) || isArm(s.k) || s.k == K::Check) return false;
      ++cnt;
      for (auto& t : lex(s.text))
        if (t.t == TT::Id && t.s == f.a) return false;
    }
    return cnt >= 1 && cnt <= 4;
  }
  static string cond(const string& c) { return tx(stripOuterParens(c)); }
  string printStmt(const Stmt& s) {
    vector<string> a;
    for (auto& x : s.args) a.push_back(tx(x));
    string joined;
    for (size_t i = 0; i < a.size(); ++i) joined += (i ? ", " : "") + a[i];
    if (s.a == "write") return "oq::put(" + joined + ");";
    bool nl = s.b == "n";
    if (a.size() >= 2 && lex(s.args[0]).size() == 1 && lex(s.args[0])[0].t == TT::Str && s.args[0].find('%') != string::npos) {
      string rest;
      for (size_t i = 1; i < a.size(); ++i) rest += ", " + a[i];
      return "OQ_PRINTF(" + a[0] + (nl ? " \"\\n\"" : "") + rest + ");";
    }
    return string(nl ? "oq::print_nl(" : "oq::print_(") + joined + ");";
  }

  void stmt(int idx) {
    Stmt& s = P.st[idx];
    if (s.dead) return;
    if (s.k == K::Include || s.k == K::Set) return;
    if (s.ctx == 0 && s.k != K::FuncOpen && s.k != K::MainOpen) {
      cur = &decls;
      if (s.k == K::Var) {
        string q = s.c == "constexpr" ? "constexpr " : "const ";
        line(s);
        *cur << q << mapType(s.d) << " " << s.a << " = " << tx(s.b) << ";\n";
      } else if (s.k == K::Raw) {
        line(s);
        *cur << s.text << "\n";
      }
      return;
    }
    switch (s.k) {
      case K::FuncOpen: {
        std::ostringstream* back = cur;
        cur = &decls;
        ++R.funcs;
        string ps;
        for (size_t i = 0; i < s.params.size(); ++i) ps += (i ? ", " : "") + mapParam(s.params[i]);
        R.params += (int)s.params.size();
        bool small = smallFunc(idx);
        if (small) ++R.smallFuncs;
        if (exportMode && !startsWith(s.a, "_")) exports.push_back({s.a, s.ret, "", s.params, s.line});
        line(s);
        *cur << "static inline " << (small ? "__attribute__((always_inline)) " : "") << "auto " << s.a << "(" << ps << ")"
             << (s.ret.empty() ? "" : " -> " + s.ret) << " {\n";
        eb.push_back({K::FuncOpen, 0, 0, back});
        return;
      }
      case K::MainOpen:
        cur = &mainb;
        line(s);
        *cur << "int main() {\n";
        eb.push_back({K::MainOpen, 0});
        return;
      case K::MainClose:
        line(s);
        *cur << "return 0;\n}\n";
        eb.pop_back();
        cur = &decls;
        return;
      default: break;
    }
    ++R.stmts;
    line(s);
    std::ostream& o = *cur;
    switch (s.k) {
      case K::Var: {
        string q = s.c == "constexpr" ? "constexpr " : s.c == "const" ? "const " : "";
        std::smatch im;
        string ty = mapType(s.d);
        if (rx(s.b, R"(^input\s*\((.*)\)$)", im) && ty != "auto") {
          string pr = trim(im[1].str());
          o << q << ty << " " << s.a << " = oq::read<" << ty << ">(" << pr << ");\n";
        } else o << q << ty << " " << s.a << " = " << tx(s.b) << ";\n";
        break;
      }
      case K::Own: o << "auto " << s.a << " = oq::alloc<" << tx(s.b) << ">(" << tx(s.c) << ");\n"; break;
      case K::Print: o << printStmt(s) << "\n"; break;
      case K::Check: {
        string msg = s.args.size() > 1 ? tx(s.args[1]) : cquote(s.args[0]);
        o << "OQ_CHECK((" << tx(s.args[0]) << "), " << msg << ", " << cquote(s.file) << ", " << s.line << ");\n";
        break;
      }
      case K::Return: o << (s.a.empty() ? "return;" : "return " + tx(s.a) + ";") << "\n"; break;
      case K::Stop: o << "break;\n"; break;
      case K::Next: o << "continue;\n"; break;
      case K::Unreach:
        o << "::oq::fail(\"unreachable\", " << cquote(s.file) << ", " << s.line << ", \"code marked unreachable was executed\");\n";
        break;
      case K::If: o << "if (" << cond(s.a) << ") {\n"; eb.push_back({K::If, 0}); break;
      case K::ElseIf: o << "} else if (" << cond(s.a) << ") {\n"; break;
      case K::Else:
        if (!eb.empty() && eb.back().k == K::When) {
          o << (eb.back().arms > 0 ? "} else {\n" : "{\n");
          eb.back().arms++;
        } else o << "} else {\n";
        break;
      case K::While: o << "while (" << cond(s.a) << ") {\n"; eb.push_back({K::While, 0}); break;
      case K::For: {
        string h = tx(stripOuterParens(s.a));
        h = std::regex_replace(h, oqc::R(R"(\bvar\b)"), "auto");
        o << "for (" << h << ") {\n";
        eb.push_back({K::For, 0});
        break;
      }
      case K::Loop: o << "for (;;) {\n"; eb.push_back({K::Loop, 0}); break;
      case K::Repeat: {
        int id = ++uid;
        o << "for (::i64 _oq_r" << id << " = 0, _oq_n" << id << " = (" << tx(s.a) << "); _oq_r" << id << " < _oq_n" << id << "; ++_oq_r" << id
          << ") {\n";
        eb.push_back({K::Repeat, id});
        break;
      }
      case K::Range: {
        int id = ++uid;
        string step = s.args.size() == 4 ? tx(s.args[3]) : "1";
        auto sv = s.args.size() == 4 ? evalConst(s.args[3]) : std::optional<CV>();
        bool down = sv && sv->num() < 0;
        o << "for (::i64 " << s.args[0] << " = (" << tx(s.args[1]) << "), _oq_e" << id << " = (" << tx(s.args[2]) << "); " << s.args[0]
          << (down ? " > " : " < ") << "_oq_e" << id << "; " << s.args[0] << " += (" << step << ")) {\n";
        eb.push_back({K::Range, id});
        break;
      }
      case K::Bench: {
        int id = ++uid;
        string tag = s.file;
        size_t sl = tag.find_last_of('/');
        if (sl != string::npos) tag = tag.substr(sl + 1);
        o << "{ ::oq::BenchScope _oq_b" << id << "(" << cquote(tag + ":" + std::to_string(s.line)) << ");\n";
        eb.push_back({K::Bench, id});
        break;
      }
      case K::When: {
        int id = ++uid;
        o << "{ auto&& _oq_w" << id << " = (" << tx(s.a) << ");\n";
        eb.push_back({K::When, id, 0});
        break;
      }
      case K::Is: {
        EB& b = eb.back();
        string c;
        for (size_t i = 0; i < s.args.size(); ++i) c += (i ? " || " : "") + string("(_oq_w") + std::to_string(b.id) + " == (" + tx(s.args[i]) + "))";
        o << (b.arms > 0 ? "} else if (" : "if (") << c << ") {\n";
        b.arms++;
        break;
      }
      case K::End:
        if (!eb.empty()) {
          EB b = eb.back();
          eb.pop_back();
          if (b.k == K::When) o << (b.arms > 0 ? "} }\n" : "}\n");
          else o << "}\n";
          if (b.k == K::FuncOpen) cur = b.ret ? b.ret : &decls;
        }
        break;
      case K::Raw: o << withSemi(tx(s.text)) << "\n"; break;
      default: break;
    }
  }
};

}  // namespace oqc
