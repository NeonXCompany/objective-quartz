// SPDX-License-Identifier: GPL-3.0-or-later
// Objective-Quartz (compiler CLLM) - Copyright (C) 2026 The Objective-Quartz authors
//
// This program is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. It is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
// PARTICULAR PURPOSE. See the GNU General Public License (file LICENSE) for more details.
// Objective-Quartz runtime  (ditulis dalam C++20, dipasang otomatis oleh compiler CLLM)
#pragma once
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>
#include <sys/syscall.h>
#include <unistd.h>
#include <stdio_ext.h>
#if defined(__x86_64__)
#include <immintrin.h>
#elif defined(__aarch64__)
#include <arm_neon.h>
#endif

using i8 = std::int8_t;
using i16 = std::int16_t;
using i32 = std::int32_t;
using i64 = std::int64_t;
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
using f32 = float;
using f64 = double;
using number = double;
using strings = std::string;

namespace oq {
inline void flush();

// ---------------------------------------------------------------- fatal errors
[[noreturn, gnu::cold, gnu::noinline]] inline void fail(const char* kind, const char* file, int line,
                                                        const char* msg) {
  ::oq::flush();
  std::fprintf(stderr, "[objective-quartz] %s: %s (%s:%d)\n", kind, msg, file, line);
  std::abort();
}
[[noreturn, gnu::cold, gnu::noinline]] inline void oob(std::int64_t i, std::size_t n) {
  ::oq::flush();
  std::fprintf(stderr, "[objective-quartz] index %lld is out of bounds (length %zu)\n", (long long)i, n);
  std::abort();
}

#define OQ_CHECK(c, msg, file, line)                                          \
  do {                                                                        \
    if (__builtin_expect(!(c), 0)) ::oq::fail("check failed", file, line, msg); \
  } while (0)

// ------------------------------------------------------------------- output
// Two modes, chosen once at start-up:
//  * direct (default when stdout is a file or a pipe and the program uses no other stdout writer):
//    print calls format straight into a private 64 KiB buffer that is written with write(2); the buffer is
//    flushed when full, before reading input, before a fatal message, and at exit.
//  * stdio (stdout is a terminal, or the program also uses cout/printf/puts/fwrite/syscall...):
//    every print call is one fwrite_unlocked into the normal stdio buffer, so ordering with other writers
//    is exactly the C/C++ ordering. The compiler defines OQ_STDIO_SYNC automatically for such programs.
#ifdef OQ_LOCKED_IO
#define OQ_FWRITE(p, n) std::fwrite((p), 1, (n), stdout)
#else
#define OQ_FWRITE(p, n) ::fwrite_unlocked((p), 1, (n), stdout)  // single-threaded printing: no stdio lock per call
#endif
struct Out {
  static constexpr std::size_t kCap = 1 << 16;
  char* p;
  char buf[kCap];
  bool direct;
  Out() : p(buf) {
#if defined(OQ_LIBRARY)
    direct = false;  // shared libraries never own stdout: no private buffer, no setvbuf, no atexit handler
#elif defined(OQ_STDIO_SYNC)
    direct = false;
    if (!::isatty(1)) std::setvbuf(stdout, nullptr, _IOFBF, 1 << 16);
    std::atexit([] { flush_out(); });
#else
    direct = !::isatty(1);
    if (!direct && !::isatty(1)) std::setvbuf(stdout, nullptr, _IOFBF, 1 << 16);
    std::atexit([] { flush_out(); });
#endif
  }
  static void flush_out();
};
inline Out g_out;
inline void Out::flush_out() {
  Out& o = g_out;
  const char* q = o.buf;
  std::size_t n = (std::size_t)(o.p - o.buf);
  while (n) {
    ssize_t w = ::write(1, q, n);
    if (w < 0) {
      if (errno == EINTR) continue;
      break;
    }
    q += w;
    n -= (std::size_t)w;
  }
  o.p = o.buf;
}
// Flush everything that this program wrote to stdout (private buffer and stdio buffer).
inline void flush() {
  Out::flush_out();
  std::fflush(stdout);
}

static constexpr char kDigits2[] =
    "00010203040506070809101112131415161718192021222324252627282930313233343536373839404142434445464748495051525354555657585960616263646566676869707172737475767778798081828384858687888990919293949596979899";

struct Sink {
  char local[2048];
  char* p;
  char* e;
  bool direct;
  Sink() : direct(g_out.direct) {
    if (direct) {
      p = g_out.p;
      e = g_out.buf + Out::kCap;
    } else {
      p = local;
      e = local + sizeof local;
    }
  }
  ~Sink() {
    if (direct) g_out.p = p;
    else if (p != local) OQ_FWRITE(local, (std::size_t)(p - local));
  }
  void spill() {  // make room: write out what is buffered so far
    if (direct) {
      g_out.p = p;
      Out::flush_out();
      p = g_out.buf;
    } else {
      OQ_FWRITE(local, (std::size_t)(p - local));
      p = local;
    }
  }
  void reserve(std::size_t k) {
    if ((std::size_t)(e - p) < k) spill();
  }
  void add(const char* s, std::size_t k) {
    if ((std::size_t)(e - p) < k) {
      spill();
      if (k > (std::size_t)(e - p)) {  // bigger than the whole buffer: write it directly
        if (direct) {
          g_out.p = p;
          Out::flush_out();
          const char* q = s;
          std::size_t n = k;
          while (n) {
            ssize_t w = ::write(1, q, n);
            if (w < 0) {
              if (errno == EINTR) continue;
              break;
            }
            q += w;
            n -= (std::size_t)w;
          }
        } else OQ_FWRITE(s, k);
        return;
      }
    }
    std::memcpy(p, s, k);
    p += k;
  }
  void add(char c) {
    if (p == e) spill();
    *p++ = c;
  }
};

inline char* fmt_u64(char* end, std::uint64_t v) {  // writes the digits so that they end at `end`; returns the start
  while (v >= 100) {
    std::uint64_t q = v / 100, r = v - q * 100;
    end -= 2;
    std::memcpy(end, kDigits2 + 2 * r, 2);
    v = q;
  }
  if (v >= 10) {
    end -= 2;
    std::memcpy(end, kDigits2 + 2 * v, 2);
  } else *--end = (char)('0' + v);
  return end;
}

template <class T>
inline void emit(Sink& s, const T& v) {
  using D = std::decay_t<T>;
  if constexpr (std::is_same_v<D, bool>) {
    s.add(v ? "true" : "false", v ? 4 : 5);
  } else if constexpr (std::is_same_v<D, char>) {
    s.add(v);
  } else if constexpr (std::is_integral_v<D>) {
    char t[24];
    char* e = t + sizeof t;
    char* b;
    if constexpr (std::is_signed_v<D>) {
      const bool neg = v < 0;
      const std::uint64_t u = neg ? 0ull - (std::uint64_t)(std::int64_t)v : (std::uint64_t)v;
      b = fmt_u64(e, u);
      if (neg) *--b = '-';
    } else b = fmt_u64(e, (std::uint64_t)v);
    s.add(b, (std::size_t)(e - b));
  } else if constexpr (std::is_floating_point_v<D>) {
    char t[64];
    auto r = std::to_chars(t, t + sizeof t, v);
    s.add(t, (std::size_t)(r.ptr - t));
  } else if constexpr (std::is_same_v<D, const char*> || std::is_same_v<D, char*>) {
    const char* q = v;
    if (!q) s.add("(null)", 6);
    else s.add(q, std::strlen(q));
  } else if constexpr (std::is_convertible_v<const D&, std::string_view>) {
    std::string_view sv = v;
    s.add(sv.data(), sv.size());
  } else if constexpr (std::is_pointer_v<D>) {
    char t[40];
    int k = std::snprintf(t, sizeof t, "%p", (const void*)v);
    s.add(t, (std::size_t)k);
  } else {
    std::ostringstream o;
    o << v;
    std::string str = o.str();
    s.add(str.data(), str.size());
  }
}

template <class... A>
inline void print_(const A&... a) {  // separated by a space, no newline
  Sink s;
  bool first = true;
  auto one = [&](const auto& v) {
    if (!first) s.add(' ');
    first = false;
    emit(s, v);
  };
  (one(a), ...);
}
template <class... A>
inline void print_nl(const A&... a) {  // separated by a space, then newline
  Sink s;
  bool first = true;
  auto one = [&](const auto& v) {
    if (!first) s.add(' ');
    first = false;
    emit(s, v);
  };
  (one(a), ...);
  s.add('\n');
}
template <class... A>
inline void put(const A&... a) {  // no separator, no newline
  Sink s;
  (emit(s, a), ...);
}
// printf-style output that goes through the same buffer (keeps the compiler's -Wformat checking)
inline void printf_impl(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
inline void printf_impl(const char* fmt, ...) {
  char stackbuf[512];
  va_list ap, ap2;
  va_start(ap, fmt);
  va_copy(ap2, ap);
  int n = std::vsnprintf(stackbuf, sizeof stackbuf, fmt, ap);
  va_end(ap);
  if (n >= 0 && (std::size_t)n < sizeof stackbuf) {
    Sink s;
    s.add(stackbuf, (std::size_t)n);
  } else if (n >= 0) {
    std::string big((std::size_t)n + 1, '\0');
    std::vsnprintf(big.data(), big.size(), fmt, ap2);
    Sink s;
    s.add(big.data(), (std::size_t)n);
  }
  va_end(ap2);
}
#define OQ_PRINTF(...) ::oq::printf_impl(__VA_ARGS__)

// -------------------------------------------------------------------- input
// Reads straight from stdio with getc_unlocked (3-5x faster than cin >>) and stays consistent with
// std::cin / scanf because they share the same stdio buffer while sync_with_stdio is on (default).
inline bool& pending_newline() {
  static bool p = false;
  return p;
}
inline void flush_before_read() {
  if (g_out.p != g_out.buf) Out::flush_out();
  if (::__fpending(stdout)) std::fflush(stdout);
}
inline int read_token(char* buf, int cap) {  // skips whitespace; returns length (0 at EOF)
  int c;
  do c = ::getc_unlocked(stdin);
  while (c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\v' || c == '\f');
  int n = 0;
  while (c != EOF && !(c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\v' || c == '\f')) {
    if (n < cap - 1) buf[n++] = (char)c;
    c = ::getc_unlocked(stdin);
  }
  if (c != EOF) std::ungetc(c, stdin);
  buf[n] = 0;
  return n;
}
template <class T>
inline T read(const char* prompt = "") {
  if (*prompt) std::fputs(prompt, stdout);
  flush_before_read();
  if constexpr (std::is_same_v<T, std::string>) {
    if (pending_newline()) {
      int c;
      do c = ::getc_unlocked(stdin);
      while (c != '\n' && c != EOF);
      pending_newline() = false;
    }
    std::string s;
    int c;
    while ((c = ::getc_unlocked(stdin)) != '\n' && c != EOF) s.push_back((char)c);
    if (!s.empty() && s.back() == '\r') s.pop_back();
    return s;
  } else if constexpr (std::is_same_v<T, char>) {
    char b[8];
    if (!read_token(b, sizeof b)) fail("input", "input()", 0, "failed to read a value from stdin");
    pending_newline() = true;
    return b[0];
  } else if constexpr (std::is_same_v<T, bool>) {
    char b[16];
    if (!read_token(b, sizeof b)) fail("input", "input()", 0, "failed to read a value from stdin");
    pending_newline() = true;
    return b[0] == '1' || b[0] == 't' || b[0] == 'T';
  } else if constexpr (std::is_arithmetic_v<T>) {
    char b[128];
    int n = read_token(b, sizeof b);
    T v{};
    auto r = n ? std::from_chars(b + (b[0] == '+'), b + n, v) : std::from_chars_result{b, std::errc::invalid_argument};
    if (!n || r.ec != std::errc() || r.ptr != b + n) fail("input", "input()", 0, "failed to read a value from stdin");
    pending_newline() = true;
    return v;
  } else {
    T v{};
    if (!(std::cin >> v)) fail("input", "input()", 0, "failed to read a value from stdin");
    pending_newline() = true;
    return v;
  }
}
struct Input {
  const char* prompt = "";
  template <class T>
  operator T() const {
    return read<T>(prompt);
  }
};
inline Input input() { return {}; }
inline Input input(const char* prompt) { return Input{prompt}; }

// -------------------------------------------------------------------- Array
template <class T>
struct ElemOf {
  using type = T;
};
template <class T>
struct ElemOf<T&> : ElemOf<T> {};
template <>
struct ElemOf<const char*> {
  using type = std::string;
};
template <>
struct ElemOf<int> {
  using type = std::int64_t;
};
template <>
struct ElemOf<long> {
  using type = std::int64_t;
};
template <>
struct ElemOf<unsigned> {
  using type = std::int64_t;
};

template <class T>
class Array {
 public:
  using value_type = T;
  Array() = default;
  explicit Array(std::int64_t n, const T& x = T()) : v_(n < 0 ? 0 : (std::size_t)n, x) {}
  Array(std::initializer_list<T> il) : v_(il) {}
  std::int64_t len() const noexcept { return (std::int64_t)v_.size(); }
  std::int64_t size() const noexcept { return (std::int64_t)v_.size(); }
  bool empty() const noexcept { return v_.empty(); }
  T& operator[](std::int64_t i) {
    chk(i);
    return v_[(std::size_t)i];
  }
  const T& operator[](std::int64_t i) const {
    chk(i);
    return v_[(std::size_t)i];
  }
  void push(T x) { v_.push_back(std::move(x)); }
  T pop() {
    if (v_.empty()) fail("array", "pop()", 0, "pop() on an empty array");
    T x = std::move(v_.back());
    v_.pop_back();
    return x;
  }
  T& back() {
    if (v_.empty()) fail("array", "back()", 0, "back() on an empty array");
    return v_.back();
  }
  void clear() { v_.clear(); }
  void reserve(std::int64_t n) { v_.reserve(n < 0 ? 0 : (std::size_t)n); }
  void resize(std::int64_t n) { v_.resize(n < 0 ? 0 : (std::size_t)n); }
  void fill(const T& x) { std::fill(v_.begin(), v_.end(), x); }
  T* data() noexcept { return v_.data(); }
  const T* data() const noexcept { return v_.data(); }
  auto begin() noexcept { return v_.begin(); }
  auto end() noexcept { return v_.end(); }
  auto begin() const noexcept { return v_.begin(); }
  auto end() const noexcept { return v_.end(); }

 private:
  void chk(std::int64_t i) const {
#ifndef OQ_NO_BOUNDS
    if (__builtin_expect((std::uint64_t)i >= v_.size(), 0)) oob(i, v_.size());
#else
    (void)i;
#endif
  }
  std::vector<T> v_;
};

template <class T>
inline Array<typename ElemOf<T>::type> arr(std::initializer_list<T> il) {
  using E = typename ElemOf<T>::type;
  Array<E> a;
  a.reserve((std::int64_t)il.size());
  for (const T& x : il) a.push(E(x));
  return a;
}
template <class T = double>
inline Array<T> zeros(std::int64_t n) {
  return Array<T>(n, T());
}
template <class T>
inline Array<T> filled(std::int64_t n, T v) {
  return Array<T>(n, v);
}
template <class T>
using array = Array<T>;

// ---------------------------------------------------------------------- Buf
// Buffer milik tunggal (RAII): dibebaskan otomatis, tidak bisa disalin, selalu bounds-checked.
template <class T>
class Buf {
 public:
  explicit Buf(std::int64_t n) : p_(n > 0 ? new T[(std::size_t)n]() : nullptr), n_(n > 0 ? n : 0) {}
  Buf(Buf&&) noexcept = default;
  Buf& operator=(Buf&&) noexcept = default;
  Buf(const Buf&) = delete;
  Buf& operator=(const Buf&) = delete;
  std::int64_t len() const noexcept { return n_; }
  T& operator[](std::int64_t i) {
    chk(i);
    return p_[i];
  }
  const T& operator[](std::int64_t i) const {
    chk(i);
    return p_[i];
  }
  T* data() noexcept { return p_.get(); }
  T* begin() noexcept { return p_.get(); }
  T* end() noexcept { return p_.get() + n_; }

 private:
  void chk(std::int64_t i) const {
#ifndef OQ_NO_BOUNDS
    if (__builtin_expect((std::uint64_t)i >= (std::uint64_t)n_, 0)) oob(i, (std::size_t)n_);
#else
    (void)i;
#endif
  }
  std::unique_ptr<T[]> p_;
  std::int64_t n_;
};
template <class T>
inline Buf<T> alloc(std::int64_t n) {
  if (n < 0) fail("alloc", "alloc()", 0, "negative allocation size");
  return Buf<T>(n);
}

// -------------------------------------------------------------------- bench
struct BenchScope {
  const char* tag;
  std::chrono::steady_clock::time_point t0;
  explicit BenchScope(const char* t) : tag(t), t0(std::chrono::steady_clock::now()) {}
  ~BenchScope() {
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    ::oq::flush();
    std::fprintf(stderr, "[bench] %s: %.3f ms\n", tag, ms);
  }
};

// ------------------------------------------------------------------ numerik
inline bool near(double a, double b, double rel = 1e-9, double abs_ = 1e-12) {
  double d = std::fabs(a - b);
  return d <= abs_ || d <= rel * std::max(std::fabs(a), std::fabs(b));
}
// Neumaier summation: accumulated error is far smaller than plain summation. Result is exactly defined
// (sequential order), identical on every architecture.
inline double ksum(const Array<double>& a) {
  double s = 0.0, c = 0.0;
  for (double x : a) {
    double t = s + x;
    bool ge = std::fabs(s) >= std::fabs(x);
    double hi = ge ? s : x, lo = ge ? x : s;  // branch-free selection, same value as the textbook branches
    c += (hi - t) + lo;
    s = t;
  }
  return s + c;
}
inline double dot(const Array<double>& a, const Array<double>& b) {  // exact sequential order
  if (a.len() != b.len()) fail("dot", "dot()", 0, "vectors have different lengths");
  double s = 0.0;
  for (std::int64_t i = 0; i < a.len(); ++i) s += a[i] * b[i];
  return s;
}
// Fast variants: 16 independent lanes (GCC vector extensions -> AVX/SSE on x86_64, NEON on ARM64).
// Summation is reassociated, so the last bits differ from dot()/plain loops, but the result is
// deterministic and bit-identical on x86_64 and ARM64 (fixed lane layout, no FMA).
typedef double v4d __attribute__((vector_size(32), aligned(8)));
inline double dotf(const double* a, const double* b, std::int64_t n) {
  v4d s0 = {0, 0, 0, 0}, s1 = s0, s2 = s0, s3 = s0;
  std::int64_t i = 0;
  for (; i + 16 <= n; i += 16) {
    v4d a0, a1, a2, a3, b0, b1, b2, b3;
    std::memcpy(&a0, a + i, 32); std::memcpy(&a1, a + i + 4, 32); std::memcpy(&a2, a + i + 8, 32); std::memcpy(&a3, a + i + 12, 32);
    std::memcpy(&b0, b + i, 32); std::memcpy(&b1, b + i + 4, 32); std::memcpy(&b2, b + i + 8, 32); std::memcpy(&b3, b + i + 12, 32);
    s0 += a0 * b0; s1 += a1 * b1; s2 += a2 * b2; s3 += a3 * b3;
  }
  v4d t = (s0 + s1) + (s2 + s3);
  double r = (t[0] + t[1]) + (t[2] + t[3]);
  for (; i < n; ++i) r += a[i] * b[i];
  return r;
}
inline double dotf(const Array<double>& a, const Array<double>& b) {
  if (a.len() != b.len()) fail("dotf", "dotf()", 0, "vectors have different lengths");
  return dotf(a.data(), b.data(), a.len());
}
inline double sumf(const double* a, std::int64_t n) {
  v4d s0 = {0, 0, 0, 0}, s1 = s0, s2 = s0, s3 = s0;
  std::int64_t i = 0;
  for (; i + 16 <= n; i += 16) {
    v4d a0, a1, a2, a3;
    std::memcpy(&a0, a + i, 32); std::memcpy(&a1, a + i + 4, 32); std::memcpy(&a2, a + i + 8, 32); std::memcpy(&a3, a + i + 12, 32);
    s0 += a0; s1 += a1; s2 += a2; s3 += a3;
  }
  v4d t = (s0 + s1) + (s2 + s3);
  double r = (t[0] + t[1]) + (t[2] + t[3]);
  for (; i < n; ++i) r += a[i];
  return r;
}
inline double sumf(const Array<double>& a) { return sumf(a.data(), a.len()); }

class Rng {  // xoshiro256** : cepat, kualitas statistik baik, deterministik per seed
 public:
  explicit Rng(std::uint64_t seed = 0x9E3779B97F4A7C15ull) {
    for (auto& w : s_) {
      seed += 0x9E3779B97F4A7C15ull;
      std::uint64_t z = seed;
      z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
      z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
      w = z ^ (z >> 31);
    }
  }
  std::uint64_t next() {
    std::uint64_t r = rotl(s_[1] * 5, 7) * 9, t = s_[1] << 17;
    s_[2] ^= s_[0];
    s_[3] ^= s_[1];
    s_[1] ^= s_[2];
    s_[0] ^= s_[3];
    s_[2] ^= t;
    s_[3] = rotl(s_[3], 45);
    return r;
  }
  double uniform() { return (double)(next() >> 11) * 0x1.0p-53; }
  std::int64_t range(std::int64_t lo, std::int64_t hi) {  // [lo, hi)
    if (hi <= lo) fail("rng", "range()", 0, "empty range");
    std::uint64_t span = (std::uint64_t)(hi - lo), lim = (~span + 1) % span, x;
    do x = next();
    while (x < lim);
    return lo + (std::int64_t)(x % span);
  }

 private:
  static std::uint64_t rotl(std::uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
  std::uint64_t s_[4];
};

// ------------------------------------------------------------------ Matrix
// C = A*B with register-blocked micro-kernels (4 rows x NR columns kept in SIMD registers across the k loop).
// SIMD lanes run across *columns* only and every output element is accumulated as ((0 + a0*b0) + a1*b1) + ...
// with k ascending and separate multiply/add (no FMA), so the result is bit-identical to the naive triple
// loop and identical on every kernel (scalar, AVX2, AVX-512, NEON) and every architecture.
namespace detail {
using KernelFn = void (*)(std::int64_t kc, const double* a, std::int64_t lda, const double* bp, double* c, std::int64_t ldc);
struct Kernel {
  const char* name;
  int nr;
  KernelFn fn;
};
inline void kern_scalar(std::int64_t kc, const double* a, std::int64_t lda, const double* bp, double* c, std::int64_t ldc) {
  double acc[4][8];
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 8; ++j) acc[i][j] = c[i * ldc + j];
  for (std::int64_t k = 0; k < kc; ++k)
    for (int i = 0; i < 4; ++i) {
      const double av = a[i * lda + k];
      for (int j = 0; j < 8; ++j) acc[i][j] += av * bp[k * 8 + j];
    }
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 8; ++j) c[i * ldc + j] = acc[i][j];
}
#if defined(__x86_64__)
__attribute__((target("avx2"))) inline void kern_avx2(std::int64_t kc, const double* a, std::int64_t lda, const double* bp, double* c,
                                                       std::int64_t ldc) {
  __m256d c00 = _mm256_loadu_pd(c), c01 = _mm256_loadu_pd(c + 4);
  __m256d c10 = _mm256_loadu_pd(c + ldc), c11 = _mm256_loadu_pd(c + ldc + 4);
  __m256d c20 = _mm256_loadu_pd(c + 2 * ldc), c21 = _mm256_loadu_pd(c + 2 * ldc + 4);
  __m256d c30 = _mm256_loadu_pd(c + 3 * ldc), c31 = _mm256_loadu_pd(c + 3 * ldc + 4);
  const double *a0 = a, *a1 = a + lda, *a2 = a + 2 * lda, *a3 = a + 3 * lda;
  for (std::int64_t k = 0; k < kc; ++k) {
    const __m256d b0 = _mm256_loadu_pd(bp + k * 8), b1 = _mm256_loadu_pd(bp + k * 8 + 4);
    __m256d x = _mm256_broadcast_sd(a0 + k);
    c00 = _mm256_add_pd(c00, _mm256_mul_pd(x, b0));
    c01 = _mm256_add_pd(c01, _mm256_mul_pd(x, b1));
    x = _mm256_broadcast_sd(a1 + k);
    c10 = _mm256_add_pd(c10, _mm256_mul_pd(x, b0));
    c11 = _mm256_add_pd(c11, _mm256_mul_pd(x, b1));
    x = _mm256_broadcast_sd(a2 + k);
    c20 = _mm256_add_pd(c20, _mm256_mul_pd(x, b0));
    c21 = _mm256_add_pd(c21, _mm256_mul_pd(x, b1));
    x = _mm256_broadcast_sd(a3 + k);
    c30 = _mm256_add_pd(c30, _mm256_mul_pd(x, b0));
    c31 = _mm256_add_pd(c31, _mm256_mul_pd(x, b1));
  }
  _mm256_storeu_pd(c, c00); _mm256_storeu_pd(c + 4, c01);
  _mm256_storeu_pd(c + ldc, c10); _mm256_storeu_pd(c + ldc + 4, c11);
  _mm256_storeu_pd(c + 2 * ldc, c20); _mm256_storeu_pd(c + 2 * ldc + 4, c21);
  _mm256_storeu_pd(c + 3 * ldc, c30); _mm256_storeu_pd(c + 3 * ldc + 4, c31);
}
__attribute__((target("avx512f"))) inline void kern_avx512(std::int64_t kc, const double* a, std::int64_t lda, const double* bp, double* c,
                                                            std::int64_t ldc) {
  __m512d c00 = _mm512_loadu_pd(c), c01 = _mm512_loadu_pd(c + 8);
  __m512d c10 = _mm512_loadu_pd(c + ldc), c11 = _mm512_loadu_pd(c + ldc + 8);
  __m512d c20 = _mm512_loadu_pd(c + 2 * ldc), c21 = _mm512_loadu_pd(c + 2 * ldc + 8);
  __m512d c30 = _mm512_loadu_pd(c + 3 * ldc), c31 = _mm512_loadu_pd(c + 3 * ldc + 8);
  const double *a0 = a, *a1 = a + lda, *a2 = a + 2 * lda, *a3 = a + 3 * lda;
  for (std::int64_t k = 0; k < kc; ++k) {
    const __m512d b0 = _mm512_loadu_pd(bp + k * 16), b1 = _mm512_loadu_pd(bp + k * 16 + 8);
    __m512d x = _mm512_set1_pd(a0[k]);
    c00 = _mm512_add_pd(c00, _mm512_mul_pd(x, b0));
    c01 = _mm512_add_pd(c01, _mm512_mul_pd(x, b1));
    x = _mm512_set1_pd(a1[k]);
    c10 = _mm512_add_pd(c10, _mm512_mul_pd(x, b0));
    c11 = _mm512_add_pd(c11, _mm512_mul_pd(x, b1));
    x = _mm512_set1_pd(a2[k]);
    c20 = _mm512_add_pd(c20, _mm512_mul_pd(x, b0));
    c21 = _mm512_add_pd(c21, _mm512_mul_pd(x, b1));
    x = _mm512_set1_pd(a3[k]);
    c30 = _mm512_add_pd(c30, _mm512_mul_pd(x, b0));
    c31 = _mm512_add_pd(c31, _mm512_mul_pd(x, b1));
  }
  _mm512_storeu_pd(c, c00); _mm512_storeu_pd(c + 8, c01);
  _mm512_storeu_pd(c + ldc, c10); _mm512_storeu_pd(c + ldc + 8, c11);
  _mm512_storeu_pd(c + 2 * ldc, c20); _mm512_storeu_pd(c + 2 * ldc + 8, c21);
  _mm512_storeu_pd(c + 3 * ldc, c30); _mm512_storeu_pd(c + 3 * ldc + 8, c31);
}
#elif defined(__aarch64__)
inline void kern_neon(std::int64_t kc, const double* a, std::int64_t lda, const double* bp, double* c, std::int64_t ldc) {
  float64x2_t acc[4][4];
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) acc[i][j] = vld1q_f64(c + i * ldc + 2 * j);
  for (std::int64_t k = 0; k < kc; ++k) {
    float64x2_t b[4];
    for (int j = 0; j < 4; ++j) b[j] = vld1q_f64(bp + k * 8 + 2 * j);
    for (int i = 0; i < 4; ++i) {
      const float64x2_t x = vdupq_n_f64(a[i * lda + k]);
      for (int j = 0; j < 4; ++j) acc[i][j] = vaddq_f64(acc[i][j], vmulq_f64(x, b[j]));  // mul then add: never fused
    }
  }
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) vst1q_f64(c + i * ldc + 2 * j, acc[i][j]);
}
#endif
inline const Kernel* kernel_by_name(const char* n) {
  static const Kernel scalar{"scalar", 0, kern_scalar};
#if defined(__x86_64__)
  static const Kernel avx2{"avx2", 8, kern_avx2}, avx512{"avx512", 16, kern_avx512};
  if (!std::strcmp(n, "avx2") && __builtin_cpu_supports("avx2")) return &avx2;
  if (!std::strcmp(n, "avx512") && __builtin_cpu_supports("avx512f")) return &avx512;
#elif defined(__aarch64__)
  static const Kernel neon{"neon", 8, kern_neon};
  if (!std::strcmp(n, "neon")) return &neon;
#endif
  if (!std::strcmp(n, "scalar")) return &scalar;
  return nullptr;
}
inline const Kernel* pick_kernel() {
  if (const char* e = std::getenv("OQ_KERNEL"))
    if (const Kernel* k = kernel_by_name(e)) return k;
#if defined(__x86_64__)
  if (const Kernel* k = kernel_by_name("avx512")) return k;
  if (const Kernel* k = kernel_by_name("avx2")) return k;
#elif defined(__aarch64__)
  return kernel_by_name("neon");
#endif
  return kernel_by_name("scalar");
}
inline const Kernel*& current_kernel() {
  static const Kernel* k = pick_kernel();
  return k;
}
}  // namespace detail
// Name of the matrix kernel in use (scalar | avx2 | avx512 | neon). Override with env OQ_KERNEL for testing.
inline const char* matrix_kernel() { return detail::current_kernel()->name; }
inline bool use_matrix_kernel(const char* name) {
  if (const detail::Kernel* k = detail::kernel_by_name(name)) {
    detail::current_kernel() = k;
    return true;
  }
  return false;
}

class Matrix {
 public:
  Matrix(std::int64_t r, std::int64_t c) : r_(r), c_(c), d_((std::size_t)(r * c), 0.0) {
    if (r < 0 || c < 0) fail("matrix", "Matrix()", 0, "negative dimension");
  }
  static Matrix identity(std::int64_t n) {
    Matrix m(n, n);
    for (std::int64_t i = 0; i < n; ++i) m.d_[(std::size_t)(i * n + i)] = 1.0;
    return m;
  }
  std::int64_t rows() const { return r_; }
  std::int64_t cols() const { return c_; }
  double& operator()(std::int64_t i, std::int64_t j) {
    if ((std::uint64_t)i >= (std::uint64_t)r_ || (std::uint64_t)j >= (std::uint64_t)c_) oob(i, (std::size_t)r_);
    return d_[(std::size_t)(i * c_ + j)];
  }
  double operator()(std::int64_t i, std::int64_t j) const {
    if ((std::uint64_t)i >= (std::uint64_t)r_ || (std::uint64_t)j >= (std::uint64_t)c_) oob(i, (std::size_t)r_);
    return d_[(std::size_t)(i * c_ + j)];
  }
  const double* data() const { return d_.data(); }
  double* data() { return d_.data(); }
  Matrix t() const {
    Matrix m(c_, r_);
    for (std::int64_t i = 0; i < r_; ++i)
      for (std::int64_t j = 0; j < c_; ++j) m.d_[(std::size_t)(j * r_ + i)] = d_[(std::size_t)(i * c_ + j)];
    return m;
  }
  Matrix operator*(const Matrix& o) const {
    if (c_ != o.r_) fail("matrix", "operator*", 0, "matrix dimensions do not match");
    Matrix R(r_, o.c_);
    const std::int64_t M = r_, N = o.c_, K = c_;
    if (M == 0 || N == 0 || K == 0) return R;
    const double* A = d_.data();
    const double* B = o.d_.data();
    double* C = R.d_.data();
    const detail::Kernel* ker = detail::current_kernel();
    if (ker->nr == 0) {  // no SIMD kernel available: cache-blocked i-k-j loops (same per-element order)
      constexpr std::int64_t BS = 64;
      for (std::int64_t kk = 0; kk < K; kk += BS)
        for (std::int64_t jj = 0; jj < N; jj += BS) {
          const std::int64_t ke = std::min(kk + BS, K), je = std::min(jj + BS, N);
          for (std::int64_t i = 0; i < M; ++i) {
            double* __restrict__ rr = C + i * N;
            for (std::int64_t k = kk; k < ke; ++k) {
              const double av = A[i * K + k];
              const double* __restrict__ bb = B + k * N;
              for (std::int64_t j = jj; j < je; ++j) rr[j] += av * bb[j];
            }
          }
        }
      return R;
    }
    const int NR = ker->nr;
    constexpr std::int64_t KC = 256;
    std::vector<double> bp((std::size_t)(KC * NR));
    for (std::int64_t j0 = 0; j0 < N; j0 += NR) {
      const int nr = (int)std::min<std::int64_t>(NR, N - j0);
      for (std::int64_t k0 = 0; k0 < K; k0 += KC) {
        const std::int64_t kc = std::min<std::int64_t>(KC, K - k0);
        for (std::int64_t k = 0; k < kc; ++k) {  // pack B[k0.., j0..] into kc x NR (zero padded)
          const double* src = B + (k0 + k) * N + j0;
          double* dst = &bp[(std::size_t)(k * NR)];
          int j = 0;
          for (; j < nr; ++j) dst[j] = src[j];
          for (; j < NR; ++j) dst[j] = 0.0;
        }
        for (std::int64_t i0 = 0; i0 < M; i0 += 4) {
          const int mr = (int)std::min<std::int64_t>(4, M - i0);
          const double* a = A + i0 * K + k0;
          double* c = C + i0 * N + j0;
          if (mr == 4 && nr == NR) {
            ker->fn(kc, a, K, bp.data(), c, N);
          } else {  // edges: same per-element order, scalar
            for (int ii = 0; ii < mr; ++ii)
              for (int jj = 0; jj < nr; ++jj) {
                double sacc = c[ii * N + jj];
                for (std::int64_t k = 0; k < kc; ++k) sacc += a[ii * K + k] * bp[(std::size_t)(k * NR + jj)];
                c[ii * N + jj] = sacc;
              }
          }
        }
      }
    }
    return R;
  }

 private:
  std::int64_t r_, c_;
  std::vector<double> d_;
};

// malloc'd copy of a string for C callers (the caller releases it with free() / <lib>_free()).
inline char* dup_cstr(const std::string& s) {
  char* p = static_cast<char*>(std::malloc(s.size() + 1));
  if (!p) fail("alloc", "dup_cstr()", 0, "out of memory");
  std::memcpy(p, s.data(), s.size());
  p[s.size()] = 0;
  return p;
}

inline std::int64_t now_ns() {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

}  // namespace oq
