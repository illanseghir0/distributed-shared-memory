/* Stress test: every process writes its own slot of the same shared page, then
 * reads the page until it sees every other process's slot. Each read and write
 * pulls the page over the network, so the page keeps bouncing between processes. */
#include <stdio.h>
#include <stdlib.h>
#include "dsm.h"

int main(int argc, char **argv)
{
  int *slots = (int *)dsm_init(argc, argv);

  slots[dsm_node_id] = dsm_node_id + 1;

  int seen, sum;
  do {
    seen = 0;
    sum = 0;
    for (int i = 0; i < dsm_node_num; i++) {
      seen += (slots[i] != 0);
      sum += slots[i];
    }
  } while (seen < dsm_node_num);

  printf("[Proc %i] sees all %i slots, sum = %i\n", dsm_node_id, dsm_node_num, sum);
  fflush(stdout);
  dsm_finalize();
  return 0;
}
