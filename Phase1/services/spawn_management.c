#include "common_services.h"


static void safe_close(int *fd) {
  if(*fd >= 0) {
    close(*fd);
    *fd = -1;
  }
}


/* This function:
 * - launches the local processes which will execute the program through SSH
 * - setup the output redirection of child processes to dsmexec */
int spawn_local_procs(int num_procs, remote_proc_t proc_array[], int master_port, int argc, char *argv[])
{
  int ret = 0;

  fprintf(stdout,"=== Listener socket port is %i\n", master_port);

  /* The launched processes connect back to dsmexec: they need this machine's name */
  char dsmexec_host[MAX_STR];
  if (gethostname(dsmexec_host, sizeof(dsmexec_host)) == -1) {
    perror("gethostname");
    return -1;
  }
  
  for(int proc_idx = 0 ; proc_idx < num_procs ; proc_idx++){
    fprintf(stdout,"=== Launching process %i/%i on machine: %s for command: %s\n", proc_idx, num_procs, proc_array[proc_idx].machine, argv[2]);
    
    proc_array[proc_idx].stdout_pipe[0] = -1;
    proc_array[proc_idx].stdout_pipe[1] = -1;
    proc_array[proc_idx].stderr_pipe[0] = -1;
    proc_array[proc_idx].stderr_pipe[1] = -1;


    if(pipe(proc_array[proc_idx].stdout_pipe) == -1) {
      perror("pipe  stdout");
      return -1;
    }

    if(pipe(proc_array[proc_idx].stderr_pipe) == -1) {
      perror("pipe stderr");
      safe_close(&proc_array[proc_idx].stdout_pipe[0]);
      safe_close(&proc_array[proc_idx].stdout_pipe[1]);
      return -1;
    }

    pid_t pid = fork();

    if(pid == -1) {
      perror("fork");
      safe_close(&proc_array[proc_idx].stdout_pipe[0]);
      safe_close(&proc_array[proc_idx].stdout_pipe[1]);
      safe_close(&proc_array[proc_idx].stderr_pipe[0]);
      safe_close(&proc_array[proc_idx].stderr_pipe[1]);
      return -1;
    }


    if(pid == 0) {

      if(dup2(proc_array[proc_idx].stdout_pipe[1], STDOUT_FILENO) == -1) {
        perror("dup2 stdout");
        exit(EXIT_FAILURE);
      }

      if(dup2(proc_array[proc_idx].stderr_pipe[1], STDERR_FILENO) == -1) {
        perror("dup2 stderr");
        exit(EXIT_FAILURE);
      }

      safe_close(&proc_array[proc_idx].stdout_pipe[0]);
      safe_close(&proc_array[proc_idx].stdout_pipe[1]);
      safe_close(&proc_array[proc_idx].stderr_pipe[0]);
      safe_close(&proc_array[proc_idx].stderr_pipe[1]);

      // TESTS SANS SSH
      // printf("[child_rank] = %d (stdout)\n", proc_idx);
      // fprintf(stderr, "[child_rank] = %d (stderr)\n", proc_idx);

      // SSH
      char *ssh_argv[200];
      int a = 0;
      ssh_argv[a++] = "ssh";
      ssh_argv[a++] = proc_array[proc_idx].machine;
      if (asprintf(&ssh_argv[a++], "DSMEXEC_RANKNUM=%d", num_procs) < 0
          || asprintf(&ssh_argv[a++], "DSMEXEC_RANKID=%d", proc_idx) < 0
          || asprintf(&ssh_argv[a++], "DSMEXEC_HOSTNAME=%s", dsmexec_host) < 0
          || asprintf(&ssh_argv[a++], "DSMEXEC_PORTNUM=%d", master_port) < 0) {
        perror("asprintf");
        exit(EXIT_FAILURE);
      }

      for (int i = 2; i < argc; i++) {
        ssh_argv[a++] = argv[i];
      }
      
      ssh_argv[a] = NULL;

      /* "localhost" in the machine file: run the process here, without ssh */
      if (strcmp(proc_array[proc_idx].machine, "localhost") == 0) {
        for (int i = 2; i < 6; i++) putenv(ssh_argv[i]);
        execvp(argv[2], &argv[2]);
        perror("execvp");
        exit(EXIT_FAILURE);
      }

      execvp("ssh", ssh_argv);

      perror("execvp ssh");
      exit(EXIT_FAILURE);
    }

    proc_array[proc_idx].local_pid = pid;
    safe_close(&proc_array[proc_idx].stdout_pipe[1]);
    safe_close(&proc_array[proc_idx].stderr_pipe[1]);
  }
      
  return ret;
}
