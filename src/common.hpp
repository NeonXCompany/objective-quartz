// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : utilitas umum (diagnostik, lexer, evaluator konstanta)
#pragma once
#include <algorithm>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace oqc {
namespace fs = std::filesystem;
using std::string;
using std::vector;

inline bool isIdStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
inline bool isIdChar(char c) { return std::isalnum((unsigned char)c) || c == '_'; }
inline string trim(const string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
inline bool startsWith(const string& s, const string& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
inline bool endsWith(const string& s, const string& p) {
  return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}
inline bool startsWord(const string& s, const string& w) {
  return startsWith(s, w) && (s.size() == w.size() || !isIdChar(s[w.size()]));
}
inline string replaceAll(string s, const string& a, const string& b) {
  if (a.empty()) return s;
  size_t p = 0;
  while ((p = s.find(a, p)) != string::npos) {
    s.replace(p, a.size(), b);
    p += b.size();
  }
  return s;
}
inline string stripSpaces(const string& s) {
  string o;
  for (char c : s)
    if (!std::isspace((unsigned char)c)) o += c;
  return o;
}
inline string cquote(const string& s) {  // literal string C++ aman
  string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (c == '\n') o += "\\n";
    else o += c;
  }
  return o + "\"";
}
inline const std::regex& R(const char* pat) {
  static std::unordered_map<string, std::regex> cache;
  auto it = cache.find(pat);
  if (it == cache.end()) it = cache.emplace(pat, std::regex(pat)).first;
  return it->second;
}
inline bool rx(const string& s, const char* pat, std::smatch& m) { return std::regex_match(s, m, R(pat)); }

// Pengamat proses (dipakai perintah see-proces): tiap tahap CLLM mengirim peristiwa nyata ke sini bila diaktifkan.
inline std::function<void(const std::string&)>& traceSink() {
  static std::function<void(const std::string&)> f;
  return f;
}

// ------------------------------------------------------------------ diagnostik
struct Diag {
  string file;
  int line;
  string code, msg;
  bool warn;
};
struct Diags {
  vector<Diag> v;
  void add(const string& f, int l, const string& c, const string& m, bool w) {
    for (auto& d : v)
      if (d.line == l && d.file == f && d.code == c && d.msg == m) return;
    v.push_back({f, l, c, m, w});
  }
  void err(const string& f, int l, const string& c, const string& m) { add(f, l, c, m, false); }
  void warn(const string& f, int l, const string& c, const string& m) { add(f, l, c, m, true); }
  int errors() const {
    int n = 0;
    for (auto& d : v) n += !d.warn;
    return n;
  }
  int warnings() const { return (int)v.size() - errors(); }
  void print(FILE* o = stderr) const {
    for (auto& d : v)
      std::fprintf(o, "%s:%d: %s[%s]: %s\n", d.file.c_str(), d.line, d.warn ? "warning" : "error", d.code.c_str(),
                   d.msg.c_str());
  }
  bool has(const string& code) const {
    for (auto& d : v)
      if (d.code == code) return true;
    return false;
  }
};

// ----------------------------------------------------------------------- lexer
enum class TT { Id, Num, Str, Chr, Op, Open, Close };
struct Tok {
  TT t;
  string s;
  size_t b, e;
};

inline vector<Tok> lex(const string& s) {
  vector<Tok> out;
  size_t i = 0, n = s.size();
  static const char* ops3[] = {"<<=", ">>=", "<=>", "->*", "..."};
  static const char* ops2[] = {"->", "::", "++", "--", "<=", ">=", "==", "!=", "&&", "||", "<<",
                               ">>", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", ".*"};
  while (i < n) {
    char c = s[i];
    if (std::isspace((unsigned char)c)) {
      ++i;
      continue;
    }
    size_t b = i;
    if (isIdStart(c)) {
      while (i < n && isIdChar(s[i])) ++i;
      out.push_back({TT::Id, s.substr(b, i - b), b, i});
    } else if (std::isdigit((unsigned char)c) || (c == '.' && i + 1 < n && std::isdigit((unsigned char)s[i + 1]))) {
      bool hex = (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X'));
      ++i;
      while (i < n) {
        char d = s[i];
        if (std::isalnum((unsigned char)d) || d == '_' || d == '.') {
          ++i;
        } else if (d == '\'' && i + 1 < n && std::isalnum((unsigned char)s[i + 1])) {
          ++i;
        } else if ((d == '+' || d == '-') && !hex && (s[i - 1] == 'e' || s[i - 1] == 'E')) {
          ++i;
        } else if ((d == '+' || d == '-') && hex && (s[i - 1] == 'p' || s[i - 1] == 'P')) {
          ++i;
        } else break;
      }
      out.push_back({TT::Num, s.substr(b, i - b), b, i});
    } else if (c == '"' || c == '\'') {
      char q = c;
      ++i;
      while (i < n && s[i] != q) {
        if (s[i] == '\\' && i + 1 < n) ++i;
        ++i;
      }
      if (i < n) ++i;
      out.push_back({q == '"' ? TT::Str : TT::Chr, s.substr(b, i - b), b, i});
    } else if (c == '(' || c == '[' || c == '{') {
      ++i;
      out.push_back({TT::Open, string(1, c), b, i});
    } else if (c == ')' || c == ']' || c == '}') {
      ++i;
      out.push_back({TT::Close, string(1, c), b, i});
    } else {
      size_t len = 1;
      for (auto o : ops3)
        if (s.compare(i, 3, o) == 0) len = 3;
      if (len == 1)
        for (auto o : ops2)
          if (s.compare(i, 2, o) == 0) len = 2;
      i += len;
      out.push_back({TT::Op, s.substr(b, len), b, i});
    }
  }
  return out;
}
inline bool isOp(const vector<Tok>& t, size_t i, const char* s) { return i < t.size() && t[i].t == TT::Op && t[i].s == s; }
inline size_t matchClose(const vector<Tok>& t, size_t i) {  // i: indeks Open
  int d = 0;
  for (size_t j = i; j < t.size(); ++j) {
    if (t[j].t == TT::Open) ++d;
    else if (t[j].t == TT::Close && --d == 0) return j;
  }
  return string::npos;
}
// pecah pada pemisah level-0 (di luar string / kurung)
inline vector<string> splitTop(const string& s, char sep) {
  vector<string> out;
  string cur;
  int d = 0;
  char q = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (q) {
      cur += c;
      if (c == '\\' && i + 1 < s.size()) cur += s[++i];
      else if (c == q) q = 0;
      continue;
    }
    if (c == '"' || (c == '\'' && !(i > 0 && std::isalnum((unsigned char)s[i - 1])))) {
      q = c;
      cur += c;
      continue;
    }
    if (c == '(' || c == '[' || c == '{') ++d;
    if (c == ')' || c == ']' || c == '}') --d;
    if (c == sep && d == 0) {
      out.push_back(trim(cur));
      cur.clear();
    } else cur += c;
  }
  if (!trim(cur).empty() || !out.empty()) out.push_back(trim(cur));
  return out;
}
inline string stripOuterParens(string s) {
  s = trim(s);
  while (s.size() >= 2 && s.front() == '(' && s.back() == ')') {
    auto t = lex(s);
    if (t.empty() || matchClose(t, 0) != t.size() - 1) break;
    s = trim(s.substr(1, s.size() - 2));
  }
  return s;
}

// ------------------------------------------------------------ evaluator konstanta
struct CV {
  bool d = false;
  long long i = 0;
  double f = 0;
  double num() const { return d ? f : (double)i; }
  bool truth() const { return d ? f != 0 : i != 0; }
};
inline std::optional<CV> parseNumLit(const string& raw) {
  string s;
  for (char c : raw)
    if (c != '\'') s += c;
  CV v;
  bool hex = s.size() > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
  bool bin = s.size() > 1 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B');
  if (!hex && !bin && s.find_first_of(".eE") != string::npos) {
    char* end = nullptr;
    v.f = std::strtod(s.c_str(), &end);
    if (!end || *end) return std::nullopt;  // sufiks (f, L) -> bukan konstanta murni
    v.d = true;
    return v;
  }
  char* end = nullptr;
  errno = 0;
  long long x = bin ? std::strtoll(s.c_str() + 2, &end, 2) : std::strtoll(s.c_str(), &end, 0);
  if (!end || *end || errno) return std::nullopt;
  v.i = x;
  return v;
}

class Evaluator {
 public:
  explicit Evaluator(const vector<Tok>& tk) : t_(tk) {}
  std::optional<CV> run() {
    CV v = lor();
    if (!ok_ || p_ != t_.size()) return std::nullopt;
    if (!v.d && (v.i > INT_MAX || v.i < INT_MIN)) return std::nullopt;
    return v;
  }

 private:
  const vector<Tok>& t_;
  size_t p_ = 0;
  bool ok_ = true;
  bool op(const char* s) const { return p_ < t_.size() && t_[p_].t == TT::Op && t_[p_].s == s; }
  static CV mk(long long b) {
    CV v;
    v.i = b;
    return v;
  }
  static CV mkd(double f) {
    CV v;
    v.d = true;
    v.f = f;
    return v;
  }
  CV lor() {
    CV a = land();
    while (ok_ && op("||")) {
      ++p_;
      CV b = land();
      a = mk(a.truth() || b.truth());
    }
    return a;
  }
  CV land() {
    CV a = bor();
    while (ok_ && op("&&")) {
      ++p_;
      CV b = bor();
      a = mk(a.truth() && b.truth());
    }
    return a;
  }
  CV bit(const char* o, CV (Evaluator::*next)(), long long (*f)(long long, long long)) {
    CV a = (this->*next)();
    while (ok_ && op(o)) {
      ++p_;
      CV b = (this->*next)();
      if (a.d || b.d) {
        ok_ = false;
        return a;
      }
      a = mk(f(a.i, b.i));
    }
    return a;
  }
  CV bor() {
    return bit("|", &Evaluator::bxor, [](long long x, long long y) { return x | y; });
  }
  CV bxor() {
    return bit("^", &Evaluator::band, [](long long x, long long y) { return x ^ y; });
  }
  CV band() {
    return bit("&", &Evaluator::eq, [](long long x, long long y) { return x & y; });
  }
  CV eq() {
    CV a = rel();
    while (ok_ && (op("==") || op("!="))) {
      bool ne = t_[p_].s == "!=";
      ++p_;
      CV b = rel();
      bool r = (a.d || b.d) ? (a.num() == b.num()) : (a.i == b.i);
      a = mk(ne ? !r : r);
    }
    return a;
  }
  CV rel() {
    CV a = add();
    while (ok_ && (op("<") || op(">") || op("<=") || op(">="))) {
      string o = t_[p_++].s;
      CV b = add();
      double x = a.num(), y = b.num();
      bool r = o == "<" ? x < y : o == ">" ? x > y : o == "<=" ? x <= y : x >= y;
      if (!a.d && !b.d) {
        long long xi = a.i, yi = b.i;
        r = o == "<" ? xi < yi : o == ">" ? xi > yi : o == "<=" ? xi <= yi : xi >= yi;
      }
      a = mk(r);
    }
    return a;
  }
  CV add() {
    CV a = mul();
    while (ok_ && (op("+") || op("-"))) {
      bool minus = t_[p_++].s == "-";
      CV b = mul();
      if (a.d || b.d) a = mkd(minus ? a.num() - b.num() : a.num() + b.num());
      else {
        long long r;
        if (minus ? __builtin_sub_overflow(a.i, b.i, &r) : __builtin_add_overflow(a.i, b.i, &r)) ok_ = false;
        a = mk(r);
      }
    }
    return a;
  }
  CV mul() {
    CV a = un();
    while (ok_ && (op("*") || op("/") || op("%"))) {
      char o = t_[p_++].s[0];
      CV b = un();
      if (o == '%') {
        if (a.d || b.d || b.i == 0) ok_ = false;
        else a = mk(a.i % b.i);
      } else if (a.d || b.d) {
        if (o == '/' && b.num() == 0) ok_ = false;
        else a = mkd(o == '*' ? a.num() * b.num() : a.num() / b.num());
      } else {
        long long r;
        if (o == '*') {
          if (__builtin_mul_overflow(a.i, b.i, &r)) ok_ = false;
          a = mk(r);
        } else {
          if (b.i == 0) ok_ = false;
          else a = mk(a.i / b.i);
        }
      }
    }
    return a;
  }
  CV un() {
    if (op("-") || op("+") || op("!") || op("~")) {
      char o = t_[p_++].s[0];
      CV a = un();
      if (o == '!') return mk(!a.truth());
      if (o == '~') {
        if (a.d) ok_ = false;
        return mk(~a.i);
      }
      if (o == '-') return a.d ? mkd(-a.f) : mk(-a.i);
      return a;
    }
    return prim();
  }
  CV prim() {
    if (p_ >= t_.size()) {
      ok_ = false;
      return {};
    }
    const Tok& k = t_[p_];
    if (k.t == TT::Open && k.s == "(") {
      ++p_;
      CV v = lor();
      if (p_ < t_.size() && t_[p_].t == TT::Close && t_[p_].s == ")") ++p_;
      else ok_ = false;
      return v;
    }
    if (k.t == TT::Num) {
      ++p_;
      auto v = parseNumLit(k.s);
      if (!v) {
        ok_ = false;
        return {};
      }
      return *v;
    }
    if (k.t == TT::Id && (k.s == "true" || k.s == "false")) {
      ++p_;
      return mk(k.s == "true");
    }
    ok_ = false;
    return {};
  }
};
inline std::optional<CV> evalConst(const string& expr) {
  auto t = lex(expr);
  if (t.empty()) return std::nullopt;
  return Evaluator(t).run();
}
inline string cvToString(const CV& v) {
  char b[64];
  if (v.d) std::snprintf(b, sizeof b, "%.17g", v.f);
  else std::snprintf(b, sizeof b, "%lld", v.i);
  string s = b;
  if (v.d && s.find_first_of(".eEn") == string::npos) s += ".0";
  return s;
}

}  // namespace oqc
