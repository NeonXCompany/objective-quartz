# 9. `see-proces` - watch the compile and run process

`quaO see-proces` runs the real compiler pipeline and prints, stage by stage, what actually happens: which statements were recognised, every ownership state change the borrow checker makes, the C++ generated for each statement, every optimiser rewrite, the exact gcc command, and (with `--run`) the process that executes your program. Nothing is simulated: every line comes from the compiler's own data while it works.

```
quaO see-proces file.obq [--run] [--brief] [--only N] [build options] [-- program args]
```
| Option | Meaning |
|---|---|
| `--run` | after compiling, run the program as a child process and report its pid, exit status/signal, wall/user/system time and peak memory |
| `--brief` | one summary block per stage (no statement table, no per-statement trace, no C++ listing) |
| `--only N` | show only stage `N` (1-6). Earlier stages still execute (they are needed) but are not printed; later stages are skipped. With `--run`, `--only 6` still runs the program |
| build options | the same as `compile`: `--arch --isa --cxx --pgo --unsafe-fast --no-lto --static -o` |
| `-- args` | everything after `--` is passed to your program |

The compiled binary is written to `.quaO-build/<name>/<name>.bin` unless you pass `-o`.

## What each stage shows
| Stage | You see |
|---|---|
| **1 check source** | `1.1` files loaded (`#use` expanded) and how many source lines; `1.2` every statement with its line, context (`top`/`main`/`func`), block depth and recognised kind; `1.3` each variable bound to its manually declared type; `1.4` the borrow/logic checker trace (below); `1.5` error/warning totals |
| **2 construct C++** | the generated prelude, then for every OQ statement the C++ it became (`OQ line => C++`) |
| **3 install runtime** | where the embedded runtime was written, its size, what it contains, and the size of the generated C++ |
| **4 verify C++** | the exact `g++ -fsyntax-only` command, its exit code and any compiler output |
| **5 optimise** | the passes, every rewrite as it happens, the iteration count until convergence, and a before/after diff of the generated C++ |
| **6 machine code** | host/target/ISA, the exact gcc command, how long it took, any gcc output, and the final binary size |
| **RUN** (`--run`) | the command, the program's own output between markers, then pid, exit code or killing signal, wall/user/system time, peak memory |

### Reading the stage 1 trace
Each statement gets a header line `L<line> <kind> <source>`, followed by events caused by that statement:

| Symbol | Meaning |
|---|---|
| `+ declare 'x' : type` | a variable entered the current scope (with its ownership state when it is an owner) |
| `~ 'p': Owned -> Freed` | an ownership state change (`Owned`, `Freed`, `Moved`, `None`) |
| `> scope opened` / `> If block: ownership snapshot taken` | a scope or block started; the checker saved the ownership states |
| `< scope closed (leak + unused check run here)` | the scope ended; leaks and unused variables are checked now |
| `< block ended: ... merged and compared` | the branches/iterations of a block were compared |
| `~ new arm: ownership restored to the snapshot` | an `elseif`/`else`/`is` arm started from the saved states |
| `> function context entered` / `< function context left` | a `func` (or `main`) body started or ended |
| `! ERROR [CODE] message` / `! warning [CODE] ...` | a rule was violated at this statement |

## Example 1: compile and run a program that uses ownership
`own.obq`:
```
#include<stdio.h>
#include<iostream>
int main:
  var total = 2 * 3 + 1
  set(total == int) = true
  var p = new int(41)
  set(p == int*) = true
  if total > 5:
    *p = *p + 1
  end
  printf/n("p=", *p)
  printf/n("one")
  printf/n("two")
  delete p
return end
```
`quaO see-proces own.obq --run` prints (real output, abridged where marked):
```
see-proces  own.obq   mode: compile + run

==============================================================
 STAGE 1/6   check source: load, classify, bind types, borrow checker, logic checker
==============================================================
[1.1] load       15 non-empty source lines (comments stripped, #use expanded in place) from 1 file(s):
                own.obq
[1.2] classify   15 statements recognised, block structure matched (end / return end / arms)
                line  ctx   depth kind        source
                1     top   0     Include     #include<stdio.h>
                ...
                6     main  1     Var         var p = new int(41)
                7     main  1     Set         set(p == int*) = true
                8     main  1     If          if total > 5:
                9     main  2     Raw         *p = *p + 1
                10    main  1     End         end
                ...
[1.3] types      manual type declarations bound (var + set):
                total  ->  int   (declared line 4)
                p  ->  int*   (declared line 6)
[1.4] checkers   borrow checker + logic checker walk every statement; events below are REAL state changes
  L4    Var        var total = 2 * 3 + 1
           + declare 'total' : int
  L6    Var        var p = new int(41)
           + declare 'p' : int*, ownership: Owned [new]
  L8    If         if total > 5:
           > scope opened (depth 2)
           > If block: ownership snapshot taken
  L10   End        end
           < scope closed (leak + unused check run here)
           < block ended: branch/iteration ownership states merged and compared
  L14   Raw        delete p
           ~ 'p': Owned -> Freed
  L15   MainClose  return end
           < scope closed (leak + unused check run here)
[1.5] result     0 error(s), 0 warning(s)

 STAGE 2/6   construct C++ : every OQ statement becomes C++ (with #line back to the .obq source)
[2.2] translate  statement by statement  (OQ source  =>  generated C++):
        L4  var total = 2 * 3 + 1
                =>  int total = 2 * 3 + 1;
        L6  var p = new int(41)
                =>  int* p = new int(41);
        L8  if total > 5:
                =>  if (total > 5) {
        L11  printf/n("p=", *p)
                =>  oq::print_nl("p=", *p);
        L15  return end
                =>  return 0;
                =>  }

 STAGE 5/6   optimise to a fixed point, regenerate, verify again
  -- iteration 1
  [S01] L4: var total = 2 * 3 + 1   ->   7
  [S02] L12 + L13: two consecutive literal prints -> one oq::put (one fwrite)
     2 change(s)
  -- iteration 2
     0 change(s) -> converged, stop
[5.4] diff       generated C++ before (-) vs after (+) optimisation:
                - int total = 2 * 3 + 1;
                + int total = 7;
                - oq::print_nl("one");
                - oq::print_nl("two");
                + oq::put("one" "\n" "two" "\n");

 STAGE 6/6   machine code: gcc with flags chosen for the target architecture
[6.1] target     host=x86_64 (uname -m = x86_64), target=x86_64, isa=native, compiler=g++
[6.4] command    g++ '-std=c++20' '-O3' '-fomit-frame-pointer' ... -o own.bin own.cpp
[6.5] gcc        exit code 0, took 1328 ms
[6.7] binary     .quaO-build/own/own.bin  (16328 bytes)

 SUMMARY
  stage 1  check source (borrow + logic checker)                      2.1 ms
  ...
  total                                                            3367.3 ms

 RUN   execute the compiled program as a child process
[R.1] command    .quaO-build/own/own.bin
---------------- program output begins ----------------
p= 42
one
two

---------------- program output ends ------------------
[R.3] process    pid 975
[R.4] status     exited normally with code 0
[R.5] time       wall 2.34 ms, user CPU 2.13 ms, system CPU 0.00 ms
[R.6] memory     peak resident set 3628 KiB
```

## Example 2: see exactly why the borrow checker rejects a program
`quaO see-proces tests/fail/M09_branch.obq --only 1` (the program frees `p` in only one branch):
```
[1.4] checkers   ...
  L5    Var        var p = new int(1)
           + declare 'p' : int*, ownership: Owned [new]
  L7    Var        var c = 1
           + declare 'c' : int
  L9    If         if c > 0:
           > scope opened (depth 2)
           > If block: ownership snapshot taken
  L10   Raw        delete p
           ~ 'p': Owned -> Freed
  L11   End        end
           < scope closed (leak + unused check run here)
           < block ended: branch/iteration ownership states merged and compared
           ! ERROR [M09] ownership state of 'p' differs between branches - leak or double free on some paths
[1.5] result     1 error(s), 0 warning(s)
```
You can read the whole decision: `p` was *Owned* when the `if` began, became *Freed* inside it, and the implicit empty `else` leaves it *Owned*, so the branches disagree.

## Example 3: a program that dies at run time
`quaO see-proces tests/pass/p11_check_abort.obq --run --brief`:
```
 RUN   execute the compiled program as a child process
[R.1] command    .../p11_check_abort.bin
---------------- program output begins ----------------
[objective-quartz] check failed: x must be > 5 (tests/pass/p11_check_abort.obq:6)

---------------- program output ends ------------------
[R.3] process    pid 1002
[R.4] status     killed by signal 6 (Aborted)  [shell would report exit code 134]
[R.5] time       wall 1.60 ms, user CPU 1.47 ms, system CPU 0.00 ms
[R.6] memory     peak resident set 3536 KiB
```

## Example 4: only one stage, other architecture
```
quaO see-proces app.obq --only 6 --arch arm64 --cxx aarch64-linux-gnu-g++ --isa v8a --static
```
shows just stage 6: the target line, the full cross-compiler command with the ARM flags (`-march=armv8-a`), the compile time and the binary size. (You cannot `--run` a foreign-architecture binary natively; run it under `qemu-aarch64`.)

## Notes
- `see-proces` writes its report to **stdout** and compile errors to **stderr**. The program's own output is inherited directly, so interactive programs (`input()`, `std::cin`) work normally under `--run`.
- Because gcc work dominates, stages 4-6 take about a second each; stages 1-3 take milliseconds.
- `--run` forwards the program's exit status as `see-proces`'s own exit code (1 if the program was killed by a signal).
