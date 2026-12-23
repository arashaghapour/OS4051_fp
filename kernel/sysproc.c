#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

static struct spinlock mutexlab_lock;
static uint64 mutexlab_visits;
static uint64 mutexlab_arrivals;

void
mutexlabinit(void)
{
  initlock(&mutexlab_lock, "mutexlab");
  mutexlab_visits = 0;
  mutexlab_arrivals = 0;
}

uint64
sys_mutexlab(void)
{
  uint64 ticket;
  uint64 visits;
  int restore_interrupts = 0;

  // Pair callers before they contend for the lab lock. The first caller
  // yields until the second has entered the kernel, which removes
  // user-space and timer timing from the mutex contention experiment.
  ticket = __atomic_fetch_add(&mutexlab_arrivals, 1, __ATOMIC_ACQ_REL);
  if ((ticket & 1) == 0) {
    restore_interrupts = intr_get();
    intr_off();
    while (__atomic_load_n(&mutexlab_arrivals, __ATOMIC_ACQUIRE) < ticket + 2) {
      yield();
    }
  }

  acquire(&mutexlab_lock);
  visits = ++mutexlab_visits;
  release(&mutexlab_lock);

  if (restore_interrupts) {
    intr_on();
  }

  return visits;
}

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}
