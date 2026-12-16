// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : driver (pipeline 6 tahap, pemilihan flag gcc per arsitektur, PGO, sanitizer)
#pragma once
#include <chrono>
#include <sys/resource.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <unistd.h>

#include "codegen.hpp"

#ifndef OQ_RUNTIME_PATH
#error "definisikan OQ_RUNTIME_PATH (lihat build.sh)"
#endif
__asm__(
    ".section .rodata\n"
    ".global oq_rt_start\n"
    "oq_rt_start:\n"
    ".incbin \"" OQ_RUNTIME_PATH "\"\n"
    ".global oq_rt_end\n"
    "oq_rt_end:\n"
    ".byte 0\n"
    ".previous\n");
extern "C" const char oq_rt_start[];
extern "C" const char oq_rt_end[];

namespace oqc {

inline string runtimeText() { return string(oq_rt_start, (size_t)(oq_rt_end - oq_rt_start)); }

struct BuildOpts {
  string src, out, arch, isa, cxx, buildDir;
  bool pgo = false, noBounds = false, keep = true, emitOnly = false, asmOut = false, sanitize = false, staticLink = false,
       quiet = false, timing = false, checkOnly = false, noLto = false, verbose = false, brief = false;
  int onlyStage = 0;  // verbose: tampilkan/jalankan hanya sampai tahap ini (0 = semua)
};
struct StageTime {
  string name;
  double ms;
};
struct BuildResult {
  bool ok = false;
  string cpp, bin, log;
  vector<StageTime> times;
  Report rep;
  Diags diags;
  string archUsed, flagsUsed;
};

inline double nowMs() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline string shq(const string& s) {  // quote shell
  string o = "'";
  for (char c : s) {
    if (c == '\'') o += "'\\''";
    else o += c;
  }
  return o + "'";
}
inline int runCmd(const string& cmd, string& out) {
  out.clear();
  FILE* p = popen((cmd + " 2>&1").c_str(), "r");
  if (!p) return -1;
  char buf[4096];
  size_t n;
  while ((n = fread(buf, 1, sizeof buf, p)) > 0) out.append(buf, n);
  int st = pclose(p);
  if (WIFEXITED(st)) return WEXITSTATUS(st);
  return 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
}

inline string hostMachine() {
  struct utsname u;
  if (uname(&u) != 0) return "unknown";
  return u.machine;
}
inline string archFamily(const string& m) {
  if (m == "x86_64" || m == "amd64" || m == "x64") return "x86_64";
  if (m == "aarch64" || m == "arm64" || m == "armv8" || m == "armv9") return "arm64";
  return m;
}

// Flag gcc untuk arsitektur & ISA. isa: native | v8a | v9a (arm64) | v2 | v3 | v4 (x86_64)
inline vector<string> gccFlags(const string& arch, const string& isa, const BuildOpts& o, string& err) {
  vector<string> f = {"-std=c++20", "-O3", "-fomit-frame-pointer", "-fno-plt", "-fno-semantic-interposition", "-ffp-contract=off",
                      "-fno-math-errno", "-fstrict-aliasing", "-pipe", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections"};
  if (!o.noLto) f.push_back("-flto");
  if (o.noBounds) f.push_back("-DOQ_NO_BOUNDS");
  if (arch == "arm64") {
    if (isa.empty() || isa == "native") f.push_back("-mcpu=native");
    else if (isa == "portable") f.push_back("-march=armv8-a");
    else if (isa == "v8a") f.push_back("-march=armv8-a");
    else if (isa == "v9a") f.push_back("-march=armv9-a");
    else err = "isa '" + isa + "' is unknown for arm64 (native | v8a | v9a)";
  } else if (arch == "x86_64") {
    if (isa.empty() || isa == "native") {
      f.push_back("-march=native");
      f.push_back("-mtune=native");
    } else if (isa == "portable") f.push_back("-mtune=generic");
    else if (isa == "v2" || isa == "v3" || isa == "v4") f.push_back("-march=x86-64-" + isa);
    else err = "isa '" + isa + "' is unknown for x86_64 (native | v2 | v3 | v4)";
  } else err = "arsitektur '" + arch + "' is not supported (x86_64 | arm64)";
  if (o.staticLink) f.push_back("-static");
  return f;
}
inline const char* warnFlags() {
  return "-Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Werror=return-type -Werror=uninitialized "
         "-Werror=maybe-uninitialized -Werror=array-bounds -Werror=format -Werror=narrowing -Werror=overflow "
         "-Werror=div-by-zero -Werror=use-after-free -Werror=dangling-pointer -Werror=free-nonheap-object "
         "-Werror=mismatched-new-delete -Werror=stringop-overflow -Werror=restrict";
}

struct Frontend {
  Program P;
  Diags D;
  bool ok = false;
};

inline void headerRule(Program& P, Diags& D) {
  bool stdio = false, ios = false;
  for (auto& s : P.st)
    if (s.k == K::Include && !s.obh) {
      string k = stripSpaces(s.text);
      if (k == "#include<stdio.h>") stdio = true;
      if (k == "#include<iostream>") ios = true;
    }
  if (!stdio || !ios)
    D.err(P.mainFile, 1, "L19", "program must start with '#include<stdio.h>' and '#include<iostream>' (then 'int main:')");
}

using Say = std::function<void(const string&)>;
inline const char* ctxName(int c) { return c == 0 ? "top " : c == 1 ? "main" : "func"; }

// vo (opsional): pengamat proses untuk 'see-proces'. brief: tanpa tabel & jejak per pernyataan.
inline bool runFrontend(const string& path, Frontend& F, bool needMain = true, const Say& vo = nullptr, bool brief = false) {
  F.P.mainFile = path;
  vector<SrcLine> lines;
  vector<string> stack;
  if (!loadFile(path, lines, F.D, stack, F.P.usedFiles)) return false;
  if (vo) {
    vo("[1.1] load       " + std::to_string(lines.size()) + " non-empty source lines (comments stripped, #use expanded in place) from " +
       std::to_string(F.P.usedFiles.size()) + " file(s):\n");
    for (auto& f : F.P.usedFiles) vo("                " + f + "\n");
  }
  parseProgram(lines, F.P, F.D, needMain && !endsWith(path, ".obh"));
  if (needMain && !endsWith(path, ".obh")) headerRule(F.P, F.D);
  if (vo) {
    vo("[1.2] classify   " + std::to_string(F.P.st.size()) + " statements recognised, block structure matched (end / return end / arms)" +
       (F.D.errors() ? " -- structural errors found\n" : "\n"));
    if (!brief) {
      vo("                line  ctx   depth kind        source\n");
      for (auto& s : F.P.st) {
        char b[96];
        std::snprintf(b, sizeof b, "                %-5d %-5s %-5d %-11s ", s.line, ctxName(s.ctx), s.depth, kindName(s.k));
        string t = s.text.size() > 70 ? s.text.substr(0, 67) + "..." : s.text;
        vo(string(b) + t + "\n");
      }
    }
  }
  if (F.D.errors() == 0) bindTypes(F.P, F.D);
  if (vo) {
    vo("[1.3] types      manual type declarations bound (var + set):\n");
    int n = 0;
    for (auto& s : F.P.st)
      if (s.k == K::Var) { vo("                " + s.a + "  ->  " + (s.d.empty() ? "(unbound)" : s.d) + "   (declared line " + std::to_string(s.line) + ")\n"); ++n; }
    if (!n) vo("                (no variables)\n");
  }
  if (F.D.errors() == 0) {
    if (vo && !brief) {
      vo("[1.4] checkers   borrow checker + logic checker walk every statement; events below are REAL state changes\n"
         "                (+ declare, ~ ownership state change, > scope/block opened, < closed, ! diagnostic):\n");
      traceSink() = vo;
    } else if (vo) vo("[1.4] checkers   borrow checker + logic checker run (use without --brief for the per-statement trace)\n");
    analyze(F.P, F.D);
    traceSink() = nullptr;
  }
  F.ok = F.D.errors() == 0;
  if (vo) vo("[1.5] result     " + std::to_string(F.D.errors()) + " error(s), " + std::to_string(F.D.warnings()) + " warning(s)\n");
  return F.ok;
}

inline bool writeFile(const string& p, const string& s) {
  std::ofstream o(p, std::ios::binary);
  if (!o) return false;
  o << s;
  return (bool)o;
}

inline string stem(const string& p) { return fs::path(p).stem().string(); }

// ---------------------------------------------------------------- proses anak (run)
struct ProcResult {
  bool started = false;
  int pid = 0, code = -1, sig = 0;
  double wallMs = 0, userMs = 0, sysMs = 0;
  long maxRssKb = 0;
};
inline ProcResult runProcess(const vector<string>& argv) {
  ProcResult r;
  std::fflush(stdout);
  std::fflush(stderr);
  double t0 = nowMs();
  pid_t pid = fork();
  if (pid < 0) return r;
  if (pid == 0) {
    vector<char*> a;
    for (auto& x : argv) a.push_back(const_cast<char*>(x.c_str()));
    a.push_back(nullptr);
    execv(a[0], a.data());
    _exit(127);
  }
  r.started = true;
  r.pid = pid;
  int st = 0;
  struct rusage ru;
  std::memset(&ru, 0, sizeof ru);
  wait4(pid, &st, 0, &ru);
  r.wallMs = nowMs() - t0;
  r.userMs = ru.ru_utime.tv_sec * 1000.0 + ru.ru_utime.tv_usec / 1000.0;
  r.sysMs = ru.ru_stime.tv_sec * 1000.0 + ru.ru_stime.tv_usec / 1000.0;
  r.maxRssKb = ru.ru_maxrss;
  if (WIFEXITED(st)) r.code = WEXITSTATUS(st);
  else if (WIFSIGNALED(st)) r.sig = WTERMSIG(st);
  return r;
}

// diff baris sederhana (LCS) untuk menampilkan efek optimasi
inline vector<string> lineDiff(const vector<string>& a, const vector<string>& b) {
  vector<string> out;
  size_t n = a.size(), m = b.size();
  if (n * m > 4000000) { out.push_back("(program too large to diff)"); return out; }
  vector<vector<int>> L(n + 1, vector<int>(m + 1, 0));
  for (size_t i = n; i-- > 0;)
    for (size_t j = m; j-- > 0;) L[i][j] = a[i] == b[j] ? L[i + 1][j + 1] + 1 : std::max(L[i + 1][j], L[i][j + 1]);
  size_t i = 0, j = 0;
  while (i < n && j < m) {
    if (a[i] == b[j]) { ++i; ++j; }
    else if (L[i + 1][j] >= L[i][j + 1]) out.push_back("- " + a[i++]);
    else out.push_back("+ " + b[j++]);
  }
  while (i < n) out.push_back("- " + a[i++]);
  while (j < m) out.push_back("+ " + b[j++]);
  return out;
}
inline vector<string> splitLines(const string& s) {
  vector<string> v;
  std::istringstream is(s);
  string l;
  while (std::getline(is, l)) v.push_back(l);
  return v;
}

inline BuildResult build(const BuildOpts& o0) {
  BuildOpts o = o0;
  BuildResult r;
  auto say = [&](const string& s) {
    if (!o.quiet) std::fprintf(stderr, "%s\n", s.c_str());
  };
  auto showing = [&](int n) { return o.verbose && (o.onlyStage == 0 || o.onlyStage == n); };
  auto V = [&](int n, const string& s) {
    if (showing(n)) {
      std::fputs(s.c_str(), stdout);
      std::fflush(stdout);
    }
  };
  auto banner = [&](int n, const string& title) {
    V(n, "\n==============================================================\n STAGE " + std::to_string(n) + "/6   " + title +
             "\n==============================================================\n");
  };
  auto stage = [&](int n, const string& what, double t0) {
    double dt = nowMs() - t0;
    r.times.push_back({what, dt});
    char b[256];
    std::snprintf(b, sizeof b, "[CLLM %d/6] %-44s ok  (%.1f ms)", n, what.c_str(), dt);
    say(b);
    char c[128];
    std::snprintf(c, sizeof c, "[done] stage %d finished in %.1f ms\n", n, dt);
    V(n, c);
  };
  auto stopHere = [&](int n) { return o.verbose && o.onlyStage == n; };
  string host = archFamily(hostMachine());
  string arch = o.arch.empty() ? host : archFamily(o.arch);
  r.archUsed = arch;
  string cxx = o.cxx.empty() ? "g++" : o.cxx;
  if (arch != host && o.cxx.empty()) {
    r.log = "target " + arch + " differs from host " + host + ": beri --cxx <cross-g++> (mis. aarch64-linux-gnu-g++)";
    return r;
  }
  string err;
  auto flags = gccFlags(arch, o.isa, o, err);
  if (!err.empty()) { r.log = err; return r; }
  string name = stem(o.src);
  string bdir = o.buildDir.empty() ? (fs::path(o.src).parent_path() / ".quaO-build" / name).string() : o.buildDir;
  std::error_code ec;
  fs::create_directories(bdir, ec);

  // ---- tahap 1: periksa seluruh source
  double t0 = nowMs();
  banner(1, "check source: load, classify, bind types, borrow checker, logic checker");
  Frontend F;
  Say vo;
  if (showing(1)) vo = [&](const string& s) { std::fputs(s.c_str(), stdout); };
  runFrontend(o.src, F, true, vo, o.brief);
  r.diags = F.D;
  if (F.D.errors()) {
    F.D.print();
    r.log = std::to_string(F.D.errors()) + " error(s) in stage 1 (source check)";
    V(1, "[FAILED] compilation stops here: " + std::to_string(F.D.errors()) + " error(s) in stage 1\n");
    return r;
  }
  if (!o.quiet && F.D.warnings()) F.D.print();
  stage(1, "check source (borrow + logic checker)", t0);
  if (o.checkOnly || stopHere(1)) { r.ok = true; return r; }

  // ---- tahap 2: konstruksi C++ dari setiap keyword
  t0 = nowMs();
  banner(2, "construct C++ : every OQ statement becomes C++ (with #line back to the .obq source)");
  string cpp0;
  {
    Report tmp;
    Gen g(F.P, tmp);
    cpp0 = g.run();
  }
  if (showing(2)) {
    auto ls = splitLines(cpp0);
    std::map<string, string> srcText;
    for (auto& s : F.P.st) srcText[s.file + ":" + std::to_string(s.line)] = s.text;
    V(2, "[2.1] prelude    generated file starts with the runtime include and your #include lines:\n");
    size_t k = 0;
    for (; k < ls.size() && !startsWith(ls[k], "#line"); ++k) V(2, "                " + ls[k] + "\n");
    V(2, "[2.2] translate  statement by statement  (OQ source  =>  generated C++):\n");
    if (!o.brief) {
      string curKey;
      for (; k < ls.size(); ++k) {
        std::smatch m;
        if (rx(ls[k], R"X(^#line\s+(\d+)\s+"(.*)"$)X", m)) {
          curKey = m[2].str() + ":" + m[1].str();
          string t = srcText.count(curKey) ? srcText[curKey] : "";
          V(2, "        L" + m[1].str() + "  " + t + "\n");
        } else if (!trim(ls[k]).empty()) V(2, "                =>  " + ls[k] + "\n");
      }
    } else V(2, "                (" + std::to_string(ls.size()) + " lines generated; omit --brief to list each statement)\n");
    V(2, "[2.3] note       functions are hoisted above main as 'static inline'; main is emitted last.\n");
  }
  stage(2, "construct C++ from keywords", t0);
  if (stopHere(2)) { r.ok = true; return r; }

  // ---- tahap 3: pasang runtime
  t0 = nowMs();
  banner(3, "install the Objective-Quartz runtime next to the generated C++");
  string rtPath = (fs::path(bdir) / "objq_runtime.hpp").string();
  string rt = runtimeText();
  if (!writeFile(rtPath, rt)) { r.log = "could not write the runtime to " + rtPath; return r; }
  string cppPath = (fs::path(bdir) / (name + ".cpp")).string();
  if (!writeFile(cppPath, cpp0)) { r.log = "could not write " + cppPath; return r; }
  if (showing(3)) {
    V(3, "[3.1] runtime    embedded inside the quaO binary (.incbin); written to " + rtPath + " (" + std::to_string(rt.size()) +
             " bytes, " + std::to_string(splitLines(rt).size()) + " lines)\n");
    V(3, "[3.2] contents   print/input (single fwrite, to_chars), Array<T> + bounds checks, Buf<T> (RAII), check/fail (cold path),\n"
         "                Matrix (cache-blocked), Rng (xoshiro256**), ksum (Neumaier), near, bench timer\n");
    V(3, "[3.3] generated  C++ written to " + cppPath + " (" + std::to_string(cpp0.size()) + " bytes)\n");
  }
  stage(3, "install Objective-Quartz runtime", t0);
  if (stopHere(3)) { r.ok = true; return r; }

  // ---- tahap 4: verifikasi C++ (sintaks, variabel, tipe)
  t0 = nowMs();
  banner(4, "verify the generated C++ (syntax, variables, types) before optimising");
  string out;
  string verify = cxx + " -std=c++20 -fsyntax-only " + warnFlags() + " -I" + shq(bdir) + " " + shq(cppPath);
  V(4, "[4.1] command    " + verify + "\n");
  int vrc = runCmd(verify, out);
  V(4, "[4.2] result     exit code " + std::to_string(vrc) + (vrc == 0 ? " (valid C++)\n" : " (rejected)\n"));
  if (showing(4) && !trim(out).empty()) V(4, "[4.3] compiler output:\n" + out);
  if (vrc != 0) {
    r.log = "C++ verification failed:\n" + out;
    return r;
  }
  stage(4, "verify C++ (syntax/variables/types)", t0);
  if (stopHere(4)) { r.ok = true; return r; }

  // ---- tahap 5: sempurnakan + optimasi sampai konvergen, regenerasi, verifikasi ulang
  t0 = nowMs();
  banner(5, "optimise to a fixed point, regenerate, verify again");
  if (showing(5)) {
    V(5, "[5.1] passes     S01 constant folding, S02 merge consecutive literal prints, S03 std::endl -> '\\n'; repeated until nothing changes (max 500)\n");
    V(5, "[5.2] trace      (every line is a real rewrite performed on the program)\n");
    if (o.brief) V(5, "                (omit --brief to see each rewrite)\n");
    else traceSink() = [&](const string& s) { std::fputs(s.c_str(), stdout); };
  }
  optimize(F.P, r.rep);
  traceSink() = nullptr;
  Gen g(F.P, r.rep);
  string cpp = g.run();
  if (!writeFile(cppPath, cpp)) { r.log = "could not write " + cppPath; return r; }
  if (showing(5)) {
    auto strip = [](const string& c) {
      vector<string> v;
      for (auto& l : splitLines(c))
        if (!startsWith(l, "#line")) v.push_back(l);
      return v;
    };
    auto d = lineDiff(strip(cpp0), strip(cpp));
    V(5, "[5.3] effect     " + std::to_string(r.rep.iterations) + " iteration(s): folded=" + std::to_string(r.rep.folded) +
             " merged=" + std::to_string(r.rep.merged) + " endl=" + std::to_string(r.rep.endl) + " always_inline=" + std::to_string(r.rep.smallFuncs) + "\n");
    if (d.empty()) V(5, "[5.4] diff       generated C++ unchanged (nothing left to optimise at this level)\n");
    else {
      V(5, "[5.4] diff       generated C++ before (-) vs after (+) optimisation:\n");
      for (auto& l : d) V(5, "                " + l + "\n");
    }
  }
  vrc = runCmd(verify, out);
  V(5, "[5.5] re-verify  " + string(vrc == 0 ? "optimised C++ is valid (exit 0)\n" : "FAILED\n"));
  if (vrc != 0) {
    r.log = "C++ verification after optimisation failed (optimizer bug):\n" + out;
    return r;
  }
  {
    char b[200];
    std::snprintf(b, sizeof b, "optimise (%d iterations, fold=%d merge=%d endl=%d inline=%d)", r.rep.iterations, r.rep.folded, r.rep.merged,
                  r.rep.endl, r.rep.smallFuncs);
    stage(5, b, t0);
  }
  r.cpp = cpp;
  if (o.emitOnly) { r.ok = true; r.log = cppPath; return r; }
  if (stopHere(5)) { r.ok = true; return r; }

  // ---- tahap 6: gcc, flag sesuai arsitektur
  t0 = nowMs();
  banner(6, "machine code: gcc with flags chosen for the target architecture");
  string bin = o.out.empty() ? (fs::path(o.src).parent_path() / name).string() : o.out;
  if (fs::path(bin).is_relative() && bin.find('/') == string::npos) bin = "./" + bin;
  string fl;
  for (auto& x : flags) fl += " " + shq(x);
  V(6, "[6.1] target     host=" + host + " (uname -m = " + hostMachine() + "), target=" + arch + ", isa=" + (o.isa.empty() ? "native" : o.isa) +
           ", compiler=" + cxx + "\n");
  if (o.asmOut) {
    string asmPath = o.out.empty() ? (fs::path(o.src).parent_path() / (name + ".s")).string() : o.out;
    string cmd = cxx + " -S -fno-lto " + fl + " " + warnFlags() + " -I" + shq(bdir) + " -o " + shq(asmPath) + " " + shq(cppPath);
    if (runCmd(cmd, out) != 0) { r.log = "gcc -S failed:\n" + out; return r; }
    r.bin = asmPath;
    r.ok = true;
    stage(6, ("assembly (" + arch + ")").c_str(), t0);
    return r;
  }
  if (o.sanitize) {
    fl = " -std=c++20 -O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=undefined";
    if (o.noBounds) fl += " -DOQ_NO_BOUNDS";
  }
  string cmd;
  if (o.pgo && !o.sanitize) {
    string pdir = (fs::path(bdir) / "pgo").string();
    fs::remove_all(pdir, ec);
    fs::create_directories(pdir, ec);
    string inst = cxx + fl + " -fprofile-generate -fprofile-dir=" + shq(pdir) + " " + warnFlags() + " -I" + shq(bdir) + " -o " + shq(bin) + " " + shq(cppPath);
    V(6, "[6.2] PGO pass 1 (instrumented build): " + inst + "\n");
    if (runCmd(inst, out) != 0) { r.log = "PGO stage 1 (instrumented build) failed:\n" + out; return r; }
    string runOut;
    int rc = runCmd("timeout 120 " + shq(bin) + " < /dev/null > /dev/null", runOut);
    V(6, "[6.3] PGO training run exit code " + std::to_string(rc) + "\n");
    if (rc != 0) say("[PGO] program exited with code " + std::to_string(rc) + " during the training run (the profile is still used if present)");
    cmd = cxx + fl + " -fprofile-use -fprofile-correction -Wno-missing-profile -fprofile-dir=" + shq(pdir) + " " + warnFlags() + " -I" + shq(bdir) + " -o " + shq(bin) + " " + shq(cppPath);
  } else {
    cmd = cxx + fl + " " + warnFlags() + " -I" + shq(bdir) + " -o " + shq(bin) + " " + shq(cppPath);
  }
  V(6, "[6.4] command    " + cmd + "\n");
  double tg = nowMs();
  int grc = runCmd(cmd, out);
  V(6, "[6.5] gcc        exit code " + std::to_string(grc) + ", took " + std::to_string((int)(nowMs() - tg)) + " ms\n");
  if (showing(6) && !trim(out).empty()) V(6, "[6.6] gcc output:\n" + out);
  if (grc != 0) { r.log = "gcc failed:\n" + out; return r; }
  if (!out.empty() && !o.quiet) std::fputs(out.c_str(), stderr);
  r.bin = bin;
  r.flagsUsed = fl;
  r.ok = true;
  if (showing(6)) {
    std::error_code e2;
    auto sz = fs::file_size(bin, e2);
    V(6, "[6.7] binary     " + bin + "  (" + (e2 ? string("?") : std::to_string((uintmax_t)sz)) + " bytes)\n");
  }
  stage(6, ("gcc " + arch + (o.pgo ? " +PGO" : "") + (o.sanitize ? " +sanitizer" : "")).c_str(), t0);
  return r;
}

}  // namespace oqc
