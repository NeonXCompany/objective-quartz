// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
//
// shared-compile: turn a .obh function library into a C-ABI shared library (.so) + header + pkg-config file,
// optionally packaged as Debian packages. Memory is managed manually: there is no garbage collector.
#pragma once
#include "driver.hpp"

namespace oqc {

// ----------------------------------------------------------------------- C ABI type mapping
struct CT {
  bool ok = false;
  int kind = 0;  // 0 void, 1 scalar, 2 string, 3 pointer
  string c;      // C spelling used in the header and the extern "C" wrapper
};
inline string squashType(string t) {
  string o;
  bool sp = false;
  for (char ch : t) {
    if (std::isspace((unsigned char)ch)) { sp = true; continue; }
    if (sp && !o.empty() && ch != '*') o += ' ';
    sp = false;
    o += ch;
  }
  return trim(o);
}
inline bool scalarC(const string& t, string& c) {
  static const std::map<string, string> m = {
      {"bool", "bool"}, {"char", "char"}, {"i8", "int8_t"}, {"int8_t", "int8_t"}, {"i16", "int16_t"}, {"int16_t", "int16_t"},
      {"i32", "int32_t"}, {"int32_t", "int32_t"}, {"i64", "int64_t"}, {"int64_t", "int64_t"}, {"u8", "uint8_t"}, {"uint8_t", "uint8_t"},
      {"u16", "uint16_t"}, {"uint16_t", "uint16_t"}, {"u32", "uint32_t"}, {"uint32_t", "uint32_t"}, {"u64", "uint64_t"},
      {"uint64_t", "uint64_t"}, {"int", "int"}, {"unsigned", "unsigned"}, {"unsigned int", "unsigned"}, {"long long", "long long"},
      {"long", "long"}, {"unsigned long", "unsigned long"}, {"size_t", "size_t"}, {"float", "float"}, {"f32", "float"},
      {"number", "double"}, {"double", "double"}, {"f64", "double"}};
  auto it = m.find(t);
  if (it == m.end()) return false;
  c = it->second;
  return true;
}
inline CT mapExport(const string& type, bool isRet) {
  CT r;
  string t = squashType(type);
  if (t == "void") {
    if (isRet) { r.ok = true; r.kind = 0; r.c = "void"; }
    return r;
  }
  if (t == "strings") {
    r.ok = true;
    r.kind = 2;
    r.c = isRet ? "char*" : "const char*";
    return r;
  }
  string c;
  if (scalarC(t, c)) { r.ok = true; r.kind = 1; r.c = c; return r; }
  if (!t.empty() && t.back() == '*') {
    string base = trim(t.substr(0, t.size() - 1));
    string pre;
    if (startsWith(base, "const ")) { pre = "const "; base = trim(base.substr(6)); }
    if (base == "void") { r.ok = true; r.kind = 3; r.c = pre + "void*"; return r; }
    if (scalarC(base, c)) { r.ok = true; r.kind = 3; r.c = pre + c + "*"; return r; }
  }
  return r;
}

// ------------------------------------------------------------------------ export rules X01..X04
inline void checkExports(Program& P, Diags& D) {
  for (auto& s : P.st) {
    if (s.k != K::FuncOpen || startsWith(s.a, "_")) continue;  // names starting with '_' stay internal
    if (startsWith(s.a, "oq_")) D.err(s.file, s.line, "X04", "'" + s.a + "' starts with oq_, which is reserved for the runtime");
    if (s.implicitParam) {
      D.err(s.file, s.line, "X01", "exported func '" + s.a + "' needs explicit parameter types: func(" + s.a + "(i64 x)) -> i64:");
      continue;
    }
    for (auto& p : s.params) {
      if (p.own) { D.err(s.file, s.line, "X03", "exported func '" + s.a + "': parameter '" + p.name + "' is 'own' - ownership cannot cross the library boundary"); continue; }
      if (p.type == "auto" || p.type.empty() || !mapExport(p.type, false).ok)
        D.err(s.file, s.line, "X01", "exported func '" + s.a + "': parameter '" + p.name + "' has type '" + p.type + "' which has no C ABI (use scalars, strings, or scalar pointers)");
    }
    string r = squashType(s.ret);
    if (r.empty()) D.err(s.file, s.line, "X01", "exported func '" + s.a + "' needs an explicit return type: write '-> type' (or '-> void')");
    else if (!r.empty() && r.back() == '*' && r != "strings")
      D.err(s.file, s.line, "X02", "exported func '" + s.a + "' returns a raw pointer - return strings, or fill a caller-provided buffer");
    else if (!mapExport(r, true).ok)
      D.err(s.file, s.line, "X01", "exported func '" + s.a + "': return type '" + s.ret + "' has no C ABI");
  }
}

// --------------------------------------------------------------------------------- generated text
inline string cIdent(const string& n) {
  string o;
  for (char c : n) o += std::isalnum((unsigned char)c) ? c : '_';
  if (o.empty() || std::isdigit((unsigned char)o[0])) o = "_" + o;
  return o;
}
inline string wrappersFor(const vector<ExportFn>& fns, const string& lib, const string& ver) {
  string cid = cIdent(lib), o;
  for (auto& f : fns) {
    CT rt = mapExport(f.ret, true);
    string cparams, args;
    for (size_t i = 0; i < f.params.size(); ++i) {
      CT pt = mapExport(f.params[i].type, false);
      cparams += (i ? ", " : "") + pt.c + " " + f.params[i].name;
      string a = f.params[i].name;
      if (pt.kind == 2) a = "std::string(" + a + " ? " + a + " : \"\")";
      args += (i ? ", " : "") + a;
    }
    if (cparams.empty()) cparams = "void";
    string call = "oqimpl::" + f.name + "(" + args + ")";
    o += "extern \"C\" OQ_EXPORT " + rt.c + " " + f.name + "(" + cparams + ") {\n  try {\n    ";
    if (rt.kind == 0) o += call + ";\n    return;\n";
    else if (rt.kind == 2) o += "return ::oq::dup_cstr(" + call + ");\n";
    else o += "return " + call + ";\n";
    o += "  } catch (...) {\n    ::oq::fail(\"exception\", \"" + lib + "\", " + std::to_string(f.line) + ", \"a C++ exception escaped from " + f.name + "()\");\n  }\n}\n";
  }
  o += "extern \"C\" OQ_EXPORT void* " + cid + "_alloc(std::size_t n) { return std::malloc(n ? n : 1); }\n";
  o += "extern \"C\" OQ_EXPORT void " + cid + "_free(void* p) { std::free(p); }\n";
  o += "extern \"C\" OQ_EXPORT const char* " + cid + "_version(void) { return \"" + ver + "\"; }\n";
  return o;
}
inline string headerFor(const vector<ExportFn>& fns, const string& lib, const string& ver, const string& src) {
  string cid = cIdent(lib), guard;
  for (char c : cid) guard += (char)std::toupper((unsigned char)c);
  string o = "/* " + lib + ".h - generated by 'quaO shared-compile' from " + fs::path(src).filename().string() + " (version " + ver + "). Do not edit. */\n";
  o += "#ifndef " + guard + "_H\n#define " + guard + "_H\n#include <stddef.h>\n#include <stdint.h>\n#include <stdbool.h>\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n";
  o += "/* Memory model: Objective-Quartz uses manual memory management and this library has NO garbage collector.\n"
       " *  - 'const char*' parameters are borrowed: the library never keeps or frees them.\n"
       " *  - a function returning 'char*' returns a NUL-terminated string allocated with malloc;\n"
       " *    the caller owns it and releases it with " + cid + "_free() (or free()).\n"
       " *  - pointer parameters are borrowed buffers supplied by the caller; pass their length separately.\n"
       " *  - a violated contract (array bounds, check(), ...) prints a message and aborts the process. */\n\n";
  o += "const char* " + cid + "_version(void);\nvoid* " + cid + "_alloc(size_t n);\nvoid " + cid + "_free(void* p);\n\n";
  for (auto& f : fns) {
    CT rt = mapExport(f.ret, true);
    string ps;
    for (size_t i = 0; i < f.params.size(); ++i) ps += (i ? ", " : "") + mapExport(f.params[i].type, false).c + " " + f.params[i].name;
    if (ps.empty()) ps = "void";
    string sig = "func(" + f.name + "(";
    for (size_t i = 0; i < f.params.size(); ++i) sig += (i ? ", " : "") + f.params[i].type + " " + f.params[i].name;
    sig += ")) -> " + f.ret;
    o += "/* " + sig + "  (line " + std::to_string(f.line) + ") */\n" + rt.c + " " + f.name + "(" + ps + ");\n";
  }
  o += "\n#ifdef __cplusplus\n}\n#endif\n#endif\n";
  return o;
}
inline string pcFor(const string& lib, const string& ver, const string& desc, const string& libdir) {
  return "prefix=/usr\nexec_prefix=${prefix}\nlibdir=" + libdir + "\nincludedir=${prefix}/include/" + lib + "\n\nName: " + lib +
         "\nDescription: " + desc + "\nVersion: " + ver + "\nLibs: -L${libdir} -l" + lib + "\nCflags: -I${includedir}\n";
}

// ------------------------------------------------------------------------------------ Debian packages
inline string debArch(const string& a) { return a == "arm64" ? "arm64" : "amd64"; }
inline string multiArch(const string& a) { return a == "arm64" ? "aarch64-linux-gnu" : "x86_64-linux-gnu"; }
inline string rfc2822Now() {
  char b[64];
  std::time_t t = std::time(nullptr);
  std::tm tmv;
  gmtime_r(&t, &tmv);
  std::strftime(b, sizeof b, "%a, %d %b %Y %H:%M:%S +0000", &tmv);
  return b;
}
inline bool mkdirs(const string& p) {
  std::error_code ec;
  fs::create_directories(p, ec);
  return !ec;
}
inline string md5sumsFor(const string& root) {
  string out;
  runCmd("cd " + shq(root) + " && find . -type f ! -path './DEBIAN/*' -printf '%P\\n' | sort | xargs -r md5sum", out);
  return out;
}
inline long dirSizeKb(const string& root) {
  string out;
  runCmd("du -sk --exclude=DEBIAN " + shq(root) + " | cut -f1", out);
  return std::atol(out.c_str());
}

struct DebInput {
  string name, version, arch, maintainer, description, soFile /*libX.so.X.Y.Z*/, header, pcText, cxx, outDir;
};
inline bool makeDebs(const DebInput& in, vector<string>& produced, string& err) {
  string major = in.version.substr(0, in.version.find('.'));
  string dn;
  for (char c : in.name) dn += (char)std::tolower((unsigned char)c);
  string libpkg = "lib" + dn + major, devpkg = "lib" + dn + "-dev";
  string deb = debArch(in.arch), ma = multiArch(in.arch);
  string sofn = fs::path(in.soFile).filename().string();  // libNAME.so.X.Y.Z
  string soname = "lib" + in.name + ".so." + major;
  string stripTool = "strip";
  if (endsWith(in.cxx, "g++")) stripTool = in.cxx.substr(0, in.cxx.size() - 3) + "strip";
  string stage = (fs::path(in.outDir) / "deb-stage").string();
  std::error_code ec;
  fs::remove_all(stage, ec);
  string out;
  auto control = [&](const string& pkg, const string& section, const string& depends, long kb, const string& shortDesc, const string& longDesc) {
    return "Package: " + pkg + "\nVersion: " + in.version + "\nArchitecture: " + deb + "\nMaintainer: " + in.maintainer + "\nInstalled-Size: " +
           std::to_string(kb) + "\nDepends: " + depends + "\nSection: " + section + "\nPriority: optional\nMulti-Arch: same\nDescription: " + shortDesc +
           "\n" + longDesc + "\n";
  };
  string copyright =
      "Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/\nUpstream-Name: " + in.name +
      "\n\nFiles: *\nCopyright: 2026 The Objective-Quartz authors\nLicense: GPL-3+\n\nLicense: GPL-3+\n This package is free software; you can redistribute it and/or modify it under the terms of the\n"
      " GNU General Public License as published by the Free Software Foundation; either version 3 of the\n License, or (at your option) any later version.\n"
      " .\n The Objective-Quartz runtime (GPL-3+) is compiled into this library, so the library as a whole is\n distributed under the GPL-3+.\n"
      " .\n On Debian systems, the complete text of the GNU General Public License version 3 can be found in\n \"/usr/share/common-licenses/GPL-3\".\n";
  string changelog = in.name + " (" + in.version + ") unstable; urgency=medium\n\n  * Built with Objective-Quartz 'quaO shared-compile'.\n\n -- " + in.maintainer + "  " + rfc2822Now() + "\n";
  auto docs = [&](const string& root, const string& pkg, bool symlinkToLib) -> bool {
    string d = root + "/usr/share/doc/" + pkg;
    if (symlinkToLib) {
      mkdirs(root + "/usr/share/doc");
      std::error_code e2;
      fs::create_directory_symlink(libpkg, d, e2);
      return !e2;
    }
    mkdirs(d);
    writeFile(d + "/copyright", copyright);
    writeFile(d + "/changelog", changelog);
    return runCmd("gzip -9n " + shq(d + "/changelog"), out) == 0;  // native package: changelog.gz
  };

  // ---- runtime package
  string r = stage + "/" + libpkg;
  mkdirs(r + "/usr/lib/" + ma);
  mkdirs(r + "/DEBIAN");
  fs::copy_file(in.soFile, r + "/usr/lib/" + ma + "/" + sofn, fs::copy_options::overwrite_existing, ec);
  if (ec) { err = "cannot stage the library: " + ec.message(); return false; }
  runCmd(stripTool + " --strip-unneeded " + shq(r + "/usr/lib/" + ma + "/" + sofn), out);
  fs::permissions(r + "/usr/lib/" + ma + "/" + sofn, fs::perms::owner_read | fs::perms::owner_write | fs::perms::group_read | fs::perms::others_read,
                  fs::perm_options::replace, ec);  // Debian policy: shared libraries are not executable
  if (sofn != soname) {
    fs::create_symlink(sofn, r + "/usr/lib/" + ma + "/" + soname, ec);
    if (ec) { err = "cannot create the soname symlink: " + ec.message(); return false; }
  }
  if (!docs(r, libpkg, false)) { err = "cannot stage the docs"; return false; }
  writeFile(r + "/DEBIAN/shlibs", "lib" + in.name + " " + major + " " + libpkg + " (>= " + in.version + ")\n");
  writeFile(r + "/DEBIAN/triggers", "activate-noawait ldconfig\n");
  writeFile(r + "/DEBIAN/md5sums", md5sumsFor(r));
  writeFile(r + "/DEBIAN/control",
            control(libpkg, "libs", "libc6 (>= 2.34), libgcc-s1, libstdc++6 (>= 11)", dirSizeKb(r), in.description + " (runtime library)",
                    " Built from an Objective-Quartz .obh file with 'quaO shared-compile'.\n"
                    " It has a C ABI and manual memory management (no garbage collector)."));
  // ---- development package
  string d = stage + "/" + devpkg;
  mkdirs(d + "/usr/include/" + in.name);
  mkdirs(d + "/usr/lib/" + ma + "/pkgconfig");
  mkdirs(d + "/DEBIAN");
  writeFile(d + "/usr/include/" + in.name + "/" + in.name + ".h", in.header);
  fs::create_symlink(soname, d + "/usr/lib/" + ma + "/lib" + in.name + ".so", ec);
  if (ec) { err = "cannot create the .so symlink: " + ec.message(); return false; }
  writeFile(d + "/usr/lib/" + ma + "/pkgconfig/" + in.name + ".pc", in.pcText);
  docs(d, devpkg, true);
  writeFile(d + "/DEBIAN/md5sums", md5sumsFor(d));
  writeFile(d + "/DEBIAN/control",
            control(devpkg, "libdevel", libpkg + " (= " + in.version + ")", dirSizeKb(d), in.description + " (development files)",
                    " C header, pkg-config file and the unversioned .so symlink for " + libpkg + "."));
  for (auto pkg : {libpkg, devpkg}) {
    string f = (fs::path(in.outDir) / (pkg + "_" + in.version + "_" + deb + ".deb")).string();
    if (runCmd("dpkg-deb --root-owner-group -Zxz --build " + shq(stage + "/" + pkg) + " " + shq(f), out) != 0) {
      err = "dpkg-deb failed (is the 'dpkg' package installed?):\n" + out;
      return false;
    }
    produced.push_back(f);
  }
  fs::remove_all(stage, ec);
  return true;
}

// -------------------------------------------------------------------------------- shared-compile
struct SharedOpts {
  string src, name, version = "1.0.0", outDir, arch, isa, cxx, maintainer = "The Objective-Quartz authors <noreply@objective-quartz.invalid>", description;
  bool deb = false, noLto = false, quiet = false;
};
struct SharedResult {
  bool ok = false;
  string log, so, header, pc;
  vector<string> debs, fnNames;
  Report rep;
};

inline SharedResult sharedCompile(const SharedOpts& o0) {
  SharedOpts o = o0;
  SharedResult r;
  auto say = [&](const string& s) {
    if (!o.quiet) std::fprintf(stderr, "%s\n", s.c_str());
  };
  if (!endsWith(o.src, ".obh")) { r.log = "shared-compile takes a .obh file (functions only)"; return r; }
  if (o.name.empty()) {
    for (char c : stem(o.src)) o.name += (char)(c == '_' ? '-' : std::tolower((unsigned char)c));
  }
  if (!std::regex_match(o.name, R(R"(^[a-z][a-z0-9+.\-]*$)"))) { r.log = "--name must be lowercase letters, digits, + . - (got '" + o.name + "')"; return r; }
  if (!std::regex_match(o.version, R(R"(^\d+\.\d+\.\d+$)"))) { r.log = "--version must look like 1.2.3 (got '" + o.version + "')"; return r; }
  if (o.description.empty()) o.description = "Objective-Quartz library " + o.name;
  string host = archFamily(hostMachine());
  string arch = o.arch.empty() ? host : archFamily(o.arch);
  string cxx = o.cxx.empty() ? "g++" : o.cxx;
  if (arch != host && o.cxx.empty()) { r.log = "target " + arch + " differs from host " + host + ": pass --cxx <cross g++>"; return r; }
  if (o.outDir.empty()) o.outDir = (fs::path(o.src).parent_path() / (o.name + "-shared")).string();
  if (!mkdirs(o.outDir)) { r.log = "cannot create " + o.outDir; return r; }
  string bdir = (fs::path(o.outDir) / ".build").string();
  mkdirs(bdir);
  string isa = o.isa.empty() ? "portable" : o.isa;

  double t0 = nowMs();
  Frontend F;
  runFrontend(o.src, F, false);
  if (F.D.errors() == 0) checkExports(F.P, F.D);
  r.rep = Report();
  if (F.D.errors()) { F.D.print(); r.log = std::to_string(F.D.errors()) + " error(s) while checking " + o.src; return r; }
  if (F.D.warnings()) F.D.print();
  char b[160];
  std::snprintf(b, sizeof b, "[shared 1/6] check functions + export rules (X01-X04)         ok  (%.1f ms)", nowMs() - t0);
  say(b);

  t0 = nowMs();
  optimize(F.P, r.rep);
  Gen g(F.P, r.rep);
  g.exportMode = true;
  g.libName = o.name;
  string cpp = g.run();  // must run first: it fills g.exports
  cpp += "\n" + wrappersFor(g.exports, o.name, o.version);
  if (g.exports.empty()) { r.log = o.src + " exports no functions (functions whose names start with '_' stay internal)"; return r; }
  for (auto& f : g.exports) r.fnNames.push_back(f.name);
  string header = headerFor(g.exports, o.name, o.version, o.src);
  string cppPath = (fs::path(bdir) / (o.name + ".cpp")).string();
  string hdrPath = (fs::path(o.outDir) / (o.name + ".h")).string();
  if (!writeFile(bdir + "/objq_runtime.hpp", runtimeText()) || !writeFile(cppPath, cpp) || !writeFile(hdrPath, header)) { r.log = "cannot write build files in " + o.outDir; return r; }
  std::snprintf(b, sizeof b, "[shared 2/6] generate C++ (namespace oqimpl + extern \"C\")       ok  (%.1f ms)", nowMs() - t0);
  say(b);

  t0 = nowMs();
  BuildOpts bo;
  bo.arch = arch;
  bo.isa = isa;
  bo.noLto = o.noLto;
  string err;
  auto flags = gccFlags(arch, isa, bo, err);
  if (!err.empty()) { r.log = err; return r; }
  string out;
  string verify = cxx + " -std=c++20 -fsyntax-only -fPIC " + warnFlags() + " -I" + shq(bdir) + " " + shq(cppPath);
  if (runCmd(verify, out) != 0) { r.log = "C++ verification failed:\n" + out; return r; }
  std::snprintf(b, sizeof b, "[shared 3/6] verify C++ (syntax/variables/types)              ok  (%.1f ms)", nowMs() - t0);
  say(b);

  t0 = nowMs();
  string major = o.version.substr(0, o.version.find('.'));
  string soname = "lib" + o.name + ".so." + major, full = "lib" + o.name + ".so." + o.version;
  string fl;
  for (auto& x : flags) fl += " " + shq(x);
  string soPath = (fs::path(o.outDir) / full).string();
  string cmd = cxx + fl + " -shared -fPIC -fvisibility=hidden -Wl,-soname," + soname + " -Wl,-z,relro -Wl,-z,now -Wl,--as-needed " + warnFlags() +
               " -I" + shq(bdir) + " -o " + shq(soPath) + " " + shq(cppPath);
  if (runCmd(cmd, out) != 0) { r.log = "gcc failed:\n" + out; return r; }
  if (!trim(out).empty() && !o.quiet) std::fputs(out.c_str(), stderr);
  std::snprintf(b, sizeof b, "[shared 4/6] gcc -shared (%s, isa=%s)", arch.c_str(), isa.c_str());
  string line = b;
  while (line.size() < 70) line += ' ';
  std::snprintf(b, sizeof b, " ok  (%.1f ms)", nowMs() - t0);
  say(line + b);

  t0 = nowMs();
  for (auto link : {soname, "lib" + o.name + ".so"}) {
    string lp = (fs::path(o.outDir) / link).string();
    std::error_code ec;
    fs::remove(lp, ec);
    fs::create_symlink(full, lp, ec);
    if (ec) fs::copy_file(soPath, lp, fs::copy_options::overwrite_existing, ec);  // filesystems without symlinks
  }
  string pc = pcFor(o.name, o.version, o.description, "${prefix}/lib");
  string pcPath = (fs::path(o.outDir) / (o.name + ".pc")).string();
  writeFile(pcPath, pc);
  std::snprintf(b, sizeof b, "[shared 5/6] soname symlinks, header, pkg-config file          ok  (%.1f ms)", nowMs() - t0);
  say(b);
  r.so = soPath;
  r.header = hdrPath;
  r.pc = pcPath;

  if (o.deb) {
    t0 = nowMs();
    DebInput di{o.name, o.version, arch, o.maintainer, o.description, soPath, header, pcFor(o.name, o.version, o.description, "${prefix}/lib/" + multiArch(arch)), cxx, o.outDir};
    if (!makeDebs(di, r.debs, err)) { r.log = err; return r; }
    std::snprintf(b, sizeof b, "[shared 6/6] Debian packages (dpkg-deb)                        ok  (%.1f ms)", nowMs() - t0);
    say(b);
  }
  r.ok = true;
  return r;
}

}  // namespace oqc
