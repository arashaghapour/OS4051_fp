#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static void
participant(int readyfd, int startfd)
{
  char token;
  int visit;

  if (write(readyfd, "r", 1) != 1) {
    fprintf(2, "mutexrace: ready barrier failed\n");
    exit(1);
  }

  if (read(startfd, &token, 1) != 1) {
    fprintf(2, "mutexrace: start barrier failed\n");
    exit(1);
  }

  printf("process %d: entering mutexlab\n", getpid());
  visit = mutexlab();
  printf("process %d: returned (visit %d)\n", getpid(), visit);
  exit(0);
}

int
main(void)
{
  int ready[2];
  int start[2];
  int pid1;
  int pid2;
  int status1;
  int status2;
  char token;

  if (pipe(ready) < 0 || pipe(start) < 0) {
    fprintf(2, "mutexrace: pipe failed\n");
    exit(1);
  }

  pid1 = fork();
  if (pid1 < 0) {
    fprintf(2, "mutexrace: first fork failed\n");
    exit(1);
  }
  if (pid1 == 0) {
    close(ready[0]);
    close(start[1]);
    participant(ready[1], start[0]);
  }

  pid2 = fork();
  if (pid2 < 0) {
    fprintf(2, "mutexrace: second fork failed\n");
    kill(pid1);
    wait(0);
    exit(1);
  }
  if (pid2 == 0) {
    close(ready[0]);
    close(start[1]);
    participant(ready[1], start[0]);
  }

  close(ready[1]);
  close(start[0]);

  if (read(ready[0], &token, 1) != 1 || read(ready[0], &token, 1) != 1) {
    fprintf(2, "mutexrace: children did not reach barrier\n");
    exit(1);
  }

  if (write(start[1], "ss", 2) != 2) {
    fprintf(2, "mutexrace: could not release barrier\n");
    exit(1);
  }

  close(ready[0]);
  close(start[1]);

  status1 = -1;
  status2 = -1;
  wait(&status1);
  wait(&status2);

  if (status1 != 0 || status2 != 0) {
    fprintf(2, "mutexrace: child failed (%d, %d)\n", status1, status2);
    exit(1);
  }

  printf("mutexrace: PASS\n");
  exit(0);
}
