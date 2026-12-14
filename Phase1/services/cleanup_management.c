#include "common_services.h"


static void safe_close(int *fd) {
  if (fd && *fd >= 0) {
    close(*fd);
    *fd = -1;
  }
}

static void safe_free(void **pp) {
  if (pp && *pp) {
    free(*pp);
    *pp = NULL;
  }
}

/* This function is called at the end of the program. It frees and releases all
 * allocated resources. */
int cleanup(int num_procs, remote_proc_t proc_array[], int master_socket_fd, void *extra)
{

  fprintf(stdout,"=== dsmexec cleanup ...\n");


  if(extra){
    /* If we have a thread (probably because we enabled write_to_pipes()), join it */
    pthread_join(*(pthread_t *)extra, NULL);
  }


  // Fermeture socket master
  if (master_socket_fd >= 0) {
    close(master_socket_fd);
  }


  // Cleaning par processus
  for (int i = 0; i < num_procs; i++) {

    // extrémités de lecture 
    safe_close(&proc_array[i].stdout_pipe[0]);
    safe_close(&proc_array[i].stderr_pipe[0]);
    
    safe_free(&proc_array[i].connect_info);
    proc_array[i].connect_info_size = 0;

    // récolter l'enfant local
    if (proc_array[i].local_pid > 0) {
      int status;
      (void)waitpid(proc_array[i].local_pid, &status, 0);
      proc_array[i].local_pid = -1;
    }
  }

  free(proc_array);

  fprintf(stdout,"=== Done\n");
  return 0;
}

