#include "dsm_impl.h"
#include <stdio.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <string.h>

/* Mettre dans ce fichier les fonctions reseau */

void check(int hostname,char* str)
{
    if (hostname == -1)
    {
        perror(str);
        exit(1);
    }
}

ssize_t read_(int fd, void* buf, size_t count)
{
	ssize_t ret = -1;
	ssize_t nb_to_read = count;
	ssize_t nb_recived = 0;
	while (nb_recived < nb_to_read)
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
	while (nb_send  < nb_to_write)
	{
		ret = write(fd, (char *) buf + nb_send, nb_to_write - nb_send );
		if(ret <= 0)
			return -1;
		nb_send += ret;
	}
	return nb_send;
}

void send_conexion_info(int my_port, int dsm_master_fd, int rank)
{
    int ret = -1;
	proc_conn_info_t connect_info;

    ret = gethostname(connect_info.machine, sizeof(connect_info.machine));
    check(ret,"gethostname");

	connect_info.port_num = my_port;
	connect_info.rank = rank;
	
	size_t connect_info_size = sizeof(connect_info);

	ret = write_(dsm_master_fd,(void*)(&connect_info.rank ),sizeof(connect_info.rank ));
	check(ret, "write_ranck");
	
	ret = write_(dsm_master_fd,(void*)(&connect_info_size),sizeof(connect_info_size));
	check(ret, "write_connection_info_size");
	
	ret = write_(dsm_master_fd,(void*)(&connect_info),connect_info_size);
	check(ret, "write_ranck");
}

void recive_conexion_info(dsm_proc_t* dsm_proc_array,int dsm_node_num,int dsm_master_fd)
{
	int ret = -1;
	proc_conn_info_t connect_info;
	for(int i = 0 ; i < dsm_node_num ; i++)
	{
		ret = read_(dsm_master_fd,&(connect_info),sizeof(connect_info));
		check(ret, "read_in_for\n");
		dsm_proc_array[i].fd = -1;
		dsm_proc_array[connect_info.rank].connect_info.rank=connect_info.rank;
		dsm_proc_array[connect_info.rank].connect_info.port_num=connect_info.port_num;
		strcpy(dsm_proc_array[connect_info.rank].connect_info.machine,connect_info.machine);
	}
}


int handle_connect(char* server_name,char* server_port) 
{
	struct addrinfo hints, *result, *rp;
	int sfd;
	memset(&hints, 0, sizeof(struct addrinfo));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	if (getaddrinfo(server_name, server_port, &hints, &result) != 0) 
	{
		fprintf(stderr,"getaddrinfo()");
		fflush(stderr);
		exit(EXIT_FAILURE);
	}
	for (rp = result; rp != NULL; rp = rp->ai_next) 
	{
		sfd = socket(rp->ai_family, rp->ai_socktype,rp->ai_protocol);
		if (sfd == -1) 
		{
			continue;
		}
		if (connect(sfd, rp->ai_addr, rp->ai_addrlen) != -1) 
		{
			break;
		}
		close(sfd);
	}
	if (rp == NULL) 
	{
		fprintf(stderr, "Could not connect\n");
		fflush(stderr);
		exit(EXIT_FAILURE);
	}
	freeaddrinfo(result);
	return sfd;
}

int socket_creation(int *port_num, int type) 
{
	struct addrinfo hints, *result, *rp;
	int sfd = -1; 
	memset(&hints, 0, sizeof(struct addrinfo));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	if (getaddrinfo(NULL, "0", &hints, &result) != 0) {
		perror("getaddrinfo()");
		exit(EXIT_FAILURE);
	}
	for (rp = result; rp != NULL; rp = rp->ai_next) {
		sfd = socket(rp->ai_family, rp->ai_socktype,
		rp->ai_protocol);
		if (sfd == -1) {
			continue;
		}
		if (bind(sfd, rp->ai_addr, rp->ai_addrlen) == 0) {
        	break;
		}
		close(sfd);
	}
	if (rp == NULL) {
		fprintf(stderr, "Could not bind\n");
		exit(EXIT_FAILURE);
	}
	unsigned int len = sizeof (*rp->ai_addr);
	getsockname (sfd, rp->ai_addr, &len);
   *port_num = htons(((struct sockaddr_in *)(rp->ai_addr))->sin_port);
	return sfd;
}

void init_interconection(int dsm_node_num,int dsm_node_id,dsm_proc_t* dsm_proc_array,int listen_fd)
{
	struct sockaddr_in client_addr;
	socklen_t addrlen = sizeof(struct sockaddr);
	struct client_info* client = NULL;
	char str_port[6];
	for(int j = 0;j<dsm_node_num;j++)
	{	
		for(int i = j+1; i< dsm_node_num && j == dsm_node_id; i++)
		{
			snprintf(str_port,6,"%i",dsm_proc_array[i].connect_info.port_num);
			dsm_proc_array[i].fd = handle_connect(dsm_proc_array[i].connect_info.machine, str_port);
			check(dsm_proc_array[i].fd,"on incerconection connect\n");
			/* on se presente : l'autre ne sait pas dans quel ordre les connexions arrivent */
			check(write_(dsm_proc_array[i].fd, &dsm_node_id, sizeof(int)), "on interconection send rank\n");
		}
		if(j < dsm_node_id)
		{

			/* une connexion d'un rang inferieur, pas forcement le rang j : il donne son rang */
			int fd = accept(listen_fd, (struct sockaddr *)&client_addr, &addrlen);
			check(fd,"on interconection accept\n");
			int rank = -1;
			check(read_(fd, &rank, sizeof(int)), "on interconection read rank\n");
			if (rank < 0 || rank >= dsm_node_id) { fprintf(stderr, "Unexpected rank %d\n", rank); exit(EXIT_FAILURE); }
			dsm_proc_array[rank].fd = fd;
		}
	}
}