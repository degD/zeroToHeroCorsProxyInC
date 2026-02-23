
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


#define PORT "10636"
#define BACKLOGLEN 20
#define MAXRECVSIZE 256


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

    printf("echoserver: New connection from %s on socket %d.\n",
        get_in_addr(&ss, buf, sizeof(buf)), newfd
    );

    return newfd;    
}


// Handle client data transmission or hang ups.
void handle_client_data(int newfd)
{
    char buf[MAXRECVSIZE];
    int numbytes;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0) {
        printf("%.*s", numbytes, buf);
        numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    }
    if (numbytes == 0) {
        printf("\n\nechoserver: Connection closed to socket %d.\n", newfd);
    }
    else {
        perror("recv");
    }

    close(newfd);
}


int main(void)
{
    int r;
    int listener;
    int newfd;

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
            handle_client_data(newfd);
            exit(0);
        }

        close(newfd);
    }

    return 0;
}