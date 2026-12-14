#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "dsm.h"

int main(int argc, char **argv)
{
  char *pointer = dsm_init(argc,argv);
  char *current = pointer;
  
  unsigned long long int value  = 1;
  unsigned long long int result = 0;
  
  for(int i = 0 ; i < dsm_node_id ; i++)
    value *= 10;  
  fprintf(stdout,"[Proc %i] base address for shared mapping is: %p | value is %llu\n", dsm_node_id, pointer, value);
  
  result = (*((unsigned long long int *)current) += value);

  fprintf(stdout,"[Proc %i] New value is %010llu\n", dsm_node_id, result);
  fflush(stdout);
  
  fprintf(stdout,"[Proc %i] Finalizing ...", dsm_node_id);
  fflush(stdout);  
  dsm_finalize();  
  fprintf(stdout,"done\n");
  
  exit(EXIT_SUCCESS);
}
