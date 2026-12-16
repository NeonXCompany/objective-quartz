// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM  -  quaO & qua
// Compiler: Objective-Quartz (.obq) -> C++20 -> gcc -> binary native (x86_64 / ARM64 v8a v9a)
#include <iostream>

#include "driver.hpp"
#include "rules.hpp"
#include "shared.hpp"

using namespace oqc;

static const char* kVersion = "Objective-Quartz 1.1.0 (compiler CLLM)";

struct Cmd {
  const char* name;
  const char* usage;
  const char* desc;
  std::function<int(vector<string>&)> fn;
};
static vector<Cmd>& commands();

// ------------------------------------------------------------- opsi umum
static bool parseBuild(vector<string>& a, BuildOpts& o, vector<string>& rest) {
  for (size_t i = 0; i < a.size(); ++i) {
    const string& x = a[i];
    auto need = [&](string& dst) {
      if (i + 1 >= a.size()) { std::fprintf(stderr, "option %s needs a value\n", x.c_str()); return false; }
      dst = a[++i];
      return true;
    };
    if (x == "-o") { if (!need(o.out)) return false; }
    else if (x == "--arch") { if (!need(o.arch)) return false; }
    else if (x == "--isa") { if (!need(o.isa)) return false; }
    else if (x == "--cxx") { if (!need(o.cxx)) return false; }
    else if (x == "--pgo") o.pgo = true;
    else if (x == "--unsafe-fast") o.noBounds = true;
    else if (x == "--no-lto") o.noLto = true;
    else if (x == "--static") o.staticLink = true;
    else if (x == "-q") o.quiet = true;
    else if (x == "--") { for (size_t j = i + 1; j < a.size(); ++j) rest.push_back(a[j]); break; }
    else if (startsWith(x, "-") && x.size() > 1) { std::fprintf(stderr, "unknown option: %s\n", x.c_str()); return false; }
    else if (o.src.empty()) o.src = x;
    else rest.push_back(x);
  }
  return true;
}
static bool needSrc(const BuildOpts& o) {
  if (o.src.empty()) { std::fprintf(stderr, "an .obq file name is required\n"); return false; }
  if (!fs::exists(o.src)) { std::fprintf(stderr, "file not found: %s\n", o.src.c_str()); return false; }
  return true;
}
static string slurp(const string& p) {
  std::ifstream in(p, std::ios::binary);
  std::stringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// --------------------------------------------------------------- perintah
static int cmdCompile(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  if (!o.quiet) std::fprintf(stderr, "done -> %s\n", r.bin.c_str());
  std::printf("%s\n", r.bin.c_str());
  return 0;
}
static int cmdRun(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  if (o.out.empty()) {
    fs::path d = fs::path(o.src).parent_path() / ".quaO-build" / stem(o.src);
    std::error_code ec;
    fs::create_directories(d, ec);
    o.out = (d / (stem(o.src) + ".bin")).string();
  }
  o.quiet = true;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  string cmd = shq(fs::absolute(r.bin).string());
  for (auto& x : rest) cmd += " " + shq(x);
  std::fflush(stdout);
  int st = std::system(cmd.c_str());
  return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}
static int cmdCheck(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  Frontend F;
  runFrontend(o.src, F);
  F.D.print();
  std::fprintf(stderr, "%d error, %d warning\n", F.D.errors(), F.D.warnings());
  return F.D.errors() ? 1 : 0;
}
static int cmdEmit(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  o.emitOnly = true;
  o.quiet = true;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  std::fputs(r.cpp.c_str(), stdout);
  return 0;
}
static int cmdAsm(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  o.asmOut = true;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  std::printf("%s\n", r.bin.c_str());
  return 0;
}
static int cmdMake(vector<string>& a) {
  if (a.empty()) { std::fprintf(stderr, "usage: qua make file.Qmake [target]\n"); return 2; }
  string file = a[0], want = a.size() > 1 ? a[1] : "";
  if (!fs::exists(file)) { std::fprintf(stderr, "not found: %s\n", file.c_str()); return 2; }
  std::ifstream in(file);
  string line, outDir = ".", globalFlags, def;
  struct T {
    string name, src, flags;
  };
  vector<T> targets;
  int no = 0;
  while (std::getline(in, line)) {
    ++no;
    bool blk = false;
    line = trim(stripComments(line, blk));
    if (!line.empty() && line[0] == '#') line.clear();
    if (line.empty()) continue;
    std::smatch m;
    if (rx(line, R"(^out\s*:\s*(.+)$)", m)) outDir = trim(m[1].str());
    else if (rx(line, R"(^flags\s*:\s*(.*)$)", m)) globalFlags = trim(m[1].str());
    else if (rx(line, R"(^default\s*:\s*(\S+)$)", m)) def = m[1].str();
    else if (rx(line, R"(^target\s+(\w+)\s*:\s*(\S+)\s*(.*)$)", m)) targets.push_back({m[1].str(), m[2].str(), trim(m[3].str())});
    else { std::fprintf(stderr, "%s:%d: invalid .Qmake syntax: %s\n", file.c_str(), no, line.c_str()); return 2; }
  }
  if (targets.empty()) { std::fprintf(stderr, "%s: no targets\n", file.c_str()); return 2; }
  if (want.empty()) want = def;
  fs::path base = fs::path(file).parent_path();
  int fails = 0, built = 0;
  for (auto& t : targets) {
    if (!want.empty() && t.name != want) continue;
    vector<string> args;
    std::istringstream fl(globalFlags + " " + t.flags);
    string w;
    while (fl >> w) args.push_back(w);
    fs::path od = fs::path(outDir).is_absolute() ? fs::path(outDir) : base / outDir;
    std::error_code ec;
    fs::create_directories(od, ec);
    args.push_back("-o");
    args.push_back((od / t.name).string());
    args.push_back((base / t.src).string());
    std::fprintf(stderr, "== target %s\n", t.name.c_str());
    vector<string> aa = args;
    if (cmdCompile(aa) != 0) ++fails;
    else ++built;
  }
  if (built + fails == 0) { std::fprintf(stderr, "target '%s' does not exist\n", want.c_str()); return 2; }
  std::fprintf(stderr, "%d target(s) built, %d failed\n", built, fails);
  return fails ? 1 : 0;
}

static vector<string> globDir(const string& dir, const string& ext) {
  vector<string> v;
  std::error_code ec;
  if (!fs::exists(dir, ec)) return v;
  for (auto& e : fs::directory_iterator(dir, ec))
    if (e.path().extension() == ext) v.push_back(e.path().string());
  std::sort(v.begin(), v.end());
  return v;
}
static int cmdTest(vector<string>& a) {
  string dir = a.empty() ? "tests" : a[0];
  int pass = 0, fail = 0;
  for (auto& f : globDir(dir + "/pass", ".obq")) {
    string base = f.substr(0, f.size() - 4);
    BuildOpts o;
    o.src = f;
    o.quiet = true;
    o.noLto = true;  // tes cepat
    fs::path bd = fs::path(f).parent_path() / ".quaO-build";
    o.out = (bd / (stem(f) + ".bin")).string();
    std::error_code ec;
    fs::create_directories(bd, ec);
    auto r = build(o);
    if (!r.ok) { std::printf("FAIL  pass/%s: does not compile\n%s\n", stem(f).c_str(), r.log.c_str()); ++fail; continue; }
    string out, in = fs::exists(base + ".in") ? " < " + shq(base + ".in") : " < /dev/null";
    int rc = runCmd("timeout 60 " + shq(fs::absolute(r.bin).string()) + in, out);
    out = replaceAll(out, "Aborted (core dumped)\n", "");  // pesan dari shell, bukan dari program
    out = replaceAll(out, "Aborted\n", "");
    // stderr ikut tertangkap oleh runCmd; bandingkan hanya jika tidak ada bench
    string exp = fs::exists(base + ".expected") ? slurp(base + ".expected") : "";
    int wantRc = 0;
    if (fs::exists(base + ".rc")) wantRc = std::atoi(slurp(base + ".rc").c_str());
    if (out == exp && rc == wantRc) { std::printf("PASS  pass/%s\n", stem(f).c_str()); ++pass; }
    else {
      std::printf("FAIL  pass/%s (rc=%d, expected %d)\n--- expected\n%s--- got\n%s\n", stem(f).c_str(), rc, wantRc, exp.c_str(), out.c_str());
      ++fail;
    }
  }
  for (auto& f : globDir(dir + "/fail", ".obq")) {
    string src = slurp(f);
    std::smatch m;
    vector<string> want;
    std::istringstream is(src);
    string ln;
    while (std::getline(is, ln))
      if (std::regex_search(ln, m, R(R"(expect:\s*([A-Z0-9\- ]+))"))) {
        std::istringstream cs(m[1].str());
        string c;
        while (cs >> c) want.push_back(c);
        break;
      }
    Frontend F;
    runFrontend(f, F);
    bool ok = F.D.errors() > 0 && !want.empty();
    string missing;
    for (auto& c : want)
      if (!F.D.has(c)) { ok = false; missing += c + " "; }
    if (ok) { std::printf("PASS  fail/%s  (rejected: %s)\n", stem(f).c_str(), want.front().c_str()); ++pass; }
    else {
      std::printf("FAIL  fail/%s: expected rejection with [%s], got:\n", stem(f).c_str(), missing.empty() ? "?" : missing.c_str());
      F.D.print(stdout);
      ++fail;
    }
  }
  for (auto& f : globDir(dir + "/rt", ".cpp")) {  // runtime unit tests: plain C++ programs that include the runtime
    string base = f.substr(0, f.size() - 4);
    fs::path td = fs::temp_directory_path() / "quaO_rt_test";
    std::error_code ec;
    fs::create_directories(td, ec);
    writeFile((td / "objq_runtime.hpp").string(), runtimeText());
    string bin = (td / stem(f)).string(), out;
    if (runCmd("g++ -std=c++20 -O2 -ffp-contract=off -I" + shq(td.string()) + " -o " + shq(bin) + " " + shq(f), out) != 0) {
      std::printf("FAIL  rt/%s: does not compile\n%s\n", stem(f).c_str(), out.c_str());
      ++fail;
      continue;
    }
    string in = fs::exists(base + ".in") ? " < " + shq(base + ".in") : " < /dev/null";
    int rc = runCmd(shq(bin) + in, out);
    string exp = fs::exists(base + ".expected") ? slurp(base + ".expected") : "";
    if (rc == 0 && out == exp) { std::printf("PASS  rt/%s\n", stem(f).c_str()); ++pass; }
    else { std::printf("FAIL  rt/%s (rc=%d)\n--- expected\n%s--- got\n%s\n", stem(f).c_str(), rc, exp.c_str(), out.c_str()); ++fail; }
  }
  for (auto& f : globDir(dir + "/shared", ".obh")) {  // shared libraries: build the .so, link C and C++ programs against it, compare output
    string base = f.substr(0, f.size() - 4), name;
    for (char c : stem(f)) name += (char)(c == '_' ? '-' : std::tolower((unsigned char)c));
    fs::path td = fs::temp_directory_path() / "quaO_shared_test" / stem(f);
    std::error_code ec;
    fs::remove_all(td, ec);
    SharedOpts so;
    so.src = f;
    so.outDir = td.string();
    so.quiet = true;
    so.noLto = true;
    auto r = sharedCompile(so);
    if (!r.ok) { std::printf("FAIL  shared/%s: %s\n", stem(f).c_str(), r.log.c_str()); ++fail; continue; }
    string all, out;
    bool ok = true;
    string link = " -I" + shq(td.string()) + " -L" + shq(td.string()) + " -l" + name + " -Wl,-rpath," + shq(td.string());
    for (int lang = 0; lang < 2 && ok; ++lang) {
      string srcf = lang == 0 ? base + ".cpp" : base + "_c.c";
      if (!fs::exists(srcf)) continue;
      string bin = (td / (lang == 0 ? "t_cpp" : "t_c")).string();
      string cc = lang == 0 ? "g++ -std=c++20 " : "gcc -std=c11 ";
      if (runCmd(cc + shq(srcf) + link + " -o " + shq(bin), out) != 0) { std::printf("FAIL  shared/%s: harness does not compile\n%s\n", stem(f).c_str(), out.c_str()); ok = false; break; }
      if (runCmd(shq(bin), out) != 0) { std::printf("FAIL  shared/%s: harness exited with an error\n%s\n", stem(f).c_str(), out.c_str()); ok = false; break; }
      all += out;
    }
    if (!ok) { ++fail; continue; }
    string exp = fs::exists(base + ".expected") ? slurp(base + ".expected") : "";
    if (all == exp) { std::printf("PASS  shared/%s  (%zu exported functions, used from C++ and C)\n", stem(f).c_str(), r.fnNames.size()); ++pass; }
    else { std::printf("FAIL  shared/%s\n--- expected\n%s--- got\n%s\n", stem(f).c_str(), exp.c_str(), all.c_str()); ++fail; }
  }
  for (auto& f : globDir(dir + "/shared-fail", ".obh")) {  // export rules X01..X04
    string src = slurp(f);
    std::smatch m;
    string want;
    if (std::regex_search(src, m, R(R"(expect:\s*([A-Z0-9\-]+))"))) want = m[1].str();
    Frontend F;
    runFrontend(f, F, false);
    if (F.D.errors() == 0) checkExports(F.P, F.D);
    if (F.D.errors() > 0 && F.D.has(want)) { std::printf("PASS  shared-fail/%s  (rejected: %s)\n", stem(f).c_str(), want.c_str()); ++pass; }
    else { std::printf("FAIL  shared-fail/%s: expected rejection with [%s], got:\n", stem(f).c_str(), want.c_str()); F.D.print(stdout); ++fail; }
  }
  for (auto& f : globDir(dir + "/warn", ".obq")) {  // harus lolos kompilasi, tapi menghasilkan peringatan dengan kode yang diharapkan
    string src = slurp(f);
    std::smatch m;
    string want;
    if (std::regex_search(src, m, R(R"(expect:\s*([A-Z0-9\-]+))"))) want = m[1].str();
    Frontend F;
    runFrontend(f, F);
    bool ok = F.D.errors() == 0 && F.D.has(want);
    if (ok) { std::printf("PASS  warn/%s  (warning: %s)\n", stem(f).c_str(), want.c_str()); ++pass; }
    else { std::printf("FAIL  warn/%s: expected to compile with warning [%s]\n", stem(f).c_str(), want.c_str()); F.D.print(stdout); ++fail; }
  }
  std::printf("\n%d passed, %d failed\n", pass, fail);
  return fail ? 1 : 0;
}

static double timeRun(const string& bin, string& out, int reps) {
  double best = 1e18;
  for (int i = 0; i < reps; ++i) {
    double t0 = nowMs();
    int rc = runCmd(shq(bin) + " < /dev/null", out);
    double dt = nowMs() - t0;
    if (rc != 0) return -1;
    best = std::min(best, dt);
  }
  return best;
}
static int cmdBench(vector<string>& a) {
  string dir = a.empty() ? "bench" : a[0];
  auto files = globDir(dir, ".obq");
  if (files.empty()) { std::fprintf(stderr, "no *.obq files in %s\n", dir.c_str()); return 2; }
  std::printf("%-12s %12s %12s %12s %10s %10s  %s\n", "program", "g++ -O2 ms", "g++ -O3nat", "Obj-Quartz", "vs -O2", "vs -O3nat", "output");
  string host = archFamily(hostMachine());
  int bad = 0;
  for (auto& f : files) {
    string base = f.substr(0, f.size() - 4), cpp = base + ".cpp";
    fs::path bd = fs::path(f).parent_path() / ".quaO-build";
    std::error_code ec;
    fs::create_directories(bd, ec);
    BuildOpts o;
    o.src = f;
    o.quiet = true;
    o.out = (bd / (stem(f) + ".oq")).string();
    auto r = build(o);
    if (!r.ok) { std::printf("%-12s COMPILE FAILED\n%s\n", stem(f).c_str(), r.log.c_str()); ++bad; continue; }
    string o2 = (bd / (stem(f) + ".o2")).string(), o3 = (bd / (stem(f) + ".o3")).string(), out;
    string nat = host == "arm64" ? "-mcpu=native" : "-march=native";
    if (!fs::exists(cpp)) { std::printf("%-12s (missing %s)\n", stem(f).c_str(), cpp.c_str()); continue; }
    if (runCmd("g++ -std=c++20 -O2 -ffp-contract=off -o " + shq(o2) + " " + shq(cpp), out) != 0) { std::printf("g++ -O2 failed\n%s\n", out.c_str()); ++bad; continue; }
    if (runCmd("g++ -std=c++20 -O3 " + nat + " -ffp-contract=off -o " + shq(o3) + " " + shq(cpp), out) != 0) { std::printf("g++ -O3 failed\n%s\n", out.c_str()); ++bad; continue; }
    string out2, out3, outq;
    double t2 = timeRun(fs::absolute(o2).string(), out2, 5), t3 = timeRun(fs::absolute(o3).string(), out3, 5),
           tq = timeRun(fs::absolute(r.bin).string(), outq, 5);
    bool same = out2 == outq && out3 == outq;
    if (!same) ++bad;
    std::printf("%-12s %12.1f %12.1f %12.1f %9.2fx %9.2fx  %s\n", stem(f).c_str(), t2, t3, tq, t2 / tq, t3 / tq, same ? "identical" : "DIFFERENT");
  }
  return bad ? 1 : 0;
}

static int cmdVerify(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  o.sanitize = true;
  fs::path d = fs::path(o.src).parent_path() / ".quaO-build" / stem(o.src);
  std::error_code ec;
  fs::create_directories(d, ec);
  o.out = (d / (stem(o.src) + ".san")).string();
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  string out;
  int rc = runCmd("ASAN_OPTIONS=detect_leaks=1:abort_on_error=0 timeout 120 " + shq(fs::absolute(r.bin).string()) + " < /dev/null", out);
  std::fputs(out.c_str(), stdout);
  bool leakUnsupported = out.find("LeakSanitizer has encountered a fatal error") != string::npos ||
                         out.find("LeakSanitizer does not work under ptrace") != string::npos;
  if (rc == 0) { std::fprintf(stderr, "verify: clean (ASan + UBSan + LeakSanitizer): no leaks / overflows / UB\n"); return 0; }
  if (leakUnsupported) std::fprintf(stderr, "verify: LeakSanitizer cannot run in this environment (ptrace restricted) - ASan/UBSan are still active\n");
  std::fprintf(stderr, "verify: FAILED (code %d)\n", rc);
  return 1;
}

static int cmdVersion(vector<string>&) {
  std::printf("%s\ncompiler: CLLM (6 stages)  runtime: objq_runtime  backend: gcc C++20\n", kVersion);
  return 0;
}
static int cmdArch(vector<string>&) {
  string m = hostMachine();
  std::printf("host: %s (family: %s)\n", m.c_str(), archFamily(m).c_str());
  std::printf("supported targets: x86_64 [isa: native v2 v3 v4]   arm64 [isa: native v8a v9a]\n");
  std::printf("cross-compile: pass --arch <target> --cxx <cross g++>\n");
  return 0;
}
static int cmdFlags(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest)) return 2;
  string arch = o.arch.empty() ? archFamily(hostMachine()) : archFamily(o.arch), err;
  auto f = gccFlags(arch, o.isa, o, err);
  if (!err.empty()) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
  std::printf("architecture: %s\n", arch.c_str());
  for (auto& x : f) std::printf("  %s\n", x.c_str());
  std::printf("warnings promoted to errors:\n  %s\n", warnFlags());
  return 0;
}
static int cmdDoctor(vector<string>&) {
  string out;
  int bad = 0;
  auto line = [&](const string& what, bool ok, const string& note = "") {
    std::printf("[%s] %s%s%s\n", ok ? " ok " : "FAIL", what.c_str(), note.empty() ? "" : "  - ", note.c_str());
    if (!ok) ++bad;
  };
  bool g = runCmd("g++ -dumpfullversion", out) == 0;
  line("g++ found", g, g ? trim(out) : "install g++ (>= 11)");
  if (g) line("g++ >= 11 (full C++20, floating-point to_chars)", std::atoi(out.c_str()) >= 11, trim(out));
  line("host architecture", true, hostMachine());
  string tmp = (fs::temp_directory_path() / "quaO_doctor").string();
  std::error_code ec;
  fs::create_directories(tmp, ec);
  writeFile(tmp + "/objq_runtime.hpp", runtimeText());
  writeFile(tmp + "/t.cpp", "#include \"objq_runtime.hpp\"\nint main(){ oq::print_nl(1, 2.5, \"x\"); return 0; }\n");
  line("Objective-Quartz runtime compiles", runCmd("g++ -std=c++20 -O1 -I" + shq(tmp) + " -o " + shq(tmp + "/t") + " " + shq(tmp + "/t.cpp"), out) == 0, out.substr(0, 200));
  line("LTO (-flto)", runCmd("g++ -std=c++20 -flto -O2 -I" + shq(tmp) + " -o " + shq(tmp + "/t2") + " " + shq(tmp + "/t.cpp"), out) == 0, out.substr(0, 200));
  line("AddressSanitizer (for 'verify')", runCmd("g++ -std=c++20 -fsanitize=address,undefined -I" + shq(tmp) + " -o " + shq(tmp + "/t3") + " " + shq(tmp + "/t.cpp"), out) == 0, out.substr(0, 200));
  line("PGO (-fprofile-generate)", runCmd("g++ -std=c++20 -fprofile-generate -I" + shq(tmp) + " -o " + shq(tmp + "/t4") + " " + shq(tmp + "/t.cpp"), out) == 0, out.substr(0, 200));
  string xc = archFamily(hostMachine()) == "x86_64" ? "aarch64-linux-gnu-g++" : "x86_64-linux-gnu-g++";
  bool cross = runCmd("which " + xc, out) == 0;
  std::printf("[info] cross-compiler %s: %s\n", xc.c_str(), cross ? "present" : "absent (optional)");
  bool qemu = runCmd("which qemu-aarch64 qemu-x86_64", out) == 0;
  std::printf("[info] qemu-user: %s\n", qemu ? "present" : "absent (optional)");
  fs::remove_all(tmp, ec);
  return bad ? 1 : 0;
}

static void printRules(const char* cat) {
  int n = 0;
  for (auto& r : allRules())
    if (!cat || string(r.cat) == cat) {
      std::printf("%-4s %s\n", r.id, r.text);
      ++n;
    }
  std::printf("-- %d rules\n", n);
}
static int cmdRules(vector<string>&) { printRules(nullptr); return 0; }
static int cmdRulesMem(vector<string>&) { printRules("mem"); return 0; }
static int cmdRulesLogic(vector<string>&) { printRules("logic"); return 0; }
static int cmdRulesSpeed(vector<string>&) { printRules("speed"); return 0; }
static int cmdExplain(vector<string>& a) {
  if (a.empty()) { std::fprintf(stderr, "usage: quaO explain M02\n"); return 2; }
  string id = a[0];
  std::transform(id.begin(), id.end(), id.begin(), ::toupper);
  for (auto& r : allRules())
    if (id == r.id) {
      std::printf("%s [%s]\n  %s\n  rejected example : %s\n  fix              : %s\n", r.id, r.cat, r.text, r.bad, r.how);
      return 0;
    }
  std::fprintf(stderr, "rule %s does not exist (see: quaO rules)\n", id.c_str());
  return 1;
}
static int cmdKeywords(vector<string>&) {
  std::printf("Core keywords (specification):\n  printf/n print/n write var set func if else elseif when while for syscall cin\n"
              "  #include<> true false std:: delete void i64 i32 const consterpx(constexpr) bitand bitor xor compl and_eq or_eq xor_eq\n"
              "  unsigned signed input volatile #use(file.obh)\n"
              "Additional keywords (10):\n  loop repeat range stop next check bench unreachable own move\n"
              "Every C++ keyword also works (passed through to gcc as is).\n");
  return 0;
}
static int cmdTypes(vector<string>&) {
  std::printf("Data types (must be declared manually: var x = value  then  set(x == type) = true)\n"
              "  int     -> int            float   -> float\n"
              "  number  -> double         strings -> std::string\n"
              "  array   -> oq::Array<T> (filled from a literal [1,2,3]; indexing is bounds-checked)\n"
              "  i8 i16 i32 i64 u8 u16 u32 u64 f32 f64 bool char  (runtime aliases)\n"
              "  any C++ type (e.g. i64*, std::vector<int>) is also allowed in set()\n");
  return 0;
}

static int cmdNew(vector<string>& a) {
  if (a.empty()) { std::fprintf(stderr, "usage: quaO new name\n"); return 2; }
  string f = a[0] + (endsWith(a[0], ".obq") ? "" : ".obq");
  if (fs::exists(f)) { std::fprintf(stderr, "%s already exists\n", f.c_str()); return 1; }
  writeFile(f, "#include<stdio.h>\n#include<iostream>\nint main:\n  printf/n(\"hello from Objective-Quartz\")\nreturn end\n");
  std::printf("created: %s\n", f.c_str());
  return 0;
}
static int cmdInit(vector<string>& a) {
  string d = a.empty() ? "." : a[0];
  std::error_code ec;
  fs::create_directories(fs::path(d) / "src", ec);
  string q = (fs::path(d) / "project.Qmake").string(), s = (fs::path(d) / "src" / "main.obq").string();
  if (!fs::exists(q)) writeFile(q, "# Objective-Quartz project\nout: build\nflags:\ndefault: app\ntarget app: src/main.obq\n");
  if (!fs::exists(s)) writeFile(s, "#include<stdio.h>\n#include<iostream>\nint main:\n  printf/n(\"project ready\")\nreturn end\n");
  std::printf("project created in %s (run: qua make %s)\n", d.c_str(), q.c_str());
  return 0;
}
static int cmdClean(vector<string>& a) {
  string d = a.empty() ? "." : a[0];
  int n = 0;
  std::error_code ec;
  vector<fs::path> del;
  for (auto& e : fs::recursive_directory_iterator(d, fs::directory_options::skip_permission_denied, ec))
    if (e.is_directory() && e.path().filename() == ".quaO-build") del.push_back(e.path());
  for (auto& p : del) { fs::remove_all(p, ec); ++n; std::printf("removed %s\n", p.string().c_str()); }
  std::printf("%d build director(ies) cleaned\n", n);
  return 0;
}
static int cmdSize(vector<string>& a) {
  if (a.empty()) { std::fprintf(stderr, "usage: quaO size file.obq|binary\n"); return 2; }
  string bin = a[0];
  if (endsWith(bin, ".obq")) {
    BuildOpts o;
    o.src = bin;
    o.quiet = true;
    auto r = build(o);
    if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
    bin = r.bin;
  }
  std::error_code ec;
  auto sz = fs::file_size(bin, ec);
  if (ec) { std::fprintf(stderr, "cannot read %s\n", bin.c_str()); return 1; }
  std::printf("%s: %ju byte\n", bin.c_str(), (uintmax_t)sz);
  return 0;
}
static int cmdStats(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  Frontend F;
  runFrontend(o.src, F);
  int vars = 0, funcs = 0, loops = 0, branches = 0, prints = 0, raw = 0, owns = 0;
  for (auto& s : F.P.st) {
    if (s.k == K::Var) ++vars;
    else if (s.k == K::FuncOpen) ++funcs;
    else if (isLoopK(s.k)) ++loops;
    else if (s.k == K::If || s.k == K::When) ++branches;
    else if (s.k == K::Print) ++prints;
    else if (s.k == K::Raw) ++raw;
    else if (s.k == K::Own) ++owns;
  }
  std::printf("%s\n  statements: %zu  var: %d  own/alloc: %d  func: %d  loops: %d  branches: %d  prints: %d  raw C++: %d\n  files: %zu  errors: %d  warnings: %d\n",
              o.src.c_str(), F.P.st.size(), vars, owns, funcs, loops, branches, prints, raw, F.P.usedFiles.size(), F.D.errors(), F.D.warnings());
  return 0;
}
static int cmdDeps(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  Frontend F;
  runFrontend(o.src, F);
  std::printf("file sumber:\n");
  for (auto& f : F.P.usedFiles) std::printf("  %s\n", f.c_str());
  std::printf("#include:\n");
  std::set<string> seen;
  for (auto& s : F.P.st)
    if (s.k == K::Include && seen.insert(s.text).second) std::printf("  %s\n", s.text.c_str());
  return 0;
}
static int cmdTokens(vector<string>& a) {
  if (a.empty() || !fs::exists(a[0])) { std::fprintf(stderr, "usage: quaO tokens file.obq\n"); return 2; }
  std::ifstream in(a[0]);
  string ln;
  int no = 0;
  bool blk = false;
  static const char* names[] = {"Id", "Num", "Str", "Chr", "Op", "Open", "Close"};
  while (std::getline(in, ln)) {
    ++no;
    string t = trim(stripComments(ln, blk));
    if (t.empty()) continue;
    std::printf("%4d:", no);
    for (auto& k : lex(t)) std::printf(" %s(%s)", names[(int)k.t], k.s.c_str());
    std::printf("\n");
  }
  return 0;
}
static int cmdBlocks(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  Frontend F;
  runFrontend(o.src, F);
  for (auto& s : F.P.st) {
    int d = s.depth + (s.ctx > 0 && !isOpener(s.k) && !isArm(s.k) && s.k != K::End && s.k != K::MainClose && s.k != K::MainOpen ? 0 : 0);
    std::printf("%4d  %*s%-10s %s\n", s.line, d * 2, "", kindName(s.k), s.text.c_str());
  }
  F.D.print();
  return F.D.errors() ? 1 : 0;
}
static int cmdFmt(vector<string>& a) {
  if (a.empty() || !fs::exists(a[0])) { std::fprintf(stderr, "usage: quaO fmt file.obq [--write]\n"); return 2; }
  bool write = a.size() > 1 && a[1] == "--write";
  std::ifstream in(a[0]);
  string ln, out;
  int level = 0;
  bool blk = false;
  while (std::getline(in, ln)) {
    string full = trim(ln);
    if (full.empty()) { out += "\n"; continue; }
    string code = trim(stripComments(ln, blk));
    K k = code.empty() ? K::Raw : classify(code).k;
    int lv = level;
    if (k == K::End || k == K::MainClose) lv = std::max(0, level - 1);
    if (isArm(k)) lv = std::max(0, level - 1);
    if (k == K::End || k == K::MainClose) level = std::max(0, level - 1);
    if (isOpener(k) || k == K::MainOpen) ++level;
    bool top = (k == K::Include || k == K::MainOpen || k == K::MainClose || k == K::FuncOpen);
    out += string((top ? 0 : lv) * 2, ' ') + full + "\n";
  }
  if (write) { writeFile(a[0], out); std::printf("formatted: %s\n", a[0].c_str()); }
  else std::fputs(out.c_str(), stdout);
  return 0;
}
static int cmdPasses(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  o.emitOnly = true;
  o.quiet = true;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  std::printf("optimizer passes for %s (converged in %d iteration(s)):\n  S01 constant folding  : %d initial value(s)\n  S02 print merging     : %d print(s) merged\n"
              "  S03 endl -> '\\n'      : %d\n  S05 static inline     : %d func(s)\n  S06 always_inline     : %d small func(s)\n  S04 copy-free params  : %d param(s) processed\n",
              o.src.c_str(), r.rep.iterations, r.rep.folded, r.rep.merged, r.rep.endl, r.rep.funcs, r.rep.smallFuncs, r.rep.params);
  return 0;
}
static int cmdTime(vector<string>& a) {
  BuildOpts o;
  vector<string> rest;
  if (!parseBuild(a, o, rest) || !needSrc(o)) return 2;
  o.quiet = true;
  auto r = build(o);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  double total = 0;
  for (auto& t : r.times) { std::printf("  %-48s %9.1f ms\n", t.name.c_str(), t.ms); total += t.ms; }
  std::printf("  %-48s %9.1f ms\n", "TOTAL", total);
  return 0;
}


// ---------------------------------------------------------------- see-proces
static const char* sigName(int sig) {
  const char* n = strsignal(sig);
  return n ? n : "unknown";
}
static int cmdSeeProces(vector<string>& a) {
  bool run = false, brief = false;
  int only = 0;
  vector<string> rest;
  for (size_t i = 0; i < a.size(); ++i) {
    if (a[i] == "--") { rest.assign(a.begin() + i, a.end()); break; }
    if (a[i] == "--run") run = true;
    else if (a[i] == "--brief") brief = true;
    else if (a[i] == "--only" && i + 1 < a.size()) only = std::atoi(a[++i].c_str());
    else rest.push_back(a[i]);
  }
  if (only < 0 || only > 6) { std::fprintf(stderr, "--only N: N must be 1..6\n"); return 2; }
  BuildOpts o;
  vector<string> progArgs;
  if (!parseBuild(rest, o, progArgs) || !needSrc(o)) {
    std::fprintf(stderr, "usage: quaO see-proces file.obq [--run] [--brief] [--only N] [build options] [-- program args]\n");
    return 2;
  }
  o.verbose = true;
  o.quiet = true;
  o.brief = brief;
  o.onlyStage = only;
  if (o.out.empty()) {
    fs::path d = fs::path(o.src).parent_path() / ".quaO-build" / stem(o.src);
    std::error_code ec;
    fs::create_directories(d, ec);
    o.out = (d / (stem(o.src) + ".bin")).string();
  }
  std::printf("see-proces  %s   mode: compile%s%s%s\n", o.src.c_str(), run ? " + run" : "", only ? "   only stage " : "", only ? std::to_string(only).c_str() : "");
  auto r = build(o);
  if (!r.ok) {
    std::printf("\n[RESULT] FAILED\n");
    std::fprintf(stderr, "%s\n", r.log.c_str());
    return 1;
  }
  std::printf("\n==============================================================\n SUMMARY\n==============================================================\n");
  double total = 0;
  for (size_t i = 0; i < r.times.size(); ++i) {
    std::printf("  stage %zu  %-52s %9.1f ms\n", i + 1, r.times[i].name.c_str(), r.times[i].ms);
    total += r.times[i].ms;
  }
  std::printf("  total    %-52s %9.1f ms\n", "", total);
  if (run && (only == 0 || only == 6) && !r.bin.empty()) {
    std::printf("\n==============================================================\n RUN   execute the compiled program as a child process\n==============================================================\n");
    string exe = fs::absolute(r.bin).string();
    string cmd = exe;
    vector<string> argv = {exe};
    for (auto& x : progArgs) {
      if (x == "--") continue;
      argv.push_back(x);
      cmd += " " + shq(x);
    }
    std::printf("[R.1] command    %s\n", cmd.c_str());
    std::printf("[R.2] io         stdin/stdout/stderr are inherited: the program talks to your terminal directly\n");
    std::printf("---------------- program output begins ----------------\n");
    auto pr = runProcess(argv);
    std::printf("\n---------------- program output ends ------------------\n");
    if (!pr.started) { std::printf("[R.3] could not start the program\n"); return 1; }
    std::printf("[R.3] process    pid %d\n", pr.pid);
    if (pr.sig) std::printf("[R.4] status     killed by signal %d (%s)  [shell would report exit code %d]\n", pr.sig, sigName(pr.sig), 128 + pr.sig);
    else std::printf("[R.4] status     exited normally with code %d\n", pr.code);
    std::printf("[R.5] time       wall %.2f ms, user CPU %.2f ms, system CPU %.2f ms\n", pr.wallMs, pr.userMs, pr.sysMs);
    std::printf("[R.6] memory     peak resident set %ld KiB\n", pr.maxRssKb);
    return pr.sig ? 1 : pr.code;
  }
  return 0;
}

// ------------------------------------------------------------------------- shared-compile
static int cmdSharedCompile(vector<string>& a) {
  SharedOpts so;
  for (size_t i = 0; i < a.size(); ++i) {
    const string& x = a[i];
    auto need = [&](string& dst) {
      if (i + 1 >= a.size()) { std::fprintf(stderr, "option %s needs a value\n", x.c_str()); return false; }
      dst = a[++i];
      return true;
    };
    if (x == "--name") { if (!need(so.name)) return 2; }
    else if (x == "--version") { if (!need(so.version)) return 2; }
    else if (x == "--out" || x == "-o") { if (!need(so.outDir)) return 2; }
    else if (x == "--arch") { if (!need(so.arch)) return 2; }
    else if (x == "--isa") { if (!need(so.isa)) return 2; }
    else if (x == "--cxx") { if (!need(so.cxx)) return 2; }
    else if (x == "--maintainer") { if (!need(so.maintainer)) return 2; }
    else if (x == "--description") { if (!need(so.description)) return 2; }
    else if (x == "--deb") so.deb = true;
    else if (x == "--no-lto") so.noLto = true;
    else if (x == "-q") so.quiet = true;
    else if (startsWith(x, "-") && x.size() > 1) { std::fprintf(stderr, "unknown option: %s\n", x.c_str()); return 2; }
    else if (so.src.empty()) so.src = x;
    else { std::fprintf(stderr, "unexpected argument: %s\n", x.c_str()); return 2; }
  }
  if (so.src.empty() || !fs::exists(so.src)) {
    std::fprintf(stderr, "usage: quaO shared-compile lib.obh [--name N] [--version X.Y.Z] [--out DIR] [--deb] [--maintainer \"Name <mail>\"]\n"
                         "                          [--description TEXT] [--arch A --cxx G++ --isa portable|native|v8a|v9a|v2|v3|v4] [--no-lto] [-q]\n");
    return 2;
  }
  auto r = sharedCompile(so);
  if (!r.ok) { std::fprintf(stderr, "%s\n", r.log.c_str()); return 1; }
  std::printf("library  %s\nheader   %s\npkg-config %s\n", r.so.c_str(), r.header.c_str(), r.pc.c_str());
  std::printf("exports  ");
  for (size_t i = 0; i < r.fnNames.size(); ++i) std::printf("%s%s", i ? ", " : "", r.fnNames[i].c_str());
  std::printf("\n");
  for (auto& d : r.debs) std::printf("package  %s\n", d.c_str());
  return 0;
}

static int dispatch(vector<string> args);
static int cmdShell(vector<string>&) {
  std::printf("%s - interactive shell (type 'help', 'exit' to leave)\n", kVersion);
  string ln;
  while (true) {
    std::printf("quaO> ");
    std::fflush(stdout);
    if (!std::getline(std::cin, ln)) break;
    ln = trim(ln);
    if (ln.empty()) continue;
    if (ln == "exit" || ln == "quit") break;
    vector<string> args;
    std::istringstream is(ln);
    string w;
    while (is >> w) args.push_back(w);
    if (!args.empty() && args[0] == "shell") continue;
    dispatch(args);
  }
  return 0;
}
static int cmdHelp(vector<string>&) {
  std::printf("%s\n\nusage: quaO <command> [arguments]   (qua <command> is the same program)\n\n", kVersion);
  for (auto& c : commands()) std::printf("  %-12s %-34s %s\n", c.name, c.usage, c.desc);
  std::printf("\nbuild options: -o OUT  --arch x86_64|arm64  --isa native|portable|v8a|v9a|v2|v3|v4  --cxx G++  --pgo  --unsafe-fast  --no-lto  --static  -q\n");
  return 0;
}

static int cmdSelftest(vector<string>&) {
  int bad = 0, n = 0;
  auto ok = [&](bool c, const char* what) {
    ++n;
    if (!c) { std::printf("FAILED: %s\n", what); ++bad; }
  };
  auto ev = [&](const char* e) { return evalConst(e); };
  ok(ev("2*3+1") && ev("2*3+1")->i == 7, "eval 2*3+1");
  ok(ev("(1+2)*(3-1)") && ev("(1+2)*(3-1)")->i == 6, "eval kurung");
  ok(ev("7/2") && ev("7/2")->i == 3, "eval pembagian integer");
  ok(ev("7/2.0") && ev("7/2.0")->f == 3.5, "eval pembagian float");
  ok(!ev("1/0"), "eval 1/0 is not constant");
  ok(ev("1 < 2 && 3 >= 3") && ev("1 < 2 && 3 >= 3")->i == 1, "eval boolean");
  ok(!ev("x + 1"), "eval identifier is not constant");
  ok(!ev("2147483647 + 1"), "eval int overflow rejected");
  ok(ev("0x10 + 0b11") && ev("0x10 + 0b11")->i == 19, "eval hex+bin");
  ok(lex("a<=b").size() == 3, "lex <=");
  ok(splitTop("a, f(b,c), \"x,y\"", ',').size() == 3, "splitTop");
  ok(tx("[1,2,3]") == "oq::arr({1,2,3})", "tx literal array");
  ok(tx("a[i]") == "a[i]", "tx array indexing");
  ok(tx("x = [[1,2],[3]]") == "x = oq::arr({oq::arr({1,2}),oq::arr({3})})", "tx nested arrays");
  ok(tx("std::cout << 1 << std::endl") == "std::cout << 1 << '\\n'", "tx endl");
  ok(tx("input()") == "oq::input()", "tx input");
  ok(tx("[&](int x){ return x; }") == "[&](int x){ return x; }", "tx leaves lambdas untouched");
  Stmt p = classify("printf/n(gerrard desimal angka text)");
  ok(p.k == K::Print && p.args.size() == 4, "print with space-separated arguments");
  p = classify("print/n(a - b, f(x) y)");
  ok(p.k == K::Print && p.args.size() == 3, "print: operators do not split, consecutive operands do");
  p = classify("func(gerrard(void)):");
  ok(p.k == K::FuncOpen && p.params.empty(), "func void");
  p = classify("func(add(i64 a, i64 b)) -> i64:");
  ok(p.k == K::FuncOpen && p.params.size() == 2 && p.ret == "i64", "func with parameters and return type");
  p = classify("func(printing):");
  ok(p.k == K::FuncOpen && p.implicitParam, "func implicit parameter");
  ok(classify("end").k == K::End && classify("return end").k == K::MainClose, "end / return end");
  ok(classify("consterpx var n = 5").c == "constexpr", "alias consterpx");
  ok(stripOuterParens("((a + b))") == "a + b", "stripOuterParens");
  ok(stripOuterParens("(a) + (b)") == "(a) + (b)", "stripOuterParens does not break");
  // pipeline penuh
  string tmp = (fs::temp_directory_path() / "quaO_selftest").string();
  std::error_code ec;
  fs::create_directories(tmp, ec);
  writeFile(tmp + "/t.obq", "#include<stdio.h>\n#include<iostream>\nint main:\n  var a = 6 * 7\n  set(a == int) = true\n  printf/n(\"jawab\" a)\nreturn end\n");
  BuildOpts o;
  o.src = tmp + "/t.obq";
  o.out = tmp + "/t.bin";
  o.quiet = true;
  o.noLto = true;
  auto r = build(o);
  ok(r.ok, "full pipeline compiles");
  if (r.ok) {
    string out;
    runCmd(shq(o.out), out);
    ok(out == "jawab 42\n", "compiled program prints 'jawab 42'");
    ok(r.rep.folded == 1, "constant-folding pass works");
  } else std::printf("%s\n", r.log.c_str());
  {
    char self[4096];
    ssize_t k = readlink("/proc/self/exe", self, sizeof self - 1);
    if (k > 0) {
      self[k] = 0;
      string out2;
      int rc = runCmd(shq(self) + " see-proces " + shq(tmp + "/t.obq") + " --run --no-lto", out2);
      ok(rc == 0, "see-proces compile+run returns 0");
      ok(out2.find("STAGE 1/6") != string::npos && out2.find("STAGE 6/6") != string::npos, "see-proces shows all six stages");
      ok(out2.find("jawab 42") != string::npos && out2.find("exited normally with code 0") != string::npos, "see-proces runs the program and reports its exit status");
      ok(out2.find("[S01]") != string::npos, "see-proces shows the real constant-folding rewrite");
    }
  }
  fs::remove_all(tmp, ec);
  std::printf("selftest: %d checks, %d failed\n", n, bad);
  return bad ? 1 : 0;
}

static vector<Cmd>& commands() {
  static vector<Cmd> c = {
      {"compile", "file.obq [options]", "compile to a native binary", cmdCompile},
      {"run", "file.obq [options] [-- args]", "compile, then run", cmdRun},
      {"check", "file.obq", "run only the borrow + logic checkers", cmdCheck},
      {"emit", "file.obq", "print the generated C++", cmdEmit},
      {"asm", "file.obq [--arch ..]", "produce assembly (.s)", cmdAsm},
      {"make", "file.qmake [target]", "build from a .Qmake makefile", cmdMake},
      {"test", "[dir]", "run the pass/, fail/, warn/ tests", cmdTest},
      {"bench", "[dir]", "benchmark against g++ -O2/-O3", cmdBench},
      {"verify", "file.obq", "build + run with ASan/UBSan/LSan", cmdVerify},
      {"version", "", "print the version", cmdVersion},
      {"arch", "", "host and target architectures", cmdArch},
      {"doctor", "", "check the toolchain", cmdDoctor},
      {"flags", "[--arch ..] [--isa ..]", "show the gcc flags", cmdFlags},
      {"rules", "", "list all rules", cmdRules},
      {"rules-mem", "", "borrow checker rules", cmdRulesMem},
      {"rules-logic", "", "logic checker rules", cmdRulesLogic},
      {"rules-speed", "", "speed rules", cmdRulesSpeed},
      {"explain", "ID", "explain one rule (e.g. M02)", cmdExplain},
      {"keywords", "", "list the keywords", cmdKeywords},
      {"types", "", "list the data types", cmdTypes},
      {"new", "name", "create a new .obq file", cmdNew},
      {"init", "[dir]", "create a project + project.Qmake", cmdInit},
      {"clean", "[dir]", "delete .quaO-build directories", cmdClean},
      {"size", "file.obq|bin", "binary size", cmdSize},
      {"stats", "file.obq", "source statistics", cmdStats},
      {"deps", "file.obq", "dependencies (#use / #include)", cmdDeps},
      {"tokens", "file.obq", "dump tokens", cmdTokens},
      {"blocks", "file.obq", "dump the block structure", cmdBlocks},
      {"fmt", "file.obq [--write]", "normalise indentation", cmdFmt},
      {"passes", "file.obq", "optimizer pass report", cmdPasses},
      {"time", "file.obq", "time of each compile stage", cmdTime},
      {"see-proces", "file.obq [--run] [--brief] [--only N]", "watch the compile (and run) process step by step", cmdSeeProces},
      {"shared-compile", "lib.obh [--deb] [options]", "compile a .obh into a C-ABI shared library (+ header, .pc, .deb)", cmdSharedCompile},
      {"shell", "", "interactive shell", cmdShell},
      {"help", "", "help", cmdHelp},
      {"selftest", "", "compiler self-test", cmdSelftest},
  };
  return c;
}

static int dispatch(vector<string> args) {
  if (args.empty()) { vector<string> e; return cmdHelp(e); }
  string name = args[0];
  if (name == "-h" || name == "--help") name = "help";
  if (name == "-v" || name == "--version") name = "version";
  args.erase(args.begin());
  for (auto& c : commands())
    if (name == c.name) return c.fn(args);
  std::fprintf(stderr, "unknown command: %s (try: quaO help)\n", name.c_str());
  return 2;
}

int main(int argc, char** argv) {
  vector<string> args;
  for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
  return dispatch(args);
}
