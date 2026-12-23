# Final Validation Report

## A. Project Overview

This project is an xv6 RISC-V operating-systems debugging assignment with two independent stages:

1. **Stage 1 — Boot failure:** xv6 stopped after printing `xv6 kernel is booting` because `wakeup()` in `kernel/proc.c` cleared a sleeper's channel without changing its state from `SLEEPING` to `RUNNABLE`. The repair makes a sleeping process runnable when its channel is awoken.
2. **Stage 2 — `mutexrace` synchronization bug:** `release()` in `kernel/spinlock.c` contained a `mutexlab`-specific path that called `pop_off()` and `yield()` before clearing `lk->locked`. On one CPU this descheduled the lock holder while the waiter spun forever. The repair removes that special case and restores the normal spinlock release path.

Validation was performed independently from `origin/feature/stage-2-mutexrace`, on branch `docs/final-validation`, using the repository's existing Makefile and unmodified tests.

Environment note: validation ran in WSL Ubuntu 26.04 with Git 2.53.0. The required RISC-V toolchain (`riscv64-linux-gnu-gcc` 15.2.0, GNU ld 2.46), QEMU 10.2.1, and `clang-format` 21.1.8 were made available from locally extracted Ubuntu packages under `/tmp/opencode` because those binaries were not initially on `PATH`. No repository build configuration or source was changed.

## B. Stage 1 Validation

Commands executed:

```bash
make clean
make TOOLPREFIX=riscv64-linux-gnu- CPUS=1 qemu
```

Observed result: the build completed, QEMU started with `-smp 1`, and xv6 booted normally to the shell without stalling:

```text
xv6 kernel is booting

init: starting sh
$ echo stage1-boot-ok
stage1-boot-ok
$ ls
.              1 1 1024
..             1 1 1024
README         2 2 2441
cat            2 3 36840
...
mutexrace      2 23 41992
console        3 24 0
$ cat README | grep xv6
xv6 is a re-implementation of Dennis Ritchie's and Ken Thompson's Unix
Version 6 (v6).  xv6 loosely follows the structure and style of v6,
xv6 is inspired by John Lions's Commentary on UNIX 6th Edition (Peer
(kaashoek,rtm@mit.edu).  The main purpose of xv6 is as a teaching
$ echo stage1-shell-usable
stage1-shell-usable
$
```

The shell became available, accepted built-in commands, ran external programs (`ls`), and executed a pipeline (`cat README | grep xv6`). The original boot hang did not reproduce.

**Stage 1 validation result: PASS.**

## C. Stage 2 Validation

Commands executed:

```bash
make clean
make TOOLPREFIX=riscv64-linux-gnu- CPUS=1 qemu
# At the xv6 shell:
mutexrace
```

`mutexrace` was run in fresh single-CPU boots three times. Each run produced:

Run 1:

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
```

Run 2:

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
```

Run 3:

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
```

A further session ran `mutexrace` five consecutive times in one boot. All five runs reported both participants returning and printed `mutexrace: PASS`:

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
$ mutexrace
process 7: entering mutexlab
process 8: entering mutexlab
process 8: returned (visit 3)
process 7: returned (visit 4)
mutexrace: PASS
$ mutexrace
process 10: entering mutexlab
process 11: entering mutexlab
process 11: returned (visit 5)
process 10: returned (visit 6)
mutexrace: PASS
$ mutexrace
process 13: entering mutexlab
process 14: entering mutexlab
process 14: returned (visit 7)
process 13: returned (visit 8)
mutexrace: PASS
$ mutexrace
process 16: entering mutexlab
process 17: entering mutexlab
process 17: returned (visit 9)
process 16: returned (visit 10)
mutexrace: PASS
```

In each fresh boot, the two participants returned with visit values `1` and `2`; both participants returned and `mutexrace: PASS` appeared in every run. In the consecutive same-boot session, the global visit counter continued across calls (`1`/`2`, `3`/`4`, etc.), and every call still returned both participants and printed `mutexrace: PASS`.

**Stage 2 validation result: PASS.**

## D. Additional Tests

### `usertests`

Command:

```bash
./test-xv6.py usertests
```

Environment variables `TOOLPREFIX=riscv64-linux-gnu-` and `CPUS=1` were set for the test run. Actual result: exit status `0`; all 75 printed test entries completed successfully, ending with:

```text
test copyin: OK
test copyout: OK
...
test diskfull: balloc: out of blocks
test outofinodes: ialloc: no inodes
ALL TESTS PASSED
```

Negative tests such as `kernmem`, `MAXVAplus`, `stacktest`, `nowrite`, `sbrkbugs`, and `lazy_unmap` printed expected `usertrap(): unexpected scause ...` messages; the run completed with `ALL TESTS PASSED`.

**Result: PASS.**

### `crash`

Command:

```bash
./test-xv6.py crash
```

Actual result: exit status `0`. Key output:

```text
Test recovery of log
kill 11957
kill 12043
recovering tail 0 dst 1485
recovering tail 1 dst 46
recovering tail 2 dst 1486
recovering tail 3 dst 1126
recovering tail 4 dst 1487
recovering tail 5 dst 34
recovering tail 6 dst 1445
recovering tail 7 dst 1488
recovering tail 8 dst 1489
recovering tail 9 dst 1135
recovering tail 10 dst 1490
recovering tail 11 dst 1491
f5             2 30 78000
OK
Test recovery of an orphaned file
kill 12128
ireclaim: orphaned inode 25
OK
Test recovery of an orphaned file
kill 12207
ireclaim: orphaned inode 25
OK
```

**Result: PASS.**

### Formatting check

Commands:

```bash
make fmt
git diff --exit-code
```

`make fmt` completed with exit status `0` using clang-format 21.1.8, but `git diff --exit-code` returned exit status `1`. The formatter changed three tracked source files:

- `kernel/syscall.h` — `SYS_*` macro alignment
- `kernel/sysproc.c` — wrapped `while` condition in `sys_mutexlab()`
- `user/mutexrace.c` — wrapped `if` condition in `main()`

Excerpt of the actual diff:

```diff
diff --git a/kernel/syscall.h b/kernel/syscall.h
-#define SYS_fork   1
-#define SYS_exit   2
+#define SYS_fork     1
+#define SYS_exit     2
...
diff --git a/kernel/sysproc.c b/kernel/sysproc.c
-    while (__atomic_load_n(&mutexlab_arrivals, __ATOMIC_ACQUIRE) <
-           ticket + 2) {
+    while (__atomic_load_n(&mutexlab_arrivals, __ATOMIC_ACQUIRE) < ticket + 2) {
diff --git a/user/mutexrace.c b/user/mutexrace.c
-  if (read(ready[0], &token, 1) != 1 ||
-      read(ready[0], &token, 1) != 1) {
+  if (read(ready[0], &token, 1) != 1 || read(ready[0], &token, 1) != 1) {
```

The formatter's working-tree changes were restored to the committed versions so that no source or supplied tests are modified by this validation stage.

**Result: FAIL (unresolved formatting differences).**

## E. Git History

Current branch history from `origin/feature/stage-2-mutexrace`:

```text
797f7af (HEAD -> docs/final-validation, origin/feature/stage-2-mutexrace) docs: add stage 2 debugging evidence
4891ac4 fix: repair stage 2 mutex synchronization
bfc5a3e (origin/feature/stage-1-repair) docs: add stage 1 debugging evidence
75abd6c fix: repair stage 1 kernel boot failure
06d8aaf (origin/main, origin/HEAD, main) Add files via upload
```

Commit hashes:

| Stage | Purpose | Commit |
|---|---|---|
| Stage 1 | Implementation | `75abd6c9edc1e32b04725d0e10f95e47e7beb6bd` (`fix: repair stage 1 kernel boot failure`) |
| Stage 1 | Documentation | `bfc5a3e52a74cd0a19824b49a34e67d142b91f29` (`docs: add stage 1 debugging evidence`) |
| Stage 2 | Implementation | `4891ac4f242c24fab24b704e1e7934d32c27a8ff` (`fix: repair stage 2 mutex synchronization`) |
| Stage 2 | Documentation | `797f7afdbf882b39be65f18f56c33f4c335ba9bb` (`docs: add stage 2 debugging evidence`) |

Diff against `origin/main` before adding this report:

```text
 kernel/proc.c                |   3 +
 kernel/spinlock.c            |   7 -
 reports/stage-1-debugging.md | 518 +++++++++++++++++++++++++++++++++++++++++++
 reports/stage-2-debugging.md | 412 ++++++++++++++++++++++++++++++++++
 4 files changed, 933 insertions(+), 7 deletions(-)
```

Audit confirms Stage 1 modified only `kernel/proc.c`, Stage 2 modified only `kernel/spinlock.c`, both stages have their debugging reports, and neither the supplied tests (`test-xv6.py`, `user/mutexrace.c`, `user/usertests.c`) nor the Makefile were modified.

## F. Final Assessment

- Stage 1 boot repair: **PASS**
- Stage 2 `mutexrace` repair: **PASS**
- `usertests`: **PASS** (`ALL TESTS PASSED`)
- `crash`: **PASS** (exit status 0, recovery cases printed `OK`)
- Formatting check (`make fmt` followed by `git diff --exit-code`): **FAIL** (three pre-existing formatting differences)

The kernel repairs for both stages satisfy the functional requirements and regression tests executed in this validation. Complete project success is not claimed because the required formatting check fails. Per the validation-stage scope, no source fix for the formatting differences was made, and the supplied tests and existing Stage 1/Stage 2 code remain untouched.
