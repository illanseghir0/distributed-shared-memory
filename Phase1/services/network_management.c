#include "common_services.h"
#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <netinet/in.h>

/* This function creates the master socket and fills the port number in the
 * port_num parameter. Maybe its return value isn't only a success/error
 * code... */
int socket_creation(int *port_num)
{
	const char *str = "0";   /* port 0: the kernel picks a free port (a random fixed port could already be taken) */
	struct addrinfo hints, *result, *rp;
	int sfd = -1; 
	memset(&hints, 0, sizeof(struct addrinfo));
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_STREAM;
	hints.ai_flags = AI_PASSIVE;
	if (getaddrinfo(NULL, str, &hints, &result) != 0) {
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
	if((listen(sfd, SOMAXCONN)) == -1) ERROR_EXIT("Could not listen")
	freeaddrinfo(result);

	struct sockaddr_storage addr;
	socklen_t len = sizeof(addr);
	if (getsockname(sfd, (struct sockaddr *)&addr, &len) == -1) ERROR_EXIT("getsockname")
	*port_num = ntohs(addr.ss_family == AF_INET6 ? ((struct sockaddr_in6 *)&addr)->sin6_port
	                                             : ((struct sockaddr_in *)&addr)->sin_port);
	return sfd;
}
