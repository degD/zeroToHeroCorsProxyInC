
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <signal.h>
#include <string.h>


/* 
 * SERVER: The computer that runs the HTTP web server.
 * CLIENT: The computer that sends a request to the web server.
 * Therefore, the misson of the SERVER is to respond to CLIENTs.
 * 
 * SERVER LISTEN SOCKET: The socket that the server uses to receive (listen) data. 
 * SERVER SEND SOCKET: The socket that the server uses to transmit (send) data. 
 * LISTEN/SEND SOCKET FD: File descriptors for those sockets. For example, 
 *   received data is being written to "LISTEN FD", and data written to "SEND FD"
 *   is being transmitted. 
*/


// Struct for transferring data to/from a socket.
//
// Send or receive "nbytes" data to/from socket.
// Data size in bytes should be greater than or equal to "nbytes". 
//
// send(), recv() are data transferring functions that are 
// independent of used protocol.
typedef struct DATA_TRANSPORTER 
{
    void *data;
    int socketfd;
    size_t nbytes;
    int (* send)(struct DATA_TRANSPORTER *self);
    int (* recv)(struct DATA_TRANSPORTER *self);
} DATA_TRANSPORTER;


// Reap zombie child processes.
// Called automatically by OS whenever a child process exits.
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


// Create and return the server "listen socket" file descriptor.
// Or "-1" if there is an error.
int create_server_listen_socket(char *port, int backlog)
{
    int listenfd;
    int yes = 1;
    int r;
    struct addrinfo hints, *ai;

    // Get a socket and bind to it.
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    r = getaddrinfo(NULL, port, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "wserver: %s\n", gai_strerror(r));
        return -1;
    }

    listenfd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (listenfd == -1) {
        perror("source: socket");
        return -1;
    }

    // Enable socket port reuse.
    setsockopt(listenfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int));

    // Bind the socket to the local address and port.
    r = bind(listenfd, ai->ai_addr, ai->ai_addrlen);
    if (r == -1) {
        close(listenfd);
        perror("source: bind");
        return -1;
    }

    freeaddrinfo(ai);

    r = listen(listenfd, backlog);
    if (r == -1) {
        perror("source: listen");
        return -1;
    }

    return listenfd;
}


// Create and return a server "send socket" file descriptor.
// Or "-1" if there is an error.
int create_server_send_socket(char *target, char *targetport)
{
    int sendfd;
    int r;
    struct addrinfo hints, *ai, *p;
    struct timeval tv;

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    r = getaddrinfo(target, targetport, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "wserver: %s\n", gai_strerror(r));
        return -1;
    }

    for (p = ai; p != NULL; p = p->ai_next) {
        sendfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sendfd == -1) {
            perror("target: socket");
            continue;
        }

        // Set socket timeout.
        tv.tv_sec = 10;
        tv.tv_usec = 0;
        setsockopt(sendfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        r = connect(sendfd, p->ai_addr, p->ai_addrlen);
        if (r == -1) {
            perror("target: connect");
            close(sendfd);
            continue;
        }

        break;
    }

    if (p == NULL) {
        fprintf(stderr, "wserver: failed to connect to target.\n");
        return -1; 
    }

    freeaddrinfo(ai);

    return sendfd;
}


// Handle an incoming connection from a client, or hang up.
// Return the file descriptor of the accepted connection.
// Or "-1" if there is an error.
int handle_connection(int listenfd)
{
    struct sockaddr_storage ss;
    socklen_t sin_size;
    char buf[INET_ADDRSTRLEN];
    int newfd;

    sin_size = sizeof(ss);
    newfd = accept(listenfd, (struct sockaddr *) &ss, &sin_size);

    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    get_in_addr(&ss, buf, sizeof(buf));

    printf("wserver: New connection from %s on socket %d.\n",
        buf, newfd
    );

    return newfd;      
}


// Send N bytes of buffer to newfd. Return "-1" if fail.
// Return number of bytes sent otherwise.
int lib_send(int newfd, void *buf, size_t nbytes)
{
    int bytes_sent = 0;        
    int bytes_left = nbytes;
    char *p = buf;
    int n = 0;

    while(bytes_sent < nbytes) {
        n = send(newfd, p, bytes_left, 0);
        if (n < 0) break;
        bytes_sent += n;
        bytes_left -= n;
        p += n;
    }

    return n == -1 ? -1 : bytes_sent;
} 


// Receive N bytes from newfd or until the socket is closed. 
// Return "-1" if fail. Return number of bytes received otherwise.
int lib_recv(int newfd, void *buf, size_t nbytes)
{
    int bytes_recv = 0;        
    int bytes_left = nbytes;
    char *p = buf;
    int n = 0;

    while(bytes_recv < nbytes) {
        n = recv(newfd, p, bytes_left, 0);
        if (n <= 0) break;
        bytes_recv += n;
        bytes_left -= n;
        p += n;
    }

    return n == -1 ? -1 : bytes_recv;
} 


// Send implementation for DATA_TRANSPORTER for TCP.
int data_transporter_send_tcp(DATA_TRANSPORTER *self)
{
    return lib_send(self->socketfd, self->data, self->nbytes);
}


// Recv implementation for DATA_TRANSPORTER for TCP.
int data_transporter_recv_tcp(DATA_TRANSPORTER *self)
{
    return lib_recv(self->socketfd, self->data, self->nbytes);
}


// Bare server core loop that accepts a connection
// and returns "Hello, world!\n" to the client.
// Example TCP server implementation.
void server_core(char *port, int backlog)
{
    char msg[] = "Hello, world!\n"; 
    size_t len = strlen(msg);
    int listenfd = create_server_listen_socket(port, backlog);

    install_sigchld_handler();
    while (1) 
    {
        int newfd = handle_connection(listenfd);
        if (newfd != -1 && !fork()) 
        {
            close(listenfd);

            DATA_TRANSPORTER dt = {
                msg,
                newfd,
                len,
                data_transporter_send_tcp,
                NULL
            };
            dt.send(&dt);
            close(newfd);
            exit(0);
        }
        close(newfd);
    }
}