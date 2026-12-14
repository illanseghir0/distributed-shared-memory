#include "common_services.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>


/* This function reads the content of the file with the path in machinefile and
 * fills the parameters num_procs and proc_array accordingly. */
int file_management(const char *machinefile, int *num_procs, remote_proc_t **proc_array)
{
  fprintf(stdout,"=== Opening file: %s\n",machinefile);
  //Open File
  FILE *machine_file = fopen(machinefile, "rb");
  if (!machine_file) 
  {
    perror("file_managment:Failed to open file\n");
    return -1;
  }
  //Count lines
  *num_procs = 0;
  int n = 1;
  *proc_array = (remote_proc_t *)calloc(n,sizeof(remote_proc_t));
  if  (!*proc_array)
  {
    perror("file_managment:Cannot realloc");
    fclose(machine_file);
    return -1;
  }

  int ret = 0;
  remote_proc_t* tmp_proc =NULL;
  while (-1 != (ret = fscanf(machine_file,"%127[^\n]",(*proc_array)[(*num_procs)].machine))) {
    fgetc(machine_file);
    if(!ret)
      continue;
    printf("%i : %s\n",(*num_procs),(*proc_array)[(*num_procs)].machine);
    (*proc_array)[(*num_procs)].rank = (*num_procs);
    if (1+(*num_procs) >= n) {
      n = 2 * n;
      tmp_proc = realloc( *proc_array, n * sizeof(remote_proc_t)); 
      memset(&(tmp_proc)[n/2],0,n/2*sizeof(remote_proc_t));
      if (!tmp_proc) {
        perror("file_managment:Cannot realloc");
        free(*proc_array);
        fclose(machine_file);
        return -1;
      }
      *proc_array = tmp_proc;
    }
    (*num_procs) +=1;
  }


  if (ferror(machine_file)) 
  {
    perror("file_managment:Erreur de lecture");
    fclose(machine_file);
    free(*proc_array);
    return -1;
  }

  *proc_array = realloc( *proc_array, (*num_procs)*sizeof(remote_proc_t));

  fclose(machine_file);
  return 1;
}