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
#define CRLF "\r\n\r\n"


// Structure for a char ring buffer (circular queue).
typedef struct RING_BUFFER {
    char *buf;
    int buffersize;
    int front;
    int rear;
    int size;
} RingBuffer;


// Allocate a ring buffer, return a pointer to it.
RingBuffer *create_ring_buffer(int buffersize)
{
    RingBuffer *rb;
    rb->buf = malloc(buffersize * sizeof(char));
    rb->buffersize = buffersize;
    rb->front = 0;
    rb->rear = 0;
    rb->size = 0;
}


// Enqueue a single character to given ring buffer.
// Does nothing if full.
void enqueue(RingBuffer *rb, char c)
{
    if (rb->size >= rb->buffersize) return;
    rb->size += 1;
    (rb->buf)[rb->rear] = c;
    rb->rear = (rb->rear + 1) % rb->buffersize;
}


// Dequeue a single character from given ring buffer.
// Returns '\0' if empty.
char dequeue(RingBuffer *rb)
{
    char c;
    if (rb->size <= 0) return '\0';
    rb->size -= 1;
    c = (rb->buf)[rb->front];
    rb->front = (rb->front + 1) % rb->buffersize;
    return c;
}


// Enqueue a string to given ring buffer.
void enqueue_str(RingBuffer *rb, char *s)
{
    for (int i = 0; s[i] != '\0'; i++) {
        enqueue(rb, s[i]);
    }
}


// Dequeue a string from given ring buffer.
char *dequeue_str(RingBuffer *rb)
{
    char c;
    char *buf = malloc(sizeof(char) * (rb->buffersize));
    int i = 0;

    while ((c = dequeue(rb)) != '\0') {
        buf[i++] = c;
    }
    buf[i] = '\0';

    return buf;
}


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


// TODO: RECV and SEND need a rewrite. Based on RFC 7230,
// and header of course.



int recv_http_request(int sourcefd, char *http, size_t size)
{
    char buf[MAXRECVSIZE];
    char *p, *q;
    int numbytes;
    int contentlen = -1;
    int headerslen = -1;
    int httpsize = 1;

    http = malloc(1);
    numbytes = recv(sourcefd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0)
    {
        // Reallocate request buffer according to number of bytes read.
        httpsize += numbytes;
        p = realloc(http, httpsize * sizeof(char));
        if (p == NULL) {
            free(http);
            fprintf(stderr, "  proxy: Failed to realloc request.\n");
            return NULL;
        }
        http = p;

        // Append received data from temporary buffer to request buffer.
        memcpy(http+httpsize-numbytes-1, buf, numbytes * sizeof(char));

        // Is headers complete? Is ending with CRLF?
        http[httpsize-1] = '\0';
        if (contentlen == -1 && (p = strstr(http, CRLF))) {

            // Checking if request have "Transfer-Encoding" header.
            q = strstr(http, "Transfer-Encoding: ");
            if (q) {
                // It has the header, trying to parse value.
                sscanf(q, "Content-Length: %d", &contentlen);
                if (contentlen == -1) {
                    free(http);
                    fprintf(stderr, "  proxy: Broken header format.\n");
                    return NULL;
                }
                headerslen = p - http + 4;
            }
            else {
                // It has no header, therefore no content (TODO: Take into account chunks).
                return http;
            }

            // Checking if request have "Content-Length" header.
            q = strstr(http, "Content-Length: ");
            
            if (q) {
                // It has the header, trying to parse value.
                sscanf(q, "Content-Length: %d", &contentlen);
                if (contentlen == -1) {
                    free(http);
                    fprintf(stderr, "  proxy: Broken header format.\n");
                    return NULL;
                }
                headerslen = p - http + 4;
            }
            else {
                // It has no header, therefore no content (TODO: Take into account chunks).
                return http;
            }
        }

        // Request completely received.
        if (contentlen != -1 && (headerslen + contentlen <= httpsize)) {
            return http;
        }

        numbytes = recv(sourcefd, buf, MAXRECVSIZE, 0);
    } 
    if (numbytes == 0) {
        printf("  proxy: Connection closed by socket %d.\n", sourcefd);
    }
    else {
        perror("recv");
    }
    free(http);
    return NULL;
}


// Route an HTTP request or response.
// Return number of bytes sent, or "-1" in case of an error.
int send_http(int newfd, char *http)
{
    int numbytes;
    int total = 0;
    int bytesleft = strlen(http);

    // Handling cases of partial send.
    while (total < bytesleft) {
        numbytes = send(newfd, http, bytesleft, 0);
        if (numbytes == -1) {
            perror("send");
            break;
        }
        total += numbytes;
        bytesleft -= numbytes;
    }

    // Return "-1" on error, and number of bytes sent otherwise.
    return numbytes == -1 ? -1 : total;
}


// Returns a pointer to the IPv4 address within a sockaddr_storage.
char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size)
{
    void *src;
    src = &(((struct sockaddr_in *) ss)->sin_addr);
    return inet_ntop(ss->ss_family, src, buf, size);
}