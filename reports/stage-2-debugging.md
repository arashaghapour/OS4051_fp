# Stage 2 Debugging Report — `mutexrace` Mutex Synchronization Bug

This report covers only Stage 2: the `mutexrace` failure on branch `feature/stage-2-mutexrace`, based on `origin/feature/stage-1-repair` (`bfc5a3e`). The Stage 1 fix in `kernel/proc.c` was preserved.

## 1. Stage 2 Objective

Reproduce the supplied `mutexrace` failure, investigate it with QEMU and GDB, identify the actual synchronization defect and violated invariant, implement the smallest correct kernel fix, and verify the original unmodified test and Stage 1 regression checks.

## 2. Exact Commands Used to Reproduce the Bug

The specified `riscv64-linux-gnu-` toolchain and `qemu-system-riscv64` binary were not present on `PATH` in this environment. The installed `riscv64-unknown-elf-gcc` 14.2.0 toolchain was used, and Ubuntu's `qemu-system-riscv` 10.2.1 package was extracted locally under `/tmp/opencode/qemu/root` and prepended to `PATH`. The commands actually used were:

```bash
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make clean
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make TOOLPREFIX=riscv64-unknown-elf- CPUS=1 kernel/kernel fs.img
python3 /tmp/opencode/run_xv6.py mutexrace 0 8
```

The driver script invokes the project build target `make TOOLPREFIX=riscv64-unknown-elf- CPUS=1 qemu`, waits for the xv6 shell prompt, sends `mutexrace`, captures output for 8 seconds, and terminates QEMU. The equivalent interactive commands are:

```bash
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make TOOLPREFIX=riscv64-unknown-elf- CPUS=1 qemu
# At the xv6 shell:
mutexrace
```

## 3. Actual Faulty Output

Actual captured console output before the fix:

```text
xv6 kernel is booting

init: starting sh
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
```

Both participants announced entry, neither reported returning, and `mutexrace: PASS` did not appear. QEMU was still running when the capture script terminated it after the timeout.

## 4. GDB Debugging Procedure and Relevant Observations

QEMU was started in GDB mode:

```bash
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make TOOLPREFIX=riscv64-unknown-elf- CPUS=1 qemu-gdb
```

The GDB stub port was `26000` (verified with `make -s print-gdbport` and the QEMU `-gdb tcp::26000` argument). GDB was started with `gdb-multiarch -nx -q kernel/kernel`, and the manual connection commands were:

```gdb
set pagination off
set confirm off
set architecture riscv:rv64
target remote :26000
break sys_mutexlab
continue
```

After boot reached the shell, `mutexrace` was run in the xv6 console.

### First `sys_mutexlab` breakpoint hit

```text
Breakpoint 1, sys_mutexlab () at kernel/sysproc.c:24
24	{
(gdb) bt
#0  sys_mutexlab () at kernel/sysproc.c:24
#1  0x00000000800028d4 in syscall () at kernel/syscall.c:148
#2  0x000000008000265c in usertrap () at kernel/trap.c:68
#3  0x0000003ffffff09c in ?? ()
(gdb) p cpus[0].proc->pid
$1 = 4
(gdb) p cpus[0].proc->state
$2 = RUNNING
(gdb) p mutexlab_arrivals
$3 = 0
(gdb) p mutexlab_visits
$4 = 0
(gdb) p mutexlab_lock.locked
$5 = 0
```

PID 4 was the first caller.

### Second `sys_mutexlab` breakpoint hit

```text
Breakpoint 1, sys_mutexlab () at kernel/sysproc.c:24
24	{
(gdb) p cpus[0].proc->pid
$7 = 5
(gdb) p cpus[0].proc->state
$8 = RUNNING
(gdb) p mutexlab_arrivals
$9 = 1
(gdb) p mutexlab_visits
$10 = 0
(gdb) p mutexlab_lock.locked
$11 = 0
```

PID 5 was the second caller. The process table at this point showed (`2 = SLEEPING`, `3 = RUNNABLE`, `4 = RUNNING`):

```text
slot=0 pid=1 state=2 chan=0x8000fdd8
slot=1 pid=2 state=2 chan=0x8000ff40
slot=2 pid=3 state=2 chan=0x800100a8
slot=3 pid=4 state=3 chan=(nil)
slot=4 pid=5 state=4 chan=(nil)
```

PID 4 was runnable in the barrier wait loop, and PID 5 was running in `sys_mutexlab`.

### Breakpoint in `release()` special case

A breakpoint was set at `kernel/spinlock.c:53`, inside `release()`, and execution continued:

```text
Breakpoint 2, release (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:53
53	  if (strncmp(lk->name, "mutexlab", 9) == 0) {
(gdb) bt
#0  release (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:53
#1  0x00000000800029d8 in sys_mutexlab () at kernel/sysproc.c:44
#2  0x00000000800028d4 in syscall () at kernel/syscall.c:148
#3  0x000000008000265c in usertrap () at kernel/trap.c:68
#4  0x0000003ffffff09c in ?? ()
(gdb) p cpus[0].proc->pid
$12 = 5
(gdb) p lk->name
$13 = 0x80007078 "mutexlab"
(gdb) p lk->locked
$14 = 1
(gdb) p lk->cpu
$15 = (struct cpu *) 0x0
(gdb) p mutexlab_visits
$16 = 1
(gdb) next
54	    pop_off();
(gdb) p lk->locked
$17 = 1
(gdb) p lk->cpu
$18 = (struct cpu *) 0x0
(gdb) next
55	    yield();
(gdb) list
50	
51	  lk->cpu = 0;
52	
53	  if (strncmp(lk->name, "mutexlab", 9) == 0) {
54	    pop_off();
55	    yield();
56	    __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);
57	    return;
58	  }
59	
(gdb) p lk->locked
$19 = 1
(gdb) p lk->cpu
$20 = (struct cpu *) 0x0
```

PID 5 reached `yield()` at line 55 while `mutexlab_lock.locked` was still `1`; the atomic store at line 56 had not executed. `lk->cpu` had already been cleared to `0` at line 51.

### Deadlock state after continuing

The breakpoint at `release()` was deleted, and a conditional breakpoint was placed on `acquire()` for the mutexlab lock:

```gdb
delete breakpoints
break acquire if lk == &mutexlab_lock
continue
```

```text
Breakpoint 3, acquire (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:23
23	{
(gdb) bt
#0  acquire (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:23
#1  0x000000008000298a in sys_mutexlab () at kernel/sysproc.c:42
#2  0x00000000800028d4 in syscall () at kernel/syscall.c:148
#3  0x000000008000265c in usertrap () at kernel/trap.c:68
#4  0x0000003ffffff09c in ?? ()
(gdb) p cpus[0].proc->pid
$21 = 4
(gdb) p lk == &mutexlab_lock
$22 = 1
(gdb) p lk->locked
$23 = 1
(gdb) p lk->cpu
$24 = (struct cpu *) 0x0
(gdb) p mutexlab_visits
$25 = 1
(gdb) p mutexlab_arrivals
$26 = 2
```

PID 4 had resumed from its barrier wait and was attempting to acquire the lock that PID 5 still held. Execution was continued for 2 seconds, then interrupted with Ctrl+C:

```text
Program received signal SIGINT, Interrupt.
acquire (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:37
37	  while (__atomic_exchange_n(&lk->locked, 1, __ATOMIC_ACQUIRE) != 0)
(gdb) bt
#0  acquire (lk=lk@entry=0x800157f0 <mutexlab_lock>) at kernel/spinlock.c:37
#1  0x000000008000298a in sys_mutexlab () at kernel/sysproc.c:42
#2  0x00000000800028d4 in syscall () at kernel/syscall.c:148
#3  0x000000008000265c in usertrap () at kernel/trap.c:68
#4  0x0000003ffffff09c in ?? ()
(gdb) info registers pc ra sp tp
pc             0x80000be6	0x80000be6 <acquire+26>
ra             0x80000be2	0x80000be2 <acquire+22>
sp             0x3fffff7f70	0x3fffff7f70
tp             0x0	0x0
(gdb) p cpus[0].proc->pid
$27 = 4
(gdb) p cpus[0].proc->state
$28 = RUNNING
(gdb) p mutexlab_lock.locked
$29 = 1
(gdb) p mutexlab_lock.cpu
$30 = (struct cpu *) 0x0
(gdb) p mutexlab_arrivals
$31 = 2
(gdb) p mutexlab_visits
$32 = 1
(gdb) p ticks
$33 = 2
```

The process table at the hang:

```text
slot=0 pid=1 state=2 chan=0x8000fdd8
slot=1 pid=2 state=2 chan=0x8000ff40
slot=2 pid=3 state=2 chan=0x800100a8
slot=3 pid=4 state=4 chan=(nil)
slot=4 pid=5 state=3 chan=(nil)
```

PID 4 was `RUNNING` and spinning in `acquire()` at `kernel/spinlock.c:37` with `mutexlab_lock.locked = 1`. PID 5 was `RUNNABLE` but not executing, and the lock owner metadata `mutexlab_lock.cpu` was `0`.

## 5. Processes and Shared State Involved

- **PID 4**: first participant in `sys_mutexlab` (ticket 0). It reached the barrier wait loop (`yield()` while `mutexlab_arrivals < ticket + 2`), then resumed after the second arrival and blocked forever spinning in `acquire(&mutexlab_lock)`.
- **PID 5**: second participant (ticket 1). It acquired `mutexlab_lock`, incremented `mutexlab_visits` to `1`, and yielded inside `release(&mutexlab_lock)` before unlocking, ending as `RUNNABLE` and never resuming.
- **PID 3**: parent `mutexrace` process, sleeping in `wait()`.
- **PIDs 1 and 2**: `init` and `sh`, sleeping normally.

Shared synchronization state:

- `static struct spinlock mutexlab_lock` in `kernel/sysproc.c` (GDB address `0x800157f0`, name `"mutexlab"`).
- `static uint64 mutexlab_arrivals` in `kernel/sysproc.c`, the pairing barrier counter.
- `static uint64 mutexlab_visits` in `kernel/sysproc.c`, the protected visit counter.
- Per-CPU scheduler state `cpus[0].proc` and per-process `state` fields, which determine which process can run on the single CPU.

## 6. Violated Synchronization Invariant

A spinlock held by a process must not be held across a context switch or yield, and `release()` must atomically clear `lk->locked` before re-enabling interrupts or scheduling (`pop_off()`). In xv6, `acquire()` disables interrupts with `push_off()` and spins until `lk->locked` becomes zero. Therefore, while a waiter is spinning with interrupts disabled, the current lock holder must remain able to run and clear the lock.

The faulty `release()` violated this invariant by calling `pop_off()` and `yield()` while `lk->locked` was still `1`. `yield()` descheduled the holder (PID 5) before the unlock store, allowing the waiter (PID 4) to run and spin forever on the still-locked spinlock with interrupts disabled. Clearing `lk->cpu = 0` before the lock was actually released also made the ownership metadata inconsistent with `lk->locked == 1`.

## 7. Actual Root Cause

The defect is the `mutexlab`-specific branch in `release()` in `kernel/spinlock.c` (lines 53–58 before the fix):

```c
  if (strncmp(lk->name, "mutexlab", 9) == 0) {
    pop_off();
    yield();
    __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);
    return;
  }
```

The observed sequence was:

1. PID 4 arrived first (`mutexlab_arrivals == 0`), disabled interrupts, and yielded repeatedly waiting for the second arrival.
2. PID 5 arrived second (`mutexlab_arrivals` became `1`, then the first participant's required arrivals reached `2`), acquired `mutexlab_lock`, incremented `mutexlab_visits` to `1`, and called `release()`.
3. In `release()`, PID 5 cleared `lk->cpu`, called `pop_off()`, and called `yield()` at `kernel/spinlock.c:55` while `lk->locked` was still `1`.
4. The scheduler resumed PID 4. Its barrier condition was satisfied, so it called `acquire(&mutexlab_lock)` at `kernel/sysproc.c:42`; `acquire()` disabled interrupts and spun at line 37 because `lk->locked` was still `1`.
5. With `CPUS=1`, PID 4 was the only runnable process on the only CPU and was spinning with interrupts disabled. PID 5 could never be scheduled to execute the unlock store at line 56. Neither participant could return, so `mutexrace` could never print `PASS`.

A single virtual CPU makes the failure deterministic: there is no other hart on which the descheduled lock holder (PID 5) could run to release the lock, and timer preemption is disabled while PID 4 spins inside `acquire()`.

## 8. Minimal Implementation Fix

Removed the `mutexlab` special case from `release()` in `kernel/spinlock.c`, restoring xv6's normal spinlock release path. The change deletes lines 53–58 (plus a blank line):

```c
  lk->cpu = 0;

  // Release the lock, equivalent to lk->locked = 0.
  // ...
  __atomic_store_n(&lk->locked, 0, __ATOMIC_RELEASE);

  pop_off();
```

Why this is minimal and correct:

- Only `kernel/spinlock.c` is changed; the test, Makefile, syscall implementation, barrier logic, and Stage 1 `kernel/proc.c` fix are untouched.
- `lk->locked` is atomically cleared while interrupts are still disabled, before `pop_off()` can re-enable interrupts or scheduling.
- The holder never yields or sleeps while holding the lock, so a spinning waiter on a single CPU can observe the unlock and acquire the lock.
- No delays, sleeps, retries, or test modifications were added.

## 9. Before-and-After Behavior

**Before fix** (actual output from Section 3):

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
```

Both participants hung in the kernel; neither returned and no `PASS` line appeared.

**After fix** (actual output from the first validation run):

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
```

Both participants returned with visit values `1` and `2`, and `mutexrace: PASS` was printed.

## 10. Exact Validation Commands and Actual Results

### Clean build after fix

```bash
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make clean
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH make TOOLPREFIX=riscv64-unknown-elf- CPUS=1 kernel/kernel fs.img
```

Result: build completed successfully (`BUILD_OK`), producing `kernel/kernel` and `fs.img`.

### Original `mutexrace` test, three runs

```bash
python3 /tmp/opencode/run_xv6.py mutexrace 0 4
```

Run 1 actual result:

```text
$ mutexrace
process 4: entering mutexlab
process 5: entering mutexlab
process 5: returned (visit 1)
process 4: returned (visit 2)
mutexrace: PASS
```

Run 2 actual result: identical output, with visit `1` and visit `2`, ending in `mutexrace: PASS`.

Run 3 actual result: identical output, with visit `1` and visit `2`, ending in `mutexrace: PASS`.

### Stage 1 shell usability check

```bash
python3 /tmp/opencode/run_xv6.py "echo stage1-shell-ok" 0 2
```

Actual console result:

```text
xv6 kernel is booting

init: starting sh
$ echo stage1-shell-ok
stage1-shell-ok
$
```

The shell booted and accepted a command normally.

### Full `usertests` regression

```bash
PATH=/tmp/opencode/qemu/root/usr/bin:$PATH TOOLPREFIX=riscv64-unknown-elf- CPUS=1 ./test-xv6.py usertests
```

Actual test output proceeded through all `test ...: OK` cases and ended with:

```text
test execout: OK
test diskfull: balloc: out of blocks
test outofinodes: ialloc: no inodes
ALL TESTS PASSED
```

Some negative tests in `usertests` printed expected `usertrap(): unexpected scause ...` messages (for example `kernmem`, `MAXVAplus`, `stacktest`, `nowrite`, `sbrkbugs`, and `lazy_unmap`), and `diskfull`/`outofinodes` printed expected allocator exhaustion messages; the run still completed with `ALL TESTS PASSED`.

## 11. Tests Not Run or Tests That Failed

- No final validation test failed.
- During validation, one shell-check invocation was accidentally run concurrently with `test-xv6.py usertests`. It failed with `qemu-system-riscv64: ... Could not open 'fs.img': No such file or directory` because `test-xv6.py` removes and recreates `fs.img` at startup. The shell check was rerun after `usertests` completed and passed as shown above; this was a harness interaction, not a kernel failure.
- Stage 3 was not started, per instructions.
- No multi-CPU validation was performed; the project specification and all Stage 2 runs used `CPUS=1`.
- No tests other than the original `mutexrace`, the Stage 1 shell-usability check, and full `usertests` were run.

## 12. Implementation and Documentation Commit Hashes

- Implementation commit (`fix: repair stage 2 mutex synchronization`): `4891ac4f242c24fab24b704e1e7934d32c27a8ff`
- Documentation commit (`docs: add stage 2 debugging evidence`): the commit that adds this report; its hash is recorded in `git log` and in the final response.
