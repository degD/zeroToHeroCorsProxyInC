
#ifndef NET_H_
#define NET_H_

#include <stddef.h>
#include <sys/socket.h>

int install_sigchld_handler(void);
int create_source_socket(void);
int create_target_socket(void);
int handle_source_connection(int sourcefd);
int recv_http(int sourcefd, char *http, size_t size);
int send_http(int sourcefd, char *http, size_t size);
char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size);

// TODO: Add CORS handling functions.

// TODO: How to find header file which sockaddr_storage 
// comes from MYSELF?

// TODO: IPv4 only. Make support 6?

#endif