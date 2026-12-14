#ifndef __DSM_IMPL_H__
#define __DSM_IMPL_H__

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <string.h>
#include <errno.h>
#include <string.h>
#include <poll.h>

//This constant can be modified
#define PAGE_NUMBER (100)

#define TOP_ADDR  (0x40000000)
#define BASE_ADDR (TOP_ADDR - (PAGE_NUMBER * PAGE_SIZE))
#define PAGE_SIZE (sysconf(_SC_PAGE_SIZE))


#define MAX_STR (128) 

typedef char maxstr_t[MAX_STR];

typedef int dsm_page_owner_t;

typedef struct
{ 
  dsm_page_owner_t owner;
  int              version;  /* number of transfers of the page known locally */
} dsm_page_info_t;

typedef enum
{
  DSM_NO_TYPE = -1,
  DSM_REQ,
  DSM_PAGE,
  DSM_UPDATE,
  DSM_FINALIZE, 
} dsm_req_type_t;

typedef struct
{
  int source;
  int page_num;
  int version;   /* DSM_PAGE / DSM_UPDATE: version of the page after the transfer */
} dsm_req_t;


struct proc_conn_info {
  int          rank;
  int          port_num;
  maxstr_t     machine; 
};
typedef struct proc_conn_info proc_conn_info_t;

struct dsm_proc {
  proc_conn_info_t connect_info;
  int              fd;
};
typedef struct dsm_proc dsm_proc_t;

int socket_creation(int *port_num, int type);

int handle_connect(char* server_name,char* server_port) ;

void send_conexion_info(int my_port, int dsm_master_fd, int ranck);

void recive_conexion_info(dsm_proc_t* dsm_proc_array,int dsm_node_num,int dsm_master_fd);

void init_interconection(int dsm_node_num,int dsm_node_id,dsm_proc_t* dsm_proc_array,int listen_fd);

ssize_t read_(int fd, void* buf, size_t count);

ssize_t write_(int fd, void* buf, size_t count);

#endif //__DSM_IMPL_H__
