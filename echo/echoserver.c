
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


#define PORT "10036"
#define BACKLOGLEN 20
#define MAXRECVSIZE 256
#define CONTENTLEN "Content-Length"


// Function prototypes.
void sigchld_handler(int s);
int install_sigchld_handler(void);
int create_listener_socket(void);
int handle_connection(int listener);
char *handle_http_request(int newfd);
void send_http_response(int newfd);
const char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size);


int main(void)
{
    int r;
    int listener;
    int newfd;
    char *request;

    r = install_sigchld_handler();
    if (r == -1) {
        return 1;
    }

    listener = create_listener_socket();
    if (listener == -1) {
        return 1;
    }

    printf("echoserver: waiting for connections...\n");

    while (1) {
        newfd = handle_connection(listener);
        
        if (!fork()) {
            close(listener);
            request = handle_http_request(newfd);
            if (request) {
                printf("\n------\n%s\n------\n", request);
                send_http_response(newfd);
            }
            close(newfd);
            exit(0);
        }

        close(newfd);
    }

    return 0;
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


// Returns a pointer to the IPv4 address within a sockaddr_storage.
const char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size)
{
    void *src;
    src = &(((struct sockaddr_in *) ss)->sin_addr);
    return inet_ntop(ss->ss_family, src, buf, size);
}


// Create and return a listening socket's file descriptor.
// Or "-1" if there is an error.
int create_listener_socket(void)
{
    int listener;
    int yes = 1;
    int r;
    struct addrinfo hints, *ai;

    // Get a socket and bind to it.
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    r = getaddrinfo(NULL, PORT, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "echoserver: %s\n", gai_strerror(r));
        return -1;
    }

    listener = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (listener == -1) {
        perror("listener: socket");
        return -1;
    }

    // Enable socket port reuse.
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int));

    // Bind the socket to the local address and port.
    r = bind(listener, ai->ai_addr, ai->ai_addrlen);
    if (r == -1) {
        close(listener);
        perror("listener: bind");
        return -1;
    }

    freeaddrinfo(ai);

    r = listen(listener, BACKLOGLEN);
    if (r == -1) {
        perror("listener: listen");
        return -1;
    }

    return listener;
}


// Handle an incoming connection by accepting it.
// Return the file descriptor of the accepted connection.
// Or "-1" if therer is an error.
int handle_connection(int listener)
{
    struct sockaddr_storage ss;
    socklen_t sin_size;
    int newfd;
    char buf[INET_ADDRSTRLEN];

    sin_size = sizeof(ss);
    newfd = accept(listener, (struct sockaddr *) &ss, &sin_size);

    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    printf("\n\nechoserver: New connection from %s on socket %d.\n",
        get_in_addr(&ss, buf, sizeof(buf)), newfd
    );

    return newfd;    
}


// Parse headers and return Content-Length.
// Return "-1" if there is an error.
int parse_http_headers(char *headers)
{
    int n;
    char *p;
    
    p = strstr(headers, CONTENTLEN);
    if (p == NULL) {
        return -1;
    }

    // Extracting "Content-Length" header.
    p = strstr(p, ": ")+2;
    sscanf(p, "%d", &n);
    return n;
}


// Handle HTTP requests or hang ups.
char *handle_http_request(int newfd)
{
    char buf[MAXRECVSIZE];
    char *request = malloc(1);
    char *p;
    int numbytes;
    int reqsize = 1;
    int content_length;
    int headers_length;
    int is_header_recv = 0;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0) {

        printf("  Received %d bytes from fd %d.\n", numbytes, newfd);

        reqsize += numbytes;
        request = realloc(request, reqsize * sizeof(char));
        strcpy(request+reqsize-numbytes-1, buf);

        // CLRFCLRF (\r\n\r\n) indicates end of headers.
        if (!is_header_recv) {
            p = strstr(request, "\r\n\r\n");
            if (p) {
                content_length = parse_http_headers(request);
                headers_length = p - request;
                is_header_recv = 1;
                printf("  Headers received (%d bytes). Content-Length: %d bytes.\n", 
                    headers_length, content_length);
            }
        }

        // Request completely received.
        if (is_header_recv && (headers_length + content_length <= reqsize)) {
            printf("  Request completely received.\n");
            request[reqsize-1] = '\0';
            return request;
        }

        numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    }
    if (numbytes == 0) {
        printf("\n\nechoserver: Connection closed to socket %d.\n", newfd);
    }
    else {
        perror("recv");
    }
    return NULL;
}


// Send back a simple HTTP response.
void send_http_response(int newfd)
{
    char buf[] = "HTTP/1.1 200 OK\r\n\r\n";
    int bufsize = strlen(buf);
    int numbytes;

    numbytes = send(newfd, buf, bufsize, 0);
    if (numbytes == -1) {
        perror("send");
    }

    printf("Sent HTTP response.\n");
}