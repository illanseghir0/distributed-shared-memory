#include "common_services.h"
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <poll.h>

/* This function is the main loop of the program dsmexec. Once all remote
 * processes are launched, it waits for data on all file descriptors (pipes of
 * children outputs, network, signals, ...).
 * Dsmexec stays in this function until all child processes are not finished.
 */
void setup_poolfd_array( struct pollfd* sock_array, int num_procs, remote_proc_t proc_array[],int master_socket_fd)
{
  sock_array[2*num_procs].fd = master_socket_fd;
  sock_array[2*num_procs].events = POLLIN;
  sock_array[2*num_procs].revents = 0;
  for(int proc_idx = 0; proc_idx < num_procs; proc_idx++)
  {
    for(int k = 0; k < 2;k++)
    {
      if(k%2)
      {
        sock_array[2*proc_idx+k].fd = proc_array[proc_idx].stdout_pipe[0];
      }
      else
      {
        sock_array[2*proc_idx+k].fd = proc_array[proc_idx].stderr_pipe[0];
      }
      sock_array[2*proc_idx+k].events = POLLIN;
      sock_array[2*proc_idx+k].revents = 0;

    }
    proc_array[proc_idx].fd_client = -1;
    proc_array[proc_idx].connect_info = NULL;
    proc_array[proc_idx].connect_info_size = 0;
  }
}

static void safe_close(int *fd) {
  if(*fd >= 0) {
    close(*fd);
    *fd = -1;
  }
}
 

ssize_t read_(int fd, void* buf, size_t count)
{
	ssize_t ret = -1;
	ssize_t nb_to_read = count;
	ssize_t nb_recived = 0;
	while (nb_recived != nb_to_read)
	{
		ret = read(fd, (char*) buf+nb_recived, nb_to_read-nb_recived);
		if (ret <= 0)
			return -1;
		nb_recived += ret;
	}
	return nb_recived;
}

ssize_t write_(int fd, void* buf, size_t count)
{
	ssize_t ret = -1;
	ssize_t nb_to_write = count;
	ssize_t nb_send = 0;
	while (nb_send  != nb_to_write)
	{
		ret = write(fd, (char *) buf + nb_send, nb_to_write - nb_send );
		if(ret <= 0)
			return -1;
		nb_send += ret;
	}
	return nb_send;
}

int write_info(int num_procs, remote_proc_t proc_array[])
{
  for(int proc_idx_to_send = 0; proc_idx_to_send < num_procs; proc_idx_to_send++)
  {
    if((proc_array[proc_idx_to_send].fd_client > 0))
    {
      for(int proc_idx = 0; proc_idx < num_procs; proc_idx++)
      {
        if((proc_array[proc_idx].connect_info_size > 0))
        {
          if(write_(proc_array[proc_idx_to_send].fd_client, proc_array[proc_idx].connect_info, proc_array[proc_idx].connect_info_size)  == -1) return -1;
        }
      } 
    }
      
  }
  return 0;
}




int accept_socket(int num_procs, remote_proc_t proc_array[],int master_socket_fd,struct pollfd* pipe_array)
{
  //printf("accept\n");
  struct sockaddr_in client_addr;
  socklen_t addrlen = sizeof(struct sockaddr);
  int temp_fd = -1;
  
  temp_fd = accept(master_socket_fd, (struct sockaddr *)&client_addr, &addrlen);
  if(temp_fd == -1) ERROR_EXIT("wait_for_all_io: Poll;accept");

  int ranck;
  if(read_(temp_fd, &ranck, sizeof(ranck)) == -1) return -1;
  proc_array[ranck].fd_client = temp_fd;
  if(read_(proc_array[ranck].fd_client, (void*)&(proc_array[ranck].connect_info_size), sizeof(size_t))  == -1) return -1;
  proc_array[ranck].connect_info = malloc(proc_array[ranck].connect_info_size*sizeof(char));
  if(read_(proc_array[ranck].fd_client, proc_array[ranck].connect_info, proc_array[ranck].connect_info_size)  == -1) return -1;
  return 0;
}


int wait_for_all_io(int num_procs, remote_proc_t proc_array[],int master_socket_fd)
{
  int ret = 0;
  char byte;
  int nb_set_socket =0; 

  fprintf(stdout,"=== Call to wait_for_all_io\n");
  ret = num_procs;
  struct pollfd* pipe_array =  (struct pollfd *)malloc((num_procs*2 + 1) * sizeof(struct pollfd));
  if(pipe_array == NULL)
  {
    ERROR_EXIT("wait_for_all_io: malloc struct pollfd");
  }
  setup_poolfd_array(pipe_array,num_procs,proc_array,master_socket_fd);

  //printf("while ret = %i\n",ret);
  while(ret > 0)
  {
    //printf("while ret = %i ;poll1 \n",ret);
    if(poll(pipe_array, num_procs*2+1, -1) == -1) ERROR_EXIT("wait_for_all_io: poll");
    //printf("while ret = %i ;poll2 \n",ret);
    if ((pipe_array[num_procs*2].revents & POLLIN) == POLLIN )
    {
      //printf("while ret = %i accept socket\n",ret);
      if(accept_socket(num_procs, proc_array, master_socket_fd,pipe_array)==-1) ERROR_EXIT("wait_for_all_io: accept_socket");
      pipe_array[num_procs*2].revents = 0;
      nb_set_socket++;
      //printf("while ret = %i , nb_set_socket = %i accept socket\n",ret,nb_set_socket);
    }
    //printf("while ret = %i  after asster socket\n",ret);
    for(int proc_idx = 0; proc_idx < num_procs; proc_idx++)
    {
      for(int k = 0; k < 2;k++)
      {
        if ((pipe_array[2*proc_idx+k].revents & POLLIN) == POLLIN)
        {

          printf("[Proc# %i @ %s]: ",proc_idx,k%2 ? "stdout":"stderr");
          while (read((pipe_array[2*proc_idx+k].fd), &byte, 1) == 1 && (byte != '\n')) 
          {
            printf("%c",byte);
          }
          printf("\n");
          fflush(stdout);
          pipe_array[2*proc_idx+k].revents = 0;
        }
        else if (pipe_array[2*proc_idx+k].revents & (POLLHUP | POLLERR))
        {
          /* Close only this pipe: the other one may still hold unread output.
             The process is done once both pipes are closed. */
          safe_close(&pipe_array[2*proc_idx+k].fd);
          pipe_array[2*proc_idx+k].revents = 0;
          if (pipe_array[2*proc_idx+(1-k)].fd < 0)
            ret--;
        }
      }
      if(nb_set_socket == ret)
      {
        //printf("while ret = %i ;nb_set_socket == ret \n",ret);
        if(write_info(num_procs,proc_array)==-1) ERROR_EXIT("wait_for_all_io: write_info");
        //printf("while ret = %i ;nb_set_socket == ret \n",ret);
        nb_set_socket++;
      }
      
    }
  }
  
  free(pipe_array);

  return ret;
}

