# 1. Getting started

## Requirements
- Linux on x86_64 or ARM64 (aarch64).
- `g++` 11 or newer (full C++20 and floating-point `std::to_chars` are required). Tested with g++ 13.3.
- GNU `binutils` (the assembler is used to embed the runtime into the compiler with `.incbin`).
- Optional: `aarch64-linux-gnu-g++` / `x86_64-linux-gnu-g++` for cross-compiling, and `qemu-user` to run foreign-architecture binaries.

Run `./quaO doctor` after building to check everything (g++, version, runtime, LTO, sanitizers, PGO, cross compilers, qemu).

## Building the compiler
```
tar xzf objective-quartz.tar.gz
cd objq
./build.sh
```
`build.sh` compiles `src/main.cpp` into `./quaO` and creates `./qua` (a symlink; copied instead when the filesystem has no symlink support). `qua` and `quaO` are the same program: both accept every command.

If the folder lives on storage without symlink or execute-permission support (exFAT, NTFS, some Android storage), move it to a Linux home directory such as `~/objq`.

## Your first program
Save as `hello.obq`:
```
#include<stdio.h>
#include<iostream>
int main:
  printf/n("hello world")
return end
```
```
./quaO compile hello.obq     # produces ./hello
./hello
./quaO run hello.obq         # compile, then run
./quaO see-proces hello.obq --run   # watch every step of compiling and running
```
Every program must start with the two lines `#include<stdio.h>` and `#include<iostream>`, then `int main:`, and end with `return end`.

While compiling you see the six CLLM stages:
```
[CLLM 1/6] check source (borrow + logic checker)            ok  (0.6 ms)
[CLLM 2/6] construct C++ from keywords                      ok  (0.0 ms)
[CLLM 3/6] install Objective-Quartz runtime                 ok  (0.1 ms)
[CLLM 4/6] verify C++ (syntax/variables/types)              ok  (905.0 ms)
[CLLM 5/6] optimise (1 iterations, fold=0 merge=0 ...)      ok  (...)
[CLLM 6/6] gcc x86_64                                       ok  (...)
```
The generated C++ is kept in `.quaO-build/<name>/<name>.cpp` next to your source (see also `quaO emit hello.obq`). To see what each stage actually does, use [`quaO see-proces`](09-see-proces.md).

## A quick tour

### Variables and types
Every variable is created with `var`, then its **type is declared manually** with `set` in the same block, after the `var`:
```
var age = 21
set(age == int) = true
var height = 1.75
set(height == number) = true
var name = "Rina"
set(name == strings) = true
printf/n(name age height)       # Rina 21 1.75   (arguments are separated by spaces)
```
Without `set` the compiler rejects the program with `E-TYPE`. An initial value is mandatory (M17). Full list of types in the [language reference](02-language-reference.md).

### Branches and loops
```
if age >= 17:
  printf/n("adult")
elseif age >= 12:
  printf/n("teen")
else:
  printf/n("child")
end

repeat(3):
  printf("*")
end
printf/n("")

range(i, 1, 6):
  print(i)
end
printf/n("")

when age:
  is 17, 18:
    printf/n("just 17-18")
  else:
    printf/n("other")
end
```
Every block is closed with `end`. `when` must have an `else:` arm.

### Functions
```
func(square(i64 x)) -> i64:
  return x * x
end
printf/n(square(12))
```
Functions may be written inside `main` or at top level. A function written inside `main` cannot see the locals of `main`.

### Memory
```
var p = new int(41)
set(p == int*) = true
*p = *p + 1
printf/n(*p)
delete p                 # without this line: error M02 (leak)
```
Or use an automatic buffer that never needs releasing:
```
own buf = alloc(i64, 1000)
buf[0] = 10
printf/n(buf.len())
```

### Arrays
```
var a = [3, 1, 4]
set(a == array) = true
a.push(9)
printf/n(a.len() a[3])        # 4 9
```

### Libraries (.obh)
`math.obh` (may contain only `func`, `const var`, `#include`, `#use`):
```
func(square(i64 x)) -> i64:
  return x * x
end
```
Program:
```
#include<stdio.h>
#include<iostream>
#use(math.obh)
int main:
  printf/n(square(5))
return end
```

### Projects with .Qmake
```
./quaO init project
./qua make project/project.Qmake
```
The `.Qmake` format is in the [CLI reference](04-cli-reference.md#qmake).

## Reading error messages
```
tests/fail/M03_double_delete.obq:8: error[M03]: double delete: 'p' was already released
```
Format: `file:line:` `error|warning` `[CODE]` message. The code names one rule: `./quaO explain M03`, or see the [rule reference](03-rules.md). Errors that gcc reports for raw C++ lines carry `.obq` line numbers (the compiler inserts `#line` directives).

## Checking for leaks and overflows at run time
```
./quaO verify hello.obq
```
Builds with AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer, runs the program and reports the result. (In environments that forbid `ptrace`, LeakSanitizer may be unable to run; the command tells you when that happens, and ASan/UBSan stay active.)

## Compiling for another architecture
The host architecture is detected automatically. For another target:
```
./quaO compile app.obq --arch arm64  --cxx aarch64-linux-gnu-g++ --isa v8a --static -o app_arm64
./quaO compile app.obq --arch x86_64 --cxx x86_64-linux-gnu-g++  --isa v3  --static -o app_x64
qemu-aarch64 ./app_arm64
```
`--isa`: arm64 `native|v8a|v9a`; x86_64 `native|v2|v3|v4`. `native` tunes for the build machine's CPU, so the binary is **not portable** to other CPUs; use `v8a`/`v9a`/`v2`.. for distribution.

## Troubleshooting
| Symptom | Cause / fix |
|---|---|
| `Failed to create symbolic link` | The filesystem has no symlinks. The current `build.sh` copies instead; move the folder to a Linux filesystem if it still fails. |
| `E-TYPE: type 'x' has no manual type declaration` | Add `set(x == type) = true` after `var x`. |
| `program must start with '#include<stdio.h>' ...` | Add the two `#include` lines at the top of the file. |
| `target arm64 differs from host` | Pass `--cxx` with a cross compiler. |
| `C++ verification failed` | A C++ error on a raw line; the gcc message points at the `.obq` line. |
