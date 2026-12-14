# Distributed shared memory in C (TCP sockets, mmap, SIGSEGV)

[![Build and test](https://github.com/illanseghir0/distributed-shared-memory/actions/workflows/ci.yml/badge.svg)](https://github.com/illanseghir0/distributed-shared-memory/actions/workflows/ci.yml)
[![Open in GitHub Codespaces](https://github.com/codespaces/badge.svg)](https://codespaces.new/illanseghir0/distributed-shared-memory)

A C library that gives processes running on different machines the illusion of one shared memory area. The project has two parts:
- **`libdsm`**: the shared memory itself. The memory is split into 4 KB pages, and each page belongs to one process at a time. When a process touches a page it does not own, the access raises a segmentation fault. The library catches it (`SIGSEGV` handler), fetches the page from its owner over TCP, then lets the access resume. The program using it just reads and writes memory: there is no explicit message passing.
- **`dsmexec`**: a launcher in the spirit of `mpirun`. It starts the processes on the machines listed in a file (over `ssh`), and gives each of them the address of all the others. It also gathers their output.

Systems and networks project, ENSEIRB-MATMECA, Telecommunications, 2nd year (fall 2025). Pair project.

## Demo

`./demo.sh` builds everything, then runs three programs on local processes and checks their results. Real output:

```text
$ dsmexec <4 x localhost> ./Phase1/bin/all_touch
[Proc# 0 @ stdout]: [Proc 0] New value is 0000000001
[Proc# 1 @ stdout]: [Proc 1] New value is 0000000011
[Proc# 2 @ stdout]: [Proc 2] New value is 0000000111
[Proc# 3 @ stdout]: [Proc 3] New value is 0000001111
$ dsmexec <2 x localhost> ./Phase1/bin/double_touch
[Proc# 0 @ stdout]: [Proc 0] integer value: 4
[Proc# 1 @ stdout]: [Proc 1] integer value: 12
$ dsmexec <8 x localhost> ./Phase1/bin/contention
[Proc# 7 @ stdout]: [Proc 7] sees all 8 slots, sum = 36
[Proc# 1 @ stdout]: [Proc 1] sees all 8 slots, sum = 36
...
[Proc# 4 @ stdout]: [Proc 4] sees all 8 slots, sum = 36
All checks passed.
```

(Lines that only print the shared area's base address are cut here.)

- **`all_touch`**: each of the 4 processes adds 1, 10, 100 or 1000 to the same integer. The page moves from process to process, and the last one sees 1111.
- **`double_touch`**: process 0 adds 4 to an integer, and process 1 adds 8 twelve seconds later. Process 1 reads 12.
- **`contention`** (my own stress test): 8 processes write their own slot of the same page, then read the page until they see every slot. The page keeps bouncing between processes. It finishes in under a second, and in about 1 s with 16 processes.

The same script runs on every push ([CI](.github/workflows/ci.yml)). It compiles with `-Werror` on Linux.

### Try it yourself

The *Open in GitHub Codespaces* button above opens the project in a Linux machine in the browser. Then run `./demo.sh` in the terminal.

Locally, it needs Linux and gcc: the shared area is mapped at a fixed address below 4 GB, which macOS reserves.
Each line of the machine file is a host. `localhost` starts the process on this machine; any other name is reached over `ssh`, and the program must exist at the same path there.

```sh
make -C Phase1 install && make -C Phase2
./Phase1/bin/dsmexec machinefile_local ./Phase1/bin/all_touch
```

## How it works

1. **Launch** (`Phase1/`):
   - `dsmexec` reads the machine file and starts one process per line (`fork` + `exec`, through `ssh` for remote hosts);
   - each process's `stdout` and `stderr` come back through pipes, and a `poll()` loop prints them with the process number;
   - each process connects back to `dsmexec` to send the port it listens on, and `dsmexec` sends the full table to everyone.
2. **Initialization** (`dsm_init`): every pair of processes opens a TCP connection. Pages are dealt round-robin: page *i* starts on process *i* mod *N*. A `SIGSEGV` handler is installed, and a communication thread starts listening to all the other processes.
3. **Page fault**:
   - the handler sends a request to the process it believes is the owner, then waits;
   - the owner's communication thread sends the page, protects its own copy (`mprotect(PROT_NONE)`), and tells the others who the new owner is;
   - a request that reaches a former owner is forwarded to the owner it knows of.
4. **End** (`dsm_finalize`): a process tells the others it has finished. It keeps serving its pages until every process has finished, because another process may still need a page it holds.

## Who did what

Pair project with Iulian Vlas:
- **Illan Seghir**:
  - in `dsmexec`, starting the processes (`spawn_management.c`: `fork`, pipes, `ssh`, environment variables) and the cleanup;
  - in `libdsm`, the page-fault handler, the communication thread, and the handling of page requests, transfers and owner updates (`dsm.c`).
- **Iulian Vlas**:
  - in `dsmexec`, reading the machine file, the I/O loop and the sockets;
  - in `libdsm`, the connection setup in `dsm_init` and the network functions (`network.c`).

The course provided the starter code: Makefiles, headers, the `main` of `dsmexec`, the page mapping helpers in `dsm.c` and the test programs (`hello`, `calcul`, `all_touch`, `double_touch`).

## Changes since the graded version

The graded version ran on the school's machines, with launch helpers provided as a binary by the course. Its library test was stopped by a timeout. Running it again revealed these bugs, fixed here:

- **Wrong connections**:
  - with more than two processes, each process assumed that the connections from the others arrived in rank order, which is not guaranteed. A page could then be sent to the wrong process;
  - each process now sends its rank first.
- **Lost requests**: a request that reached a process which had already given the page away was dropped. It is now forwarded.
- **Two races in the page protocol**:
  - the waiting thread could miss the moment the page arrived, if the page left again right away. It then waited forever;
  - owner updates from different processes could be applied out of order. Each page now carries a version number.
- **Socket writes**: the faulting thread and the communication thread could write to the same socket at the same time, interleaving two messages. Each message is now sent in one piece, under a lock.
- **Shutdown**: `dsm_finalize` was a `sleep(15)` followed by killing the thread. It is now the protocol described above.
- **A few smaller fixes**:
  - a page coming back to a former owner is mapped with `MAP_FIXED`;
  - each process listens before announcing its port;
  - the debug traces are removed.
- **`dsmexec`**:
  - it now uses only our own code;
  - processes are told the launcher's host name (they were told their own);
  - the listening port is picked by the kernel, where a fixed random port could already be taken;
  - when one of a process's pipes closed, the other one was closed too and its last lines were lost;
  - `localhost` runs without `ssh`, so the demo needs no ssh server.
