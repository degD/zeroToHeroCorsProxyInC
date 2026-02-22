/*
 * client.c -- a stream socket client demo
 * https://beej.us/guide/bgnet/html/split/client-server-background.html
 */

#include <stdio.h>       // Standard I/O: Required for printf, fprintf, and perror.
#include <stdlib.h>      // General utilities: Required for exit().
#include <unistd.h>      // POSIX API: Required for close().
#include <errno.h>       // Error numbers: Required for errno (indirectly via perror and network calls).
#include <string.h>      // String handling: Required for memset (zeroing out the hints struct).
#include <netdb.h>       // Network database operations: Defines getaddrinfo, freeaddrinfo, and struct addrinfo.
#include <sys/types.h>   // Primitive system data types: Defines internal types used by socket calls.
#include <netinet/in.h>  // Internet Protocol family: Defines sockaddr_in and sockaddr_in6 structures.
#include <sys/socket.h>  // Core Socket API: Defines socket(), connect(), recv(), and related constants.
#include <arpa/inet.h>   // Internet operations: Required for inet_ntop (converting binary IPs to strings).

#define PORT "3490"      // The port to connect to on the server (as a string, since getaddrinfo expects it that way)
#define MAXDATASIZE 100  // Maximum number of bytes we can receive from the server in a single recv() call

// Helper: returns a pointer to the IP address field within a sockaddr,
// abstracting over IPv4 (sockaddr_in.sin_addr) and IPv6 (sockaddr_in6.sin6_addr).
// Used together with inet_ntop to convert a binary address to a readable string.
void *get_in_addr(struct sockaddr *sa)
{
    if (sa->sa_family == AF_INET) { // IPv4
        return &(((struct sockaddr_in *)sa)->sin_addr);
    }
    return &(((struct sockaddr_in6 *)sa)->sin6_addr); // IPv6
}

int main(int argc, char *argv[])
{
    int sockfd, numbytes;            // sockfd: the connected socket; numbytes: bytes received from the server
    char buf[MAXDATASIZE];           // Buffer to hold the message received from the server
    struct addrinfo hints, *servinfo, *p; // hints: search criteria; servinfo: result list; p: iterator
    int rv;                          // Return value for getaddrinfo error checking
    char s[INET6_ADDRSTRLEN];        // Buffer to hold the human-readable IP string of the server

    // Require exactly one argument: the server's hostname or IP address
    if (argc != 2) {
        fprintf(stderr, "usage: client hostname\n");
        exit(1);
    }

    // Initialize hints structure to zero before setting fields
    memset(&hints, 0, sizeof(hints));

    // AF_UNSPEC: Accept both IPv4 and IPv6 results from getaddrinfo
    hints.ai_family = AF_UNSPEC;

    // SOCK_STREAM: We want TCP stream sockets
    hints.ai_socktype = SOCK_STREAM;

    // Resolve the server's address and port into a linked list of candidates.
    // argv[1] is the hostname or IP provided on the command line.
    rv = getaddrinfo(argv[1], PORT, &hints, &servinfo);
    if (rv != 0) {
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(rv));
        exit(1);
    }

    // Loop through the result list and connect to the first address that succeeds
    for (p = servinfo; p != NULL; p = p->ai_next) {
        // Create a TCP socket for this address entry
        sockfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sockfd == -1) {
            perror("client: socket");
            continue; // Try the next result
        }

        // Convert the candidate server address to a readable string and log the attempt
        inet_ntop(p->ai_family, 
            get_in_addr((struct sockaddr *)p->ai_addr),
            s, sizeof(s));
        printf("client: attempting connection to %s\n", s);

        // Initiate the TCP three-way handshake to the server
        if (connect(sockfd, p->ai_addr, p->ai_addrlen) == -1) {
            perror("client: connect");
            close(sockfd); // Close the failed socket before trying next address
            continue;      // Try the next result
        }

        break; // Successfully connected — stop iterating
    }

    // If p is NULL, we iterated through all results without successfully connecting
    if (p == NULL) {
        fprintf(stderr, "client: failed to connect\n");
        exit(2);
    }

    // Log the address of the server we actually connected to
    inet_ntop(p->ai_family,
        get_in_addr((struct sockaddr *)p->ai_addr),
        s, sizeof(s));
    printf("client: connected to %s\n", s);

    // Free the linked list returned by getaddrinfo; we no longer need it
    freeaddrinfo(servinfo);

    // Block until the server sends data, then store it in buf.
    // MAXDATASIZE-1 leaves room for the null terminator we add below.
    numbytes = recv(sockfd, buf, MAXDATASIZE-1, 0);
    if (numbytes == -1) {
        perror("recv");
        exit(1);
    }

    // Null-terminate the received bytes so buf can be treated as a C string
    buf[numbytes] = '\0';
    printf("client: received '%s'\n", buf);
    
    close(sockfd); // Connection is complete; release the socket
    return 0;
}