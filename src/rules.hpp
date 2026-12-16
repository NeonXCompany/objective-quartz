// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz / CLLM : daftar aturan. Setiap aturan di sini DIIMPLEMENTASIKAN nyata di analyze.hpp / codegen.hpp
// (tes di tests/fail/ memverifikasi tiap aturan penolakan).
#pragma once
#include <string>
#include <vector>

namespace oqc {
struct Rule {
  const char* id;
  const char* cat;  // mem | logic | speed
  const char* text;
  const char* bad;   // contoh kode yang ditolak / dioptimasi
  const char* how;   // cara memperbaiki / efek
};

inline const std::vector<Rule>& allRules() {
  static const std::vector<Rule> r = {
      // ------------------------------------------------ BORROW CHECKER / MEMORI
      {"M01", "mem", "new may only be bound directly to a variable (var p = new T / p = new T)", "f(new int)", "var p = new int"},
      {"M02", "mem", "an allocation (new/malloc) must be released before its variable leaves scope (memory leak)", "var p = new int  (no delete)", "delete p"},
      {"M03", "mem", "double delete / double free", "delete p; delete p", "remove one of them"},
      {"M04", "mem", "using a pointer after delete/free (use-after-free)", "delete p; x = *p", "do not use p again"},
      {"M05", "mem", "delete/free on something that is not an owner (never allocated here, already moved, or not a plain variable)", "delete q", "only delete owners"},
      {"M06", "mem", "an owning pointer is overwritten without being released (leak)", "p = new int; p = new int", "delete p first"},
      {"M07", "mem", "return/exit/abort while an owner is still alive (leak)", "return 0 (p masih hidup)", "delete p before return"},
      {"M08", "mem", "stop/next leaves a scope that still holds a live owner", "stop (p masih hidup)", "delete p before stop"},
      {"M09", "mem", "ownership state differs between branches of if/when/loop exit (leaks or double frees on some paths)", "if c: delete p end", "release in every branch"},
      {"M10", "mem", "ownership state changes on every loop iteration (leak or double free)", "while c: p = new int end", "allocate and free inside the same iteration"},
      {"M11", "mem", "delete vs delete[] does not match new vs new[]", "p = new int[3]; delete p", "delete[] p"},
      {"M12", "mem", "new/malloc mixed with free/delete", "malloc lalu delete", "pair them correctly"},
      {"M13", "mem", "using a variable after move()", "var q = move(p); use p", "use q"},
      {"M14", "mem", "copying an owning pointer (two owners means double free); use move()", "q = p", "q = move(p)"},
      {"M15", "mem", "literal index outside an own/alloc buffer", "b[10] on alloc(i64, 8)", "index < length"},
      {"M16", "mem", "returning the address of a local variable (dangling pointer)", "return &x", "return the value"},
      {"M17", "mem", "variable without an initial value (garbage value)", "var x", "var x = 0"},
      {"M18", "mem", "variable declared but never used (bloat)", "var x = 1 (unused)", "remove the variable"},
      {"M19", "mem", "shadowing: a variable hides one from an outer scope", "var x inside an if while x already exists", "rename it"},
      {"M20", "mem", "stack array larger than 1 MiB (stack overflow)", "int a[1000000]", "own a = alloc(i32, n)"},
      {"M21", "mem", "variable-length array on the stack (VLA)", "int a[n]", "own a = alloc(i32, n)"},
      {"M22", "mem", "unsafe libc function: gets strcpy strcat sprintf vsprintf alloca", "strcpy(d, s)", "snprintf / std::string"},
      {"M23", "mem", "goto / setjmp / longjmp (they skip cleanup)", "goto x", "ordinary control flow"},
      {"M24", "mem", "reinterpret_cast (unsafe aliasing)", "reinterpret_cast<T*>(p)", "static_cast / memcpy"},
      {"M25", "mem", "p = realloc(p, n) leaks the old block when it fails", "p = realloc(p, 9)", "use a temporary pointer"},
      {"M26", "mem", "delete/free on an own buffer (it is released automatically)", "own b = alloc(i64,4); free(b)", "remove free(b)"},
      {"M27", "mem", "mutable global variables are forbidden (const/constexpr only)", "var g = 1 di level atas", "const var g = 1"},
      {"M28", "mem", "alloc() with a literal size <= 0", "alloc(i64, 0)", "size > 0"},
      {"M29", "mem", "scanf/sscanf with %s and no width (buffer overflow)", "scanf(\"%s\", buf)", "input() / %31s"},
      {"M30", "mem", "pointer arithmetic on an owning pointer (loses the original address)", "p++ (p is an owner)", "use a non-owning copy"},
      {"M31", "mem", "new inside a raw C++ declaration is not tracked by the borrow checker", "int* p = new int", "var p = new int"},
      // ------------------------------------------------------- LOGIC CHECKER
      {"L01", "logic", "constant division/modulo by zero", "x / 0", "change the divisor"},
      {"L02", "logic", "assignment '=' inside a condition", "if (a = b):", "if (a == b):"},
      {"L03", "logic", "constant condition (always true/false)", "if 1 == 2:", "remove the condition"},
      {"L04", "logic", "same operand on both sides (x == x, x - x, ...)", "x - x", "check the operands"},
      {"L05", "logic", "== / != on floating-point numbers (float/number)", "if x == 0.1:", "if oq::near(x, 0.1):"},
      {"L06", "logic", "unreachable code after return/stop/next/unreachable", "return 1; x = 2", "delete the dead code"},
      {"L07", "logic", "infinite loop with no exit (stop/return/exit)", "loop: ... end", "add a stop"},
      {"L08", "logic", "literal outside the range of its type", "set(x==int); var x = 3000000000", "use i64"},
      {"L09", "logic", "shift count outside the bit width", "x << 70", "shift by less than the type width"},
      {"L10", "logic", "wrong number of arguments in a func call", "f(1,2) padahal f(a)", "match the parameters"},
      {"L11", "logic", "func defined twice", "dua func(f)", "keep one definition"},
      {"L12", "logic", "func never called (bloat; not applied to .obh files)", "func tak terpakai", "remove the func"},
      {"L13", "logic", "duplicate variable declaration in the same scope", "var a ...; var a ...", "use another name"},
      {"L14", "logic", "set() without a matching var, not '= true', or invalid type", "set(z == int) = true", "declare the var first"},
      {"L15", "logic", "duplicate set() for the same variable", "dua set(x==...)", "keep one set"},
      {"L16", "logic", "write to a const variable", "const var c = 1; c = 2", "drop const"},
      {"L17", "logic", "set() type does not match the literal initial value", "set(s==strings); var s = 5", "make the types agree"},
      {"L18", "logic", "'return' inside main (end main with 'return end', or call exit())", "return 1 di main", "exit(1)"},
      {"L19", "logic", "broken block structure: extra/missing end, code after return end, missing required includes", "if x: (missing end)", "close blocks with end"},
      {"L20", "logic", "else/elseif/is in the wrong place or after else", "else without if", "fix the order"},
      {"L21", "logic", "empty block", "if x: end", "fill the block or remove it"},
      {"L22", "logic", "chained comparison a < b < c (mathematically wrong)", "0 < x < 10", "0 < x and x < 10"},
      {"L23", "logic", "off-by-one: i <= x.len() / x.size()", "for (int i=0;i<=a.len();i++)", "i < a.len()"},
      {"L24", "logic", "!a == b (precedence: (!a) == b)", "!a == b", "!(a == b)"},
      {"L25", "logic", "& / | used between comparisons (wrong precedence)", "a == 1 & b == 2", "use &&"},
      {"L26", "logic", "integer division of literals assigned to a floating type is truncated", "number x = 1/2", "1.0/2"},
      {"L27", "logic", "wrong for-loop direction (infinite loop or wrap-around)", "for (int i=0;i<n;i--)", "i++"},
      {"L28", "logic", "unsigned < 0 (always false) or >= 0 (always true)", "u32 x; x < 0", "review the logic"},
      {"L29", "logic", "duplicate elseif condition", "if a: .. elseif a:", "remove the duplicate"},
      {"L30", "logic", "when: duplicate 'is' value, or no 'else' (incomplete)", "when x: is 1: ... end", "add else:"},
      {"L31", "logic", "repeat/range with a literal count <= 0, or an empty range", "repeat(0):", "count > 0"},
      {"L32", "logic", "self-assignment (x = x)", "x = x", "remove it"},
      {"L33", "logic", "comparison used as a statement (no effect)", "x == 5", "if x == 5:"},
      // ------------------------------------------------ SHARED LIBRARIES (shared-compile)
      {"X01", "shared", "an exported func must declare explicit C-ABI types: every parameter typed, a '-> type' return, and only scalar, strings or scalar-pointer types", "func(f(auto x))", "func(f(i64 x)) -> i64:"},
      {"X02", "shared", "an exported func may not return a raw pointer (ownership across the library boundary would be ambiguous)", "func(f()) -> i64*:", "return strings, or fill a caller-provided buffer"},
      {"X03", "shared", "an exported func may not take an 'own' pointer parameter (the caller and the library would disagree about who frees it)", "func(f(own i64* p))", "take a borrowed pointer + length"},
      {"X04", "shared", "names starting with oq_ are reserved for the runtime", "func(oq_add(i64 a)) -> i64:", "rename the function"},
      // ---------------------------------------------------------- KECEPATAN
      {"S01", "speed", "constant folding of var initial values (2*3+1 becomes 7)", "var x = 2*3", "automatic"},
      {"S02", "speed", "consecutive literal prints are merged into one fwrite", "print/n(\"a\") print/n(\"b\")", "automatic"},
      {"S03", "speed", "std::endl becomes '\\n' (no forced flush)", "std::endl", "automatic"},
      {"S04", "speed", "strings parameters become const std::string&, array parameters become forwarding references (no copies)", "func(f(strings s))", "automatic"},
      {"S05", "speed", "every func becomes static inline (internal linkage, full inlining)", "func", "automatic"},
      {"S06", "speed", "small funcs (<= 4 statements, no blocks, not recursive) get always_inline", "func kecil", "automatic"},
      {"S07", "speed", "failure paths of check() and bounds checks are cold + noinline", "check(...)", "automatic (runtime)"},
      {"S08", "speed", "repeat/range evaluate their bounds once and use i64 counters", "repeat(n)", "automatic"},
      {"S09", "speed", "print = one fwrite per call, numbers formatted with to_chars", "print/n(a b c)", "automatic (runtime)"},
      {"S10", "speed", "per-architecture gcc flags: -O3 -march/-mcpu -flto -fno-plt -fomit-frame-pointer ...", "-", "automatic (driver)"},
      {"S11", "speed", "gc-sections + function-sections (small binaries)", "-", "automatic (driver)"},
      {"S12", "speed", "optional two-stage PGO (--pgo): instrument, train, rebuild (neutral or slower on this repo's benchmarks, measure first)", "-", "optional (driver)"},
      {"S13", "speed", "warning: std::list / std::function / shared_ptr are slow", "std::list<int>", "use array / templates / own"},
      {"S14", "speed", "optimizer passes repeat until convergence (max 500 rounds)", "-", "automatic"},
      {"S15", "speed", "Matrix::operator* is cache-blocked with identical summation order (bit-identical results)", "a * b", "automatic (runtime)"},
  };
  return r;
}
inline std::string ruleCat(const std::string& c) { return c; }
}  // namespace oqc
