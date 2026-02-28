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
#define MAXRECVSIZE 4096
#define CRLF "\r\n\r\n"
#define MATCHALL "*"

#define DEBUG 0     // Make 0 to disable DEBUG print statements.


// Function prototypes.
void sigchld_handler(int s);
int install_sigchld_handler(void);
int create_listener_socket(void);
int create_target_socket(void);
int handle_connection(int listener);
char *recv_http(int newfd);
int send_http(int newfd, char *http);
const char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size);

// Global static variables.
char *source, *target, *targetport;

int main(int argc, char *argv[])
{
    int r;
    int listener, targetfd;
    int newfd;
    char *request, *response;

    if (argc != 4) {
        printf("proxy {source} {target} {target port}\n");
        return 0;
    }

    source = argv[1];
    target = argv[2];
    targetport = argv[3];

    r = install_sigchld_handler();
    if (r == -1) {
        return 1;
    }

    listener = create_listener_socket();
    if (listener == -1) {
        return 1;
    }

    printf("  proxy: waiting for connections...\n");

    while (1) {
        newfd = handle_connection(listener);

        // Each request/response pair require a new connection
        // with the target server.
        targetfd = create_target_socket();
        if (targetfd == -1) {
            return 1;
        }
        
        // Children of the main process will handle routing.
        if (!fork()) {
            // 1. Get request from client.
            close(listener);
            request = recv_http(newfd);
            if (request) {
                if (DEBUG) puts("Received request.");

                // 2. Route to server.
                r = send_http(targetfd, request);
                if (r == -1) {
                    close(targetfd);
                    close(newfd);
                    exit(1);
                }
                if (DEBUG) puts("Routed request.");
                
                // 3. Get response from server.
                response = recv_http(targetfd);
                if (response) {
                    if (DEBUG) puts("Received response.");
                    
                    // 4. Route response back to client.
                    r = send_http(newfd, response);
                    if (r == -1) {
                        close(targetfd);
                        close(newfd);
                        exit(1);
                    }                    
                    if (DEBUG) puts("Routed response.");
                }
            }

            close(targetfd);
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

    if (DEBUG) puts("SIGCHLD handler ready.");
    return 0;
}


// Returns a pointer to the IPv4 address within a sockaddr_storage.
const char *get_in_addr(struct sockaddr_storage *ss, char *buf, size_t size)
{
    void *src;
    src = &(((struct sockaddr_in *) ss)->sin_addr);
    return inet_ntop(ss->ss_family, src, buf, size);
}


// Compare if two given IPv4 addresses or hostnames resolve to same IPs.
// Returns "1" if one parameter is MATCHALL. 
// Returns "1" if they do, "0" otherwise.
int compare_hostname_addr(char *addr1, char *addr2)
{
    struct addrinfo hints;
    struct addrinfo *res1, *p1, *res2, *p2;
    struct sockaddr_in *sa1, *sa2;
    void *sa1_addr, *sa2_addr;
    int r, s1, s2;

    if (!strcmp(addr1, MATCHALL) || !strcmp(addr2, MATCHALL)) {
        if (DEBUG) puts("MATCHALL used.");
        return 1;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    // Perform DNS lookup for given addresses or hostnames.
    s1 = getaddrinfo(addr1, NULL, &hints, &res1);
    s2 = getaddrinfo(addr2, NULL, &hints, &res2);

    // One of the DNS lookups failed.
    if (s1 != 0) {
        fprintf(stderr, "getaddrinfo (addr1): %s\n", gai_strerror(s1));
        if (s2 == 0) freeaddrinfo(res2);
        return 0;
    }
    if (s2 != 0) {
        fprintf(stderr, "getaddrinfo (addr2): %s\n", gai_strerror(s2));
        freeaddrinfo(res1);
        return 0;
    }

    // Comparing IPv4 results from DNS resolver.
    for (p1 = res1; p1 != NULL; p1 = p1->ai_next) {
        for (p2 = res2; p2 != NULL; p2 = p2->ai_next) {
            sa1 = (struct sockaddr_in *) p1->ai_addr;
            sa1_addr = &(sa1->sin_addr);
            sa2 = (struct sockaddr_in *) p2->ai_addr;
            sa2_addr = &(sa2->sin_addr);
            
            // They matched. IPv4 addresses are 4 bytes long.
            r = memcmp(sa1_addr, sa2_addr, 4);
            if (r == 0) {
                freeaddrinfo(res1);
                freeaddrinfo(res2);
                return 1;
            }
        }
    }

    // They didn't match.
    freeaddrinfo(res1);
    freeaddrinfo(res2);
    return 0;
}


// Create and return a socket's file descriptor for target.
// Or "-1" if there is an error.
int create_target_socket(void)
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
        fprintf(stderr, "  proxy: %s\n", gai_strerror(r));
        return -1;
    }

    for (p = ai; p != NULL; p = p->ai_next) {
        targetfd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (targetfd == -1) {
            perror("target: socket");
            continue;
        }

        // Set socket timeout.
        tv.tv_sec = 2;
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
        fprintf(stderr, "  proxy: failed to connect to target.\n");
        return -1; 
    }

    freeaddrinfo(ai);

    if (DEBUG) puts("Socket to target ready.");
    return targetfd;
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
        fprintf(stderr, "  proxy: %s\n", gai_strerror(r));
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

    if (DEBUG) puts("Listener ready.");
    return listener;
}


// Handle an incoming connection by accepting it.
// Return the file descriptor of the accepted connection.
// Or "-1" if therer is an error.
int handle_connection(int listener)
{
    struct sockaddr_storage ss;
    socklen_t sin_size;
    char buf[INET_ADDRSTRLEN];
    int newfd;
    int r;

    sin_size = sizeof(ss);
    newfd = accept(listener, (struct sockaddr *) &ss, &sin_size);

    if (newfd == -1) {
        perror("accept");
        return -1;
    }

    get_in_addr(&ss, buf, sizeof(buf));

    // Should drop connections not from source.
    r = compare_hostname_addr(buf, source);
    if (r == 0) {
        close(newfd);
        fprintf(stderr, "  proxy: Dropped connection from %s (not source).\n", buf);
        return -1;
    }

    printf("  proxy: New connection from %s on socket %d.\n",
        buf, newfd
    );

    return newfd;    
}


// Receive an HTTP request. Return a pointer to received request.
// Or return NULL in case of an error.
char *recv_http(int newfd)
{
    char buf[MAXRECVSIZE];
    char *p, *q;
    char *request = malloc(1);
    int requestsize = 1;
    int numbytes;
    int contentlen = -1;
    int headerslen = -1;

    numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    while (numbytes > 0)
    {
        // Reallocate request buffer according to number of bytes read.
        requestsize += numbytes;
        p = realloc(request, requestsize * sizeof(char));
        if (p == NULL) {
            free(request);
            fprintf(stderr, "  proxy: Failed to realloc request.\n");
            return NULL;
        }
        request = p;

        // Append received data from temporary buffer to request buffer.
        memcpy(request+requestsize-numbytes-1, buf, numbytes * sizeof(char));

        // Is headers complete? Is ending with CRLF?
        request[requestsize-1] = '\0';
        if (contentlen == -1 && (p = strstr(request, CRLF))) {

            // Checking if request have "Content-Length" header.
            q = strstr(request, "Content-Length: ");
            
            if (q) {
                // It has the header, trying to parse value.
                sscanf(q, "Content-Length: %d", &contentlen);
                if (contentlen == -1) {
                    free(request);
                    fprintf(stderr, "  proxy: Broken header format.\n");
                    return NULL;
                }
                headerslen = p - request + 4;
            }
            else {
                // It has no header, therefore no content (TODO: Take into account chunks).
                if (DEBUG) printf("\n%.*s\n", requestsize, request);
                return request;
            }
        }

        // Request completely received.
        if (contentlen != -1 && (headerslen + contentlen <= requestsize)) {
            if (DEBUG) printf("\n%.*s\n", requestsize, request);
            return request;
        }

        numbytes = recv(newfd, buf, MAXRECVSIZE, 0);
    } 
    if (numbytes == 0) {
        if (DEBUG) printf("\n%.*s\n", requestsize, request);
        printf("  proxy: Connection closed by socket %d.\n", newfd);
    }
    else {
        perror("recv");
    }
    free(request);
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
