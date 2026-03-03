
#ifndef NET_H_
#define NET_H_

#include <stddef.h>
#include <sys/socket.h>

int install_sigchld_handler(void);
int create_source_socket(void);
int create_target_socket(char *target, char *targetport);
int handle_source_connection(int sourcefd);
int recv_headers(int newfd, char *headers, char *excess, size_t *headerslen, size_t *excesslen);
int is_head_request(char *headers, size_t headerslen);
int determine_body_type(char *headers, size_t headerslen);
int recv_body_content_length(int newfd, char *body, char *excess, size_t *bodylen, size_t excesslen);
int recv_body_chunked(int newfd, char *body, char *excess, size_t *bodylen, size_t excesslen);
int recv_body_wait(int newfd, char *body, char *excess, size_t *bodylen, size_t excesslen);
char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size);

// TODO: Add CORS handling functions.

// TODO: How to find header file which sockaddr_storage 
// comes from MYSELF?

// TODO: IPv4 only. Make support 6?

#endif