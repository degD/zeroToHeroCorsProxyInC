
#include <stdlib.h>
#include <sys/socket.h>

#ifndef _TCPLIB_H_
#define _TCPLIB_H_

typedef struct DATA_TRANSPORTER {} DATA_TRANSPORTER;

const char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size);
void sigchld_handler(int s);
int install_sigchld_handler(void) ;
int create_server_listen_socket(char *port, int backlog);
int create_server_send_socket(char *target, char *targetport);
int handle_connection(int listenfd);
int lib_send(int newfd, void *buf, size_t nbytes);
int lib_recv(int newfd, void *buf, size_t nbytes);
int data_transporter_send_tcp(DATA_TRANSPORTER *self);
int data_transporter_recv_tcp(DATA_TRANSPORTER *self);
void server_core(char *port, int backlog);

#endif