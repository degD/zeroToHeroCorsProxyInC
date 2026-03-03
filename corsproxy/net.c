#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <stdio.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <string.h>
#include "net.h"

#define SOURCEPORT "9939"
#define BACKLOGLEN 20
#define MAXRECVSIZE 4096
#define CRLFCRLF "\r\n\r\n"


// Reap zombie child processes.
// Called automatically by os whenever a child process exits.
void sigchld_handler(int s)
{
    int saved_errno = errno;
    (void) s;
    while (waitpid(-1, NULL, WNOHANG) > 0);
    errno = saved_errno;
}


// Install the SIGCHLD handler.
int install_sigchld_handler(void) 
{
    struct sigaction sa;
    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    if (sigaction(SIGCHLD, &sa, NULL) == -1) {
        perror("sigaction");
        return -1;
    }

    return 0;
}


// Create and return the file descriptor of a listening
// socket to source. Or "-1" if there is an error.
int create_source_socket(void)
{
    int sourcefd;
    int yes = 1;
    int r;
    struct addrinfo hints, *ai;

    // Get a socket and bind to it.
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    r = getaddrinfo(NULL, SOURCEPORT, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "corsproxy: %s\n", gai_strerror(r));
        return -1;
    }

    sourcefd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (sourcefd == -1) {
        perror("source: socket");
        return -1;
    }

    // Enable socket port reuse.
    setsockopt(sourcefd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int));

    // Bind the socket to the local address and port.
    r = bind(sourcefd, ai->ai_addr, ai->ai_addrlen);
    if (r == -1) {
        close(sourcefd);
        perror("source: bind");
        return -1;
    }

    freeaddrinfo(ai);

    r = listen(sourcefd, BACKLOGLEN);
    if (r == -1) {
        perror("source: listen");
        return -1;
    }

    return sourcefd;
}


// Create and return a file descriptor socket for target.
// Or "-1" if there is an error.
int create_target_socket(char *target, char *targetport)
{
    int targetfd;
    int r;
    struct addrinfo hints, *ai, *p;
    struct timeval tv;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    r = getaddrinfo(target, targetport, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "corsproxy: %s\n", gai_strerror(r));
        return -1;
    }

    for (p = ai; p != NULL; p = p->ai_next) {
        targetfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (targetfd == -1) {
            perror("target: socket");
            continue;
        }

        // Set socket timeout.
        tv.tv_sec = 10;
        tv.tv_usec = 0;
        setsockopt(targetfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        r = connect(targetfd, p->ai_addr, p->ai_addrlen);
        if (r == -1) {
            perror("target: connect");
            close(targetfd);
            continue;
        }

        break;
    }

    if (p == NULL) {
        fprintf(stderr, "corsproxy: failed to connect to target.\n");
        return -1; 
    }

    freeaddrinfo(ai);

    return targetfd;
}


// Handle an incoming connection from sourcefd, or hang up.
// Return the file descriptor of the accepted connection.
// Or "-1" if there is an error.
int handle_source_connection(int sourcefd)
{
    struct sockaddr_storage ss;
    socklen_t sin_size;
    char buf[INET_ADDRSTRLEN];
    int newfd;
    int r;

    sin_size = sizeof(ss);
    newfd = accept(sourcefd, (struct sockaddr *) &ss, &sin_size);

    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    get_in_addr(&ss, buf, sizeof(buf));

    printf("corsproxy: New connection from %s on socket %d.\n",
        buf, newfd
    );

    return newfd;      
}


// Receive headers of an HTTP request. Save to "headers", and "headerslen".
// Single call for "recv" could've taken part of body, the excess part
// after the header will be saved to "excess".
// Return "headerslen" if success, "-1" otherwise.
int recv_headers(
    int newfd, 
    char *headers, 
    char *excess,
    size_t *headerslen,
    size_t *excesslen
) {
    char buf[MAXRECVSIZE];
    char *p;
    char *request = malloc(1);
    int requestsize = 1;
    int numbytes;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0)
    {
        // Reallocate request buffer according to number of bytes read.
        requestsize += numbytes;
        request = realloc(request, requestsize * sizeof(char));

        // Append received data from temporary buffer to request buffer.
        memcpy(request+requestsize-numbytes-1, buf, numbytes * sizeof(char));

        // Is headers complete? Is ending with CRLFCRLF?
        request[requestsize-1] = '\0';
        if (p = strstr(request, CRLFCRLF)) {
            headers = request;
            excess = p + 4;
            *headerslen = p - request + 4;
            *excesslen = requestsize - *headerslen - 1;

            printf("corsproxy: Completed reading headers.\n");
            return headerslen;
        }
    } 
    if (numbytes == 0) {
        printf("corsproxy: Connection closed by socket %d.\n", newfd);
    }
    else {
        perror("recv");
    }

    free(request);
    return -1;
}


// TODO: HEAD response, CONNECT requests.


// Return "1" if request is a HEAD request, "0" otherwise.
int is_head_request(char *headers, size_t headerslen)
{
    char *head = "HEAD";
    for (int i = 0; i < strlen(head); i++) {
        if (headers[i] != head[i]) return 0;
    }
    return 1;
}


// Determine body type (length type), and what to do
// with the body.
// Returns:
// 0 -> Request has no body.
// 1 -> It is "chunked".
// 2 -> "Transfer-Encoding", but not "chunked". Read until connection closes.
// 3 -> "Content-Length" with body (not HEAD).
// 4 -> Else, read until connection closes.
int determine_body_type(char *headers, size_t headerslen)
{
    int status_code;
    char *p, *q;

    // 1. Parse status code.
    sscanf(headers, "%d", &status_code);
    if (status_code < 200 || status_code == 204 || status_code == 304) {
        return 0;   // No body.
    }

    headers[headerslen-1] = '\0';
    p = strstr(headers, "Transfer-Encoding");
    q = strstr(headers, "Content-Length");
    
    // 2. Transfer-Encoding.
    if (p) {
        // Is ending with "chunked" or else?
        char *token = strtok(p, " ");
        strtok(NULL, " ");
        while (token) {
            if (strcmp(token, "chunked") == 0) {
                headers[headerslen-1] = '\n';
                return 1;   // Chunked.
            }
        }
        headers[headerslen-1] = '\n';
        return 2;   // Not chunked.
    }

    // 3. Content-Length.
    if (q) {
        headers[headerslen-1] = '\n';
        return 3;   // Has Content-Length.
    }

    // 4. Will receive until server closing the connection.
    headers[headerslen-1] = '\n';
    return 4;
}


// Receive a request's body that has "Content-Length".
// Save "body" and "bodylen". Return "1" if success, "0" otherwise.
int recv_body_content_length(
    int newfd,
    char *body, 
    char *excess,
    size_t *bodylen,
    size_t excesslen
) {
    int numbytes;
    char buf[MAXRECVSIZE];
    char *p;

    body = malloc((*bodylen+1) * sizeof(char));
    memcpy(body, excess, excesslen);
    p = body + excesslen;
    *bodylen -= excesslen;

    while (*bodylen > 0) {
        numbytes = recv(newfd, buf, MAXRECVSIZE, 0);

        if (numbytes == 0) {
            printf("corsproxy: Connection closed by socket %d.\n", newfd);
            break;
        }
        else if (numbytes == -1) {
            perror("recv");
            break;
        }
        else if (*bodylen < numbytes) {
            printf("corsproxy: Content length mismatch by socket %d.\n", newfd);
            numbytes = *bodylen;
        }

        memcpy(p, buf, numbytes * sizeof(char));
        p += numbytes;
        *bodylen -= numbytes;
    }

    if (*bodylen == 0) {
        printf("corsproxy: Body received with success.\n");
        free(excess);
        return 1;
    }

    return 0;
}


// Receive a request's body that has "Transfer-Encoding: ... chunked".
// Save "body" and "bodylen". Return "1" if success, "0" otherwise.
int recv_body_chunked(
    int newfd,
    char *body, 
    char *excess,
    size_t *bodylen,
    size_t excesslen
) {
    int chunksize;
    int numbytes;
    char buf[MAXRECVSIZE];
    char *p;

    body = malloc((excesslen+1) * sizeof(char));
    memcpy(body, excess, excesslen);
    p = body + excesslen;
    *bodylen -= excesslen;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0) {

        *bodylen += numbytes;
        body = realloc(body, *bodylen * sizeof(char));
        memcpy(p, buf, numbytes * sizeof(char));
        p += numbytes;

        if (strstr(body, "\r\n\r\n")) {
            printf("corsproxy: Body received with success.\n");
            free(excess);
            return 1;
        }
    }

    if (numbytes == 0) {
        printf("corsproxy: Connection closed by socket %d.\n", newfd);
    }
    else {
        perror("recv");
    }

    free(body);
    return 0;
}


// Receive a request's body, wait until client disconnects.
// Save "body" and "bodylen". Return "1" if success, "0" otherwise.
int recv_body_wait(
    int newfd,
    char *body, 
    char *excess,
    size_t *bodylen,
    size_t excesslen
) {
    int chunksize;
    int numbytes;
    char buf[MAXRECVSIZE];
    char *p;

    body = malloc((excesslen+1) * sizeof(char));
    memcpy(body, excess, excesslen);
    p = body + excesslen;
    *bodylen -= excesslen;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0) {
        *bodylen += numbytes;
        body = realloc(body, *bodylen * sizeof(char));
        memcpy(p, buf, numbytes * sizeof(char));
        p += numbytes;
    }

    if (numbytes == 0) {
        printf("corsproxy: Connection closed by socket %d.\n", newfd);
        printf("corsproxy: Transfer completed.\n", newfd);
    }
    else {
        perror("recv");
    }

    free(body);
    return 0;
}


// Returns a pointer to the IPv4 address within a sockaddr_storage.
char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size)
{
    void *src;
    src = &(((struct sockaddr_in *) ss)->sin_addr);
    return inet_ntop(ss->ss_family, src, buf, size);
}