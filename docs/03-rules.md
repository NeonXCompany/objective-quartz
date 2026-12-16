# Rule reference

This document is generated from the rules that are actually implemented in the compiler (`src/rules.hpp`). Each "rejected example" is a real file from `tests/fail/` (or `tests/shared-fail/`), and each compiler message is the real output of `quaO check` (or `quaO shared-compile`) on that file; all of them run on every `quaO test`.

Total: **31 memory rules, 33 logic rules, 4 shared-library rules, 15 speed rules**.

Diagnostic format: `file:line: error[CODE]: message`. One code is one rule. `quaO explain CODE` prints a summary in the terminal.

Examples below omit the two mandatory lines `#include<stdio.h>` and `#include<iostream>` that every program must start with.

Non-rule diagnostics: `E-SYNTAX` (malformed OQ statement), `E-TYPE` (a `var` without `set(name == type) = true`), `E-TOP` (statement outside `main`/`func`), `E-OBH` (a `.obh` file containing anything but functions/consts/includes), `E-USE` (a `#use` file is missing or circular).


## Memory rules (borrow checker)

The borrow checker tracks **ownership** of every pointer created by `var p = new ...`, `malloc/calloc`, a function returning `T*`, or a parameter declared `own T* p`. Each owner is in one of four states: *Owned* (must be released or moved), *Freed*, *Moved*, or *None* (not an owner). States are followed through `if/elseif/else/when`, every kind of loop, `stop`, `next`, `return` and `exit/abort`. At every exit from a scope, an owner that is still *Owned* is a leak. `own x = alloc(T, n)` is an RAII buffer (released automatically, always bounds-checked) and needs no tracking.

Limits: this is not Rust-style lifetime inference. Pointers stored inside structs or containers, and aliases through references, are not tracked. Raw C++ lines get partial checks only.


### M01 - new may only be bound directly to a variable (var p = new T / p = new T)

Rejected example:

```
int main:
  std::cout << (new int(3)) << 1
return end
```

Compiler message:

```
error[M01]: new must be bound directly to a variable (var p = new T / p = new T); do not use it as an argument/expression
```

Fix: var p = new int


### M02 - an allocation (new/malloc) must be released before its variable leaves scope (memory leak)

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  printf/n(*p)
return end
```

Compiler message:

```
error[M02]: leak: 'p' is allocated here but never released (delete/free/move) before leaving scope
```

Fix: delete p


### M03 - double delete / double free

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  delete p
  delete p
return end
```

Compiler message:

```
error[M03]: double delete: 'p' was already released
```

Fix: remove one of them


### M04 - using a pointer after delete/free (use-after-free)

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  delete p
  printf/n(*p)
return end
```

Compiler message:

```
error[M04]: 'p' used after delete/free (use-after-free)
```

Fix: do not use p again


### M05 - delete/free on something that is not an owner (never allocated here, already moved, or not a plain variable)

Rejected example:

```
int main:
  var x = 1
  set(x == int) = true
  var q = &x
  set(q == int*) = true
  delete q
return end
```

Compiler message:

```
error[M05]: delete on 'q' which is not an owner (not allocated here)
```

Fix: only delete owners


### M06 - an owning pointer is overwritten without being released (leak)

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  p = new int(2)
  delete p
return end
```

Compiler message:

```
error[M06]: 'p' still holds an allocation (line 5) and is then overwritten - leak
```

Fix: delete p first


### M07 - return/exit/abort while an owner is still alive (leak)

Rejected example:

```
func(f(int n)) -> int:
  var p = new int(1)
  set(p == int*) = true
  if n > 0:
    return 1
  end
  delete p
  return 0
end
int main:
  var r = f(1)
  set(r == int) = true
  printf/n(r)
return end
```

Compiler message:

```
error[M07]: leak: 'p' (allocated at line 5) is still alive at return
```

Fix: delete p before return


### M08 - stop/next leaves a scope that still holds a live owner

Rejected example:

```
int main:
  loop:
    var p = new int(1)
    set(p == int*) = true
    stop
  end
return end
```

Compiler message:

```
error[M08]: leak: 'p' (allocated at line 6) is still alive at stop
```

Fix: delete p before stop


### M09 - ownership state differs between branches of if/when/loop exit (leaks or double frees on some paths)

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  var c = 1
  set(c == int) = true
  if c > 0:
    delete p
  end
return end
```

Compiler message:

```
error[M09]: ownership state of 'p' differs between branches - leak or double free on some paths
```

Fix: release in every branch


### M10 - ownership state changes on every loop iteration (leak or double free)

Rejected example:

```
int main:
  var i = 0
  set(i == int) = true
  var p = new int(1)
  set(p == int*) = true
  while i < 3:
    delete p
    i = i + 1
  end
return end
```

Compiler message:

```
error[M10]: ownership state of 'p' changes on every loop iteration (leak or double free) - allocate and release in the same iteration
```

Fix: allocate and free inside the same iteration


### M11 - delete vs delete[] does not match new vs new[]

Rejected example:

```
int main:
  var p = new int[3]
  set(p == int*) = true
  delete p
return end
```

Compiler message:

```
error[M11]: 'p' was allocated with new[] - use delete[]
```

Fix: delete[] p


### M12 - new/malloc mixed with free/delete

Rejected example:

```
int main:
  var p = (int*)malloc(8)
  set(p == int*) = true
  delete p
return end
```

Compiler message:

```
error[M12]: 'p' was allocated with malloc - release it with free()
```

Fix: pair them correctly


### M13 - using a variable after move()

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  var q = move(p)
  set(q == int*) = true
  printf/n(*p)
  delete q
return end
```

Compiler message:

```
error[M13]: 'p' used after being moved
```

Fix: use q


### M14 - copying an owning pointer (two owners means double free); use move()

Rejected example:

```
int main:
  var p = new int(1)
  set(p == int*) = true
  var q = p
  set(q == int*) = true
  delete p
return end
```

Compiler message:

```
error[M14]: copying owning pointer 'p' (two owners means double free) - use move(p)
```

Fix: q = move(p)


### M15 - literal index outside an own/alloc buffer

Rejected example:

```
int main:
  own b = alloc(i64, 8)
  b[10] = 1
  printf/n(b[0])
return end
```

Compiler message:

```
error[M15]: index 10 is outside the bounds of buffer 'b' (length 8)
```

Fix: index < length


### M16 - returning the address of a local variable (dangling pointer)

Rejected example:

```
func(f(int a)):
  return &a
end
int main:
  var r = f(3)
  set(r == int*) = true
  printf/n(r)
return end
```

Compiler message:

```
error[M16]: return address of local variable '
```

Fix: return the value


### M17 - variable without an initial value (garbage value)

Rejected example:

```
int main:
  var x
  set(x == int) = true
  printf/n(x)
return end
```

Compiler message:

```
error[M17]: variable 'x' has no initial value (garbage value) - write: var x = value
```

Fix: var x = 0


### M18 - variable declared but never used (bloat)

Rejected example:

```
int main:
  var x = 1
  set(x == int) = true
return end
```

Compiler message:

```
error[M18]: variable 'x' is never used (bloat)
```

Fix: remove the variable


### M19 - shadowing: a variable hides one from an outer scope

Rejected example:

```
int main:
  var x = 1
  set(x == int) = true
  if x > 0:
    var x = 2
    set(x == int) = true
    printf/n(x)
  end
return end
```

Compiler message:

```
error[M19]: 'x' hides a variable from an outer scope (line 5)
```

Fix: rename it


### M20 - stack array larger than 1 MiB (stack overflow)

Rejected example:

```
int main:
  int a[2000000];
  a[0] = 1
return end
```

Compiler message:

```
error[M20]: stack array of 8000000 bytes (> 1 MiB) risks stack overflow - use alloc()
```

Fix: own a = alloc(i32, n)


### M21 - variable-length array on the stack (VLA)

Rejected example:

```
int main:
  var n = 5
  set(n == int) = true
  int a[n];
  a[0] = n
return end
```

Compiler message:

```
error[M21]: variable-length array 'a[n]' on the stack (VLA) - use own a = alloc(type, n)
```

Fix: own a = alloc(i32, n)


### M22 - unsafe libc function: gets strcpy strcat sprintf vsprintf alloca

Rejected example:

```
int main:
  char d[8];
  strcpy(d, "hi")
return end
```

Compiler message:

```
error[M22]: strcpy() is unsafe (overflow/stack) - use snprintf / std::string / alloc()
```

Fix: snprintf / std::string


### M23 - goto / setjmp / longjmp (they skip cleanup)

Rejected example:

```
int main:
  goto fim
  printf/n("x")
return end
```

Compiler message:

```
error[M23]: goto is forbidden (it skips memory cleanup)
```

Fix: ordinary control flow


### M24 - reinterpret_cast (unsafe aliasing)

Rejected example:

```
int main:
  var f = 1.5
  set(f == number) = true
  auto p = reinterpret_cast<long*>(&f)
  printf/n(*p)
return end
```

Compiler message:

```
error[M24]: reinterpret_cast is forbidden (unsafe aliasing)
```

Fix: static_cast / memcpy


### M25 - p = realloc(p, n) leaks the old block when it fails

Rejected example:

```
int main:
  var p = (int*)malloc(8)
  set(p == int*) = true
  p = realloc(p, 16)
  free(p)
return end
```

Compiler message:

```
error[M25]: 'p = realloc(p, ...)' leaks the old block on failure - use a temporary pointer
```

Fix: use a temporary pointer


### M26 - delete/free on an own buffer (it is released automatically)

Rejected example:

```
int main:
  own b = alloc(i64, 4)
  b[0] = 1
  free(b)
return end
```

Compiler message:

```
error[M26]: 'b' is an own buffer (released automatically) - do not free
```

Fix: remove free(b)


### M27 - mutable global variables are forbidden (const/constexpr only)

Rejected example:

```
var g = 1
set(g == int) = true
int main:
  printf/n(g)
return end
```

Compiler message:

```
error[M27]: global variables must be const/constexpr (mutable globals are forbidden)
```

Fix: const var g = 1


### M28 - alloc() with a literal size <= 0

Rejected example:

```
int main:
  own b = alloc(i64, 0)
  printf/n(b.len())
return end
```

Compiler message:

```
error[M28]: alloc() with literal size 0 (must be > 0)
```

Fix: size > 0


### M29 - scanf/sscanf with %s and no width (buffer overflow)

Rejected example:

```
int main:
  char buf[16];
  scanf("%s", buf)
return end
```

Compiler message:

```
error[M29]: scanf with %s and no width causes a buffer overflow
```

Fix: input() / %31s


### M30 - pointer arithmetic on an owning pointer (loses the original address)

Rejected example:

```
int main:
  var p = new int[4]
  set(p == int*) = true
  p++
  delete[] p
return end
```

Compiler message:

```
error[M30]: pointer arithmetic on owner 'p' loses the original address (delete becomes wrong)
```

Fix: use a non-owning copy


### M31 - new inside a raw C++ declaration is not tracked by the borrow checker

Rejected example:

```
int main:
  int* p = new int;
  *p = 1
return end
```

Compiler message:

```
error[M31]: new in a raw C++ declaration is not tracked - write: var name = new ...  (+ set(name == type*) = true)
```

Fix: var p = new int


## Logic rules (logic checker)

The logic checker inspects expressions, conditions, loops, literal types and block structure. Everything is static (the program is never run) and works on the whole source after `#use` files are merged.


### L01 - constant division/modulo by zero

Rejected example:

```
int main:
  var x = 5 / 0
  set(x == int) = true
  printf/n(x)
return end
```

Compiler message:

```
error[L01]: constant division/modulo by zero
```

Fix: change the divisor


### L02 - assignment '=' inside a condition

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  if a = 3:
    printf/n(a)
  end
return end
```

Compiler message:

```
error[L02]: assignment '=' inside a condition - did you mean '=='?
```

Fix: if (a == b):


### L03 - constant condition (always true/false)

Rejected example:

```
int main:
  if 1 == 2:
    printf/n("x")
  end
return end
```

Compiler message:

```
error[L03]: constant condition (always false): 1 == 2
```

Fix: remove the condition


### L04 - same operand on both sides (x == x, x - x, ...)

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  if a == a:
    printf/n(a)
  end
return end
```

Compiler message:

```
error[L04]: same operand on both sides of '==' (a == a)
```

Fix: check the operands


### L05 - == / != on floating-point numbers (float/number)

Rejected example:

```
int main:
  var f = 0.5
  set(f == number) = true
  if f == 0.1:
    printf/n(f)
  end
return end
```

Compiler message:

```
error[L05]: comparison '==' on floating-point numbers is unreliable - use oq::near(a, b)
```

Fix: if oq::near(x, 0.1):


### L06 - unreachable code after return/stop/next/unreachable

Rejected example:

```
int main:
  loop:
    stop
    printf/n("never")
  end
return end
```

Compiler message:

```
error[L06]: unreachable code (after return/stop/next/exit)
```

Fix: delete the dead code


### L07 - infinite loop with no exit (stop/return/exit)

Rejected example:

```
int main:
  loop:
    printf/n("x")
  end
return end
```

Compiler message:

```
error[L07]: infinite loop with no exit (add stop / return / exit)
```

Fix: add a stop


### L08 - literal outside the range of its type

Rejected example:

```
int main:
  var x = 3000000000
  set(x == int) = true
  printf/n(x)
return end
```

Compiler message:

```
error[L08]: value 3000000000 is outside the range of type 'int' [-2147483648, 2147483647]
```

Fix: use i64


### L09 - shift count outside the bit width

Rejected example:

```
int main:
  var x = 1
  set(x == i64) = true
  var y = x << 70
  set(y == i64) = true
  printf/n(y)
return end
```

Compiler message:

```
error[L09]: shift << sebesar 70 is outside the bit width (64)
```

Fix: shift by less than the type width


### L10 - wrong number of arguments in a func call

Rejected example:

```
func(f(i64 a)) -> i64:
  return a
end
int main:
  printf/n(f(1, 2))
return end
```

Compiler message:

```
error[L10]: func 'f' needs 1 arguments, called with 2
```

Fix: match the parameters


### L11 - func defined twice

Rejected example:

```
func(f(i64 a)) -> i64:
  return a
end
func(f(i64 a)) -> i64:
  return a + 1
end
int main:
  printf/n(f(1))
return end
```

Compiler message:

```
error[L11]: func 'f' is already defined at tests/fail/L11_dup_func.obq:4
```

Fix: keep one definition


### L12 - func never called (bloat; not applied to .obh files)

Rejected example:

```
func(tak_terpakai(i64 a)) -> i64:
  return a
end
int main:
  printf/n("x")
return end
```

Compiler message:

```
error[L12]: func 'tak_terpakai' is never called (bloat)
```

Fix: remove the func


### L13 - duplicate variable declaration in the same scope

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  var a = 2
  set(a == int) = true
  printf/n(a)
return end
```

Compiler message:

```
error[L13]: variable 'a' is already declared in this scope (line 5)
```

Fix: use another name


### L14 - set() without a matching var, not '= true', or invalid type

Rejected example:

```
int main:
  set(z == int) = true
  printf/n("x")
return end
```

Compiler message:

```
error[L14]: set() for 'z' has no earlier 'var z' in the same block
```

Fix: declare the var first


### L15 - duplicate set() for the same variable

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  set(a == i64) = true
  printf/n(a)
return end
```

Compiler message:

```
error[L15]: duplicate set() for variable 'a' in the same block
```

Fix: keep one set


### L16 - write to a const variable

Rejected example:

```
int main:
  const var c = 1
  set(c == int) = true
  c = 2
  printf/n(c)
return end
```

Compiler message:

```
error[L16]: 'c' is const - it cannot be changed
```

Fix: drop const


### L17 - set() type does not match the literal initial value

Rejected example:

```
int main:
  var s = 5
  set(s == strings) = true
  printf/n(s)
return end
```

Compiler message:

```
error[L17]: type strings does not match the numeric value 5
```

Fix: make the types agree


### L18 - 'return' inside main (end main with 'return end', or call exit())

Rejected example:

```
int main:
  return 1
return end
```

Compiler message:

```
error[L18]: 'return' is not allowed inside main - end main with 'return end' or use exit(code)
```

Fix: exit(1)


### L19 - broken block structure: extra/missing end, code after return end, missing required includes

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  if a > 0:
    printf/n(a)
return end
```

Compiler message:

```
error[L19]: 'return end' before all blocks were closed with 'end'
```

Fix: close blocks with end


### L20 - else/elseif/is in the wrong place or after else

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  else:
    printf/n(a)
  end
return end
```

Compiler message:

```
error[L20]: else without a matching 'if'
```

Fix: fix the order


### L21 - empty block

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  if a > 0:
  end
  printf/n(a)
return end
```

Compiler message:

```
error[L21]: empty block (no statements)
```

Fix: fill the block or remove it


### L22 - chained comparison a < b < c (mathematically wrong)

Rejected example:

```
int main:
  var x = 5
  set(x == int) = true
  if 0 < x < 10:
    printf/n(x)
  end
return end
```

Compiler message:

```
error[L22]: chained comparison (a < b < c) is mathematically wrong - split it with 'and'
```

Fix: 0 < x and x < 10


### L23 - off-by-one: i <= x.len() / x.size()

Rejected example:

```
int main:
  var a = [1, 2, 3]
  set(a == array) = true
  for (int i = 0; i <= a.len(); i++):
    printf/n(a[i])
  end
return end
```

Compiler message:

```
error[L23]: off-by-one: 'i <= a.len()' skips past the last element - use '<'
```

Fix: i < a.len()


### L24 - !a == b (precedence: (!a) == b)

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  var b = 2
  set(b == int) = true
  if !a == b:
    printf/n(a)
  end
return end
```

Compiler message:

```
error[L24]: '!a == ...' is read as (!a) == b - use !(a == b)
```

Fix: !(a == b)


### L25 - & / | used between comparisons (wrong precedence)

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  var b = 2
  set(b == int) = true
  if a == 1 & b == 2:
    printf/n(a)
  end
return end
```

Compiler message:

```
error[L25]: '&' used between comparisons - wrong precedence; use &&
```

Fix: use &&


### L26 - integer division of literals assigned to a floating type is truncated

Rejected example:

```
int main:
  var h = 1 / 2
  set(h == number) = true
  printf/n(h)
return end
```

Compiler message:

```
error[L26]: pembagian integer 1/2 is truncated before becoming floating point - write 1.0/2
```

Fix: 1.0/2


### L27 - wrong for-loop direction (infinite loop or wrap-around)

Rejected example:

```
int main:
  for (int i = 0; i < 10; i--):
    printf/n(i)
  end
return end
```

Compiler message:

```
error[L27]: loop 'i' dihitung turun tapi kondisinya '<' - infinite loop or wrap-around
```

Fix: i++


### L28 - unsigned < 0 (always false) or >= 0 (always true)

Rejected example:

```
int main:
  var u = 5
  set(u == u32) = true
  if u < 0:
    printf/n(u)
  end
return end
```

Compiler message:

```
error[L28]: 'u' is unsigned: comparison '< 0' selalu false
```

Fix: review the logic


### L29 - duplicate elseif condition

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  if a > 5:
    printf/n("a")
  elseif a > 5:
    printf/n("b")
  else:
    printf/n("c")
  end
return end
```

Compiler message:

```
error[L29]: duplicate elseif condition: a > 5
```

Fix: remove the duplicate


### L30 - when: duplicate 'is' value, or no 'else' (incomplete)

Rejected example:

```
int main:
  var a = 1
  set(a == int) = true
  when a:
    is 1:
      printf/n("satu")
    is 2:
      printf/n("dua")
  end
return end
```

Compiler message:

```
error[L30]: incomplete when: add an 'else:' arm
```

Fix: add else:


### L31 - repeat/range with a literal count <= 0, or an empty range

Rejected example:

```
int main:
  repeat(0):
    printf/n("x")
  end
return end
```

Compiler message:

```
error[L31]: repeat(0) never runs (count <= 0)
```

Fix: count > 0


### L32 - self-assignment (x = x)

Rejected example:

```
int main:
  var x = 1
  set(x == int) = true
  x = x
  printf/n(x)
return end
```

Compiler message:

```
error[L32]: assignment ke diri sendiri: x = x
```

Fix: remove it


### L33 - comparison used as a statement (no effect)

Rejected example:

```
int main:
  var x = 1
  set(x == int) = true
  x == 5
  printf/n(x)
return end
```

Compiler message:

```
error[L33]: comparison used as a statement (no effect): x == 5
```

Fix: if x == 5:


## Shared-library rules (shared-compile)

These rules apply only to `.obh` libraries compiled with `quaO shared-compile` ([guide](10-shared-libraries.md)). They keep the C ABI and the manual-memory conventions unambiguous. Names starting with `_` are internal and exempt.


### X01 - an exported func must declare explicit C-ABI types: every parameter typed, a '-> type' return, and only scalar, strings or scalar-pointer types

Rejected example:

```
func(f(i64 x)):
  printf/n(x)
end
```

Compiler message:

```
error[X01]: exported func 'f' needs an explicit return type: write '-> type' (or '-> void')
```

Fix: func(f(i64 x)) -> i64:


### X02 - an exported func may not return a raw pointer (ownership across the library boundary would be ambiguous)

Rejected example:

```
func(f()) -> i64*:
  return nullptr
end
```

Compiler message:

```
error[X02]: exported func 'f' returns a raw pointer - return strings, or fill a caller-provided buffer
```

Fix: return strings, or fill a caller-provided buffer


### X03 - an exported func may not take an 'own' pointer parameter (the caller and the library would disagree about who frees it)

Rejected example:

```
func(f(own i64* p)) -> void:
  delete p
end
```

Compiler message:

```
error[X03]: exported func 'f': parameter 'p' is 'own' - ownership cannot cross the library boundary
```

Fix: take a borrowed pointer + length


### X04 - names starting with oq_ are reserved for the runtime

Rejected example:

```
func(oq_add(i64 a)) -> i64:
  return a
end
```

Compiler message:

```
error[X04]: 'oq_add' starts with oq_, which is reserved for the runtime
```

Fix: rename the function


## Speed rules

Speed rules are not rejections; they are transformations and configuration choices the compiler applies. `quaO see-proces` shows each rewrite as it happens, and `quaO passes file.obq` reports how often each pass fired on your program.


### S01 - constant folding of var initial values (2*3+1 becomes 7)

Initial values of `var` that are entirely constant are computed at compile time: `var x = 2 * 3 + 1` becomes `int x = 7;`. Integer results that do not fit in `int` are not folded (left to gcc), and floating-point values are never folded into integer-typed variables.


### S02 - consecutive literal prints are merged into one fwrite

Consecutive `print/printf/write` statements with literal-only arguments inside one block are merged into a single `oq::put("a" "\n" "b" "\n")`, so only one output call happens.


### S03 - std::endl becomes '\n' (no forced flush)

`std::endl` on raw C++ lines becomes `'\n'`. `endl` forces a flush on every line; output is still flushed at exit and before reading `cin`/`input()`.


### S04 - strings parameters become const std::string&, array parameters become forwarding references (no copies)

Parameters of type `strings` are emitted as `const std::string&`, and `array` / untyped parameters as `auto&&`, so nothing is copied.


### S05 - every func becomes static inline (internal linkage, full inlining)

Every `func` is emitted `static inline` (internal linkage) so gcc can inline freely and drop unused functions.


### S06 - small funcs (<= 4 statements, no blocks, not recursive) get always_inline

A `func` with 1 to 4 statements, no blocks or `check`, and no recursion gets `__attribute__((always_inline))`.


### S07 - failure paths of check() and bounds checks are cold + noinline

The failure paths of `check()`, `unreachable` and array/buffer bounds checks call functions marked `cold` + `noinline` with `__builtin_expect`, keeping the hot path small.


### S08 - repeat/range evaluate their bounds once and use i64 counters

`repeat(n)` and `range(i,a,b)` evaluate their bounds once into `i64` temporaries instead of re-evaluating them each iteration.


### S09 - print = one fwrite per call, numbers formatted with to_chars

Printing formats numbers with a two-digit lookup table (integers) or `std::to_chars` (floating point: the shortest representation that reads back exactly), straight into a buffer. When stdout is a file or pipe and the program uses no other stdout writer, the buffer is a private 64 KiB one written with `write(2)`; otherwise one `fwrite_unlocked` per call goes into the normal stdio buffer, preserving exact ordering with `cout`/`printf`.


### S10 - per-architecture gcc flags: -O3 -march/-mcpu -flto -fno-plt -fomit-frame-pointer ...

The driver picks flags from `uname`: x86_64 `-march=native -mtune=native`; arm64 `-mcpu=native` (or `-march=armv8-a` / `armv9-a`), plus `-O3 -flto -fno-plt -fomit-frame-pointer -fno-semantic-interposition -fstrict-aliasing -fno-math-errno -ffp-contract=off`. `-ffp-contract=off` is deliberate: it keeps floating-point results identical across architectures. `--isa portable` selects the architecture baseline (used by default for shared libraries); the runtime still chooses SIMD kernels at run time.


### S11 - gc-sections + function-sections (small binaries)

`-ffunction-sections -fdata-sections -Wl,--gc-sections` drop unused functions and data from the binary.


### S12 - optional two-stage PGO (--pgo): instrument, train, rebuild (neutral or slower on this repo's benchmarks, measure first)

`--pgo`: build an instrumented binary, run it (empty stdin, 120 s limit) to collect a profile, then rebuild using the profile. It is optional because on this repository's benchmarks it was neutral or slower; measure on your own program.


### S13 - warning: std::list / std::function / shared_ptr are slow

A **warning** (not an error) is emitted when a raw C++ line uses `std::list`, `std::function`, `std::shared_ptr` or `std::make_shared`. Real example: `tests/warn/S13_std_list.obq`.


### S14 - optimizer passes repeat until convergence (max 500 rounds)

Passes S01-S03 repeat until nothing changes any more (at most 500 rounds). `quaO see-proces` shows every rewrite and the iteration count; `quaO passes file.obq` gives totals.


### S15 - Matrix::operator* is cache-blocked with identical summation order (bit-identical results)

`oq::Matrix::operator*` uses register-blocked SIMD micro-kernels (AVX-512 or AVX2 chosen at run time on x86_64, NEON on ARM64, scalar blocked loops elsewhere). Lanes run across columns only and each element is accumulated as `((0 + a0*b0) + a1*b1) + ...` with separate multiply and add (never FMA), so the result is bit-identical to the naive product and to every other kernel. `tests/rt/matmul_exact.cpp` checks this bit for bit.
