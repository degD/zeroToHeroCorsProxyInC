/*
 * showip.c
 * Show IP address for a given host.
 * https://beej.us/guide/bgnet/html/split/system-calls-or-bust.html
 */

#include <stdio.h>      // Standard I/O: Required for printf and fprintf (outputting to screen/stderr).
#include <string.h>     // String handling: Required for memset (zeroing out the hints struct).
#include <sys/types.h>  // Primitive system data types: Defines internal types like size_t and ssizet_t.
#include <sys/socket.h> // Core Socket API: Defines socket constants (AF_INET), structures, and functions.
#include <netdb.h>      // Network database operations: Defines getaddrinfo, freeaddrinfo, and struct addrinfo.
#include <arpa/inet.h>  // Internet operations: Required for inet_ntop (converting binary IPs to strings).
#include <netinet/in.h> // Internet Protocol family: Defines sockaddr_in and sockaddr_in6 structures.

int main(int argc, char *argv[])
{
    // addrinfo structures hold host address information
    // hints: defines criteria for the search
    // res: pointer to a linked list of results returned by getaddrinfo
    // p: iterator for the linked list
    struct addrinfo hints, *res, *p;
    int status;
    char ipstr[INET6_ADDRSTRLEN]; // Buffer to hold the human-readable IP string

    // Validate command line arguments
    if (argc != 2) {
        fprintf(stderr, "usage: showip hostname\n");
        return 1;
    }

    // Initialize hints structure to zero
    memset(&hints, 0, sizeof(hints));

    // AF_UNSPEC: Don't care if it's IPv4 (AF_INET) or IPv6 (AF_INET6)
    hints.ai_family = AF_UNSPEC;

    // SOCK_STREAM: We want TCP stream sockets
    hints.ai_socktype = SOCK_STREAM;

    // Perform DNS lookup. argv[1] is the hostname.
    // NULL service means we aren't looking for a specific port.
    status = getaddrinfo(argv[1], NULL, &hints, &res);
    if (status != 0) {
        // gai_strerror converts error codes into human-readable strings
        fprintf(stderr, "getaddrinfo: %s\n", gai_strerror(status));
        return 2;
    }

    printf("IP address for %s:\n\n", argv[1]);

    // Walk the linked list of results returned by the DNS resolver
    for (p = res; p != NULL; p = p->ai_next) {
        void *addr;
        char *ipver;

        // Extract the IP address pointer based on the protocol family
        if (p->ai_family == AF_INET) { // IPv4
            struct sockaddr_in *ipv4 = (struct sockaddr_in *)p->ai_addr;
            addr = &(ipv4->sin_addr);
            ipver = "IPv4";
        }
        else { // IPv6 (AF_INET6)
            struct sockaddr_in6 *ipv6 = (struct sockaddr_in6 *)p->ai_addr;
            addr = &(ipv6->sin6_addr);
            ipver = "IPv6";
        }

        // Convert the binary IP address to a string (Network To Presentation)
        inet_ntop(p->ai_family, addr, ipstr, sizeof(ipstr));
        printf("  %s: %s\n", ipver, ipstr);
    }

    // Crucial: Free the memory allocated by getaddrinfo
    freeaddrinfo(res);
    return 0;
}
