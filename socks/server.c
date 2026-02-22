/*
 * server -- a stream socket server demo
 * https://beej.us/guide/bgnet/html/split/client-server-background.html
 */

#include <asm-generic/socket.h> // Socket-level options: Provides SO_REUSEADDR and other SOL_SOCKET constants on Linux.
#include <stdio.h>              // Standard I/O: Required for printf, fprintf, and perror.
#include <stdlib.h>             // General utilities: Required for exit().
#include <unistd.h>             // POSIX API: Required for close() and fork().
#include <errno.h>              // Error numbers: Required for errno, used to preserve error state across waitpid calls.
#include <string.h>             // String handling: Required for memset (zeroing out the hints struct).
#include <sys/types.h>          // Primitive system data types: Defines internal types like pid_t used by waitpid and fork.
#include <sys/socket.h>         // Core Socket API: Defines socket(), bind(), listen(), accept(), send(), and setsockopt().
#include <netinet/in.h>         // Internet Protocol family: Defines sockaddr_in and sockaddr_in6 structures.
#include <netdb.h>              // Network database operations: Defines getaddrinfo, freeaddrinfo, and struct addrinfo.
#include <arpa/inet.h>          // Internet operations: Required for inet_ntop (converting binary IPs to strings).
#include <sys/wait.h>           // Process control: Required for waitpid(), used to reap zombie child processes.
#include <signal.h>             // Signal handling: Required for sigaction(), SIGCHLD, and sigemptyset().

#define PORT "3490" // The port the server listens on (as a string, since getaddrinfo expects it that way)
#define BACKLOG 10  // Maximum number of pending incoming connections queued before accept() is called

// Signal handler for SIGCHLD: reaps zombie child processes created by fork().
// Called automatically by the OS whenever a child process exits.
void sigchld_handler(int s)
{
    // Cast to void to suppress "unused parameter" compiler warnings
    (void) s;

    // Save errno before calling waitpid, since signal handlers can interrupt
    // syscalls that set errno, and we must not corrupt the caller's errno value
    int saved_errno = errno;

    // WNOHANG: Don't block — only reap children that have already exited.
    // Loop to handle multiple children that may have exited simultaneously.
    while (waitpid(-1, NULL, WNOHANG) > 0);

    // Restore errno to its original value before returning
    errno = saved_errno;
}

// Helper: returns a pointer to the IP address field within a sockaddr,
// abstracting over IPv4 (sockaddr_in.sin_addr) and IPv6 (sockaddr_in6.sin6_addr).
// Used together with inet_ntop to convert a binary address to a readable string.
void *get_in_addr(struct sockaddr *sa)
{
    if (sa->sa_family == AF_INET) { // IPv4
        return &(((struct sockaddr_in *) sa)->sin_addr);
    }
    return &(((struct sockaddr_in6 *) sa)->sin6_addr); // IPv6
}

int main(void)
{
    int sockfd, new_fd;              // sockfd: the listening socket; new_fd: the connected socket for each client
    struct addrinfo hints, *servinfo, *p; // hints: search criteria; servinfo: result list; p: iterator
    struct sockaddr_storage their_addr;   // Large enough to hold both IPv4 and IPv6 client addresses
    socklen_t sin_size;              // Size of their_addr, required by accept()
    struct sigaction sa;             // Configures how SIGCHLD is handled (zombie reaping)
    int yes = 1;                     // Used with setsockopt to enable SO_REUSEADDR
    char s[INET6_ADDRSTRLEN];        // Buffer to hold the human-readable IP string of the connected client
    int rv;                          // Return value for getaddrinfo error checking

    // Initialize hints structure to zero before setting fields
    memset(&hints, 0, sizeof(hints));

    // AF_INET: Bind to IPv4 only
    hints.ai_family = AF_INET;

    // SOCK_STREAM: We want TCP stream sockets
    hints.ai_socktype = SOCK_STREAM;

    // AI_PASSIVE: Fill in the local machine's IP automatically (used for bind())
    hints.ai_flags = AI_PASSIVE;

    // Resolve the local address and port we will listen on.
    // NULL hostname with AI_PASSIVE means "bind to all available interfaces".
    rv = getaddrinfo(NULL, PORT, &hints, &servinfo);
    if (rv != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rv));
        return 1;
    }

    // Loop through the result list and bind to the first address we can
    for (p = servinfo; p != NULL; p = p->ai_next) {
        // Create a TCP socket for this address entry
        sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sockfd == -1) {
            perror("server: socket");
            continue; // Try the next result
        }

        // SO_REUSEADDR: Allow the server to reuse the port immediately after restart,
        // avoiding "Address already in use" errors during development.
        if (setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int)) == -1) {
            perror("setsocketopt");
            exit(1);
        }

        // Bind the socket to the local address and port
        if (bind(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
            close(sockfd); // Close the failed socket before trying next address
            perror("server: bind");
            continue; // Try the next result
        }

        break; // Successfully bound — stop iterating
    }

    // Free the linked list returned by getaddrinfo; we no longer need it
    freeaddrinfo(servinfo);

    // If p is NULL, we iterated through all results without successfully binding
    if (p == NULL) {
        fprintf(stderr, "server: failed to bind\n");
        exit(1);
    }

    // Mark the socket as passive (listening for incoming connections).
    // BACKLOG defines the maximum length of the pending connection queue.
    if (listen(sockfd, BACKLOG) == -1) {
        perror("listen");
        exit(1);
    }

    // Install the SIGCHLD handler to automatically reap zombie child processes.
    sa.sa_handler = sigchld_handler; // Function to call when a child exits
    sigemptyset(&sa.sa_mask);        // Don't block any additional signals during the handler
    sa.sa_flags = SA_RESTART;        // Automatically restart interrupted system calls
    if (sigaction(SIGCHLD, &sa, NULL) == -1) {
        perror("sigaction");
        exit(1);
    }

    printf("server: waiting for connections...\n");

    // Main accept loop: runs forever, handling one client per iteration
    while (1) {
        sin_size = sizeof(their_addr);

        // Block until a client connects; returns a new socket dedicated to that client
        new_fd = accept(sockfd, (struct sockaddr *) &their_addr, &sin_size);
        if (new_fd == -1) {
            perror("accept");
            continue; // A failed accept is non-fatal; keep listening
        }

        // Convert the client's binary IP address to a human-readable string and log it
        inet_ntop(their_addr.ss_family,
            get_in_addr((struct sockaddr *) &their_addr),
            s, sizeof(s));
        printf("server: got connected from %s\n", s);

        // fork() creates a child process to handle this client,
        // allowing the parent to return immediately to accept() for the next connection.
        if (!fork()) { // Inside the child process (fork returns 0 to the child)
            close(sockfd); // Child doesn't need the listening socket

            // Send the greeting message to the client
            if (send(new_fd, "Hello, world!", 13, 0) == -1) {
                perror("send");
            }

            close(new_fd); // Done with this client connection
            exit(0);       // Child exits; SIGCHLD handler will reap it
        }

        // Parent closes its copy of the client socket;
        // the child still holds its own open copy
        close(new_fd);
    }

    return 0;
}
