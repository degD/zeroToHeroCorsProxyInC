/*
pollserver.c
https://beej.us/guide/bgnet/html/split/slightly-advanced-techniques.html
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <poll.h>

#define PORT "9034" // will listen on that port


/*
Wrapper to deal with different IP versions (4 vs 6)
addr: struct sockaddr_in or struct sockaddr_in6
*/
const char *inet_ntop2(void *addr, char *buf, size_t size) 
{
    struct sockaddr_storage *sas = addr;
    struct sockaddr_in *sa4;
    struct sockaddr_in6 *sa6;
    void *src;

    switch (sas->ss_family) {
        case AF_INET:
            sa4 = addr;
            src = &(sa4->sin_addr);
            break;
        case AF_INET6:
            sa6 = addr;
            src = &(sa6->sin6_addr);
            break;
        default:
            return NULL;
    }

    return inet_ntop(sas->ss_family, src, buf, size);
}


/*
Create and return a listening socket's file descriptor
*/
int get_listener_socket(void)
{
    int listener;
    int yes = 1;
    int r;

    struct addrinfo hints, *ai, *p;

    // get a socket and bind to it
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;

    r = getaddrinfo(NULL, PORT, &hints, &ai);
    if (r != 0) {
        fprintf(stderr, "pollserver: %s\n", gai_strerror(r));
        exit(1);
    }

    for (p = ai; p != NULL; p = p->ai_next) {
        listener = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (listener < 0) {
            continue;
        }

        // to enable reuse of sockets
        setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(int));

        r = bind(listener, p->ai_addr, p->ai_addrlen);
        if (r < 0) {
            close(listener);
            continue;
        }

        break;
    }
    
    if (p == NULL) {
        return -1;
    }

    freeaddrinfo(ai);

    r = listen(listener, 10);
    if (r == -1) {
        return -1;
    }

    return listener;
}


/*
Add a new file descriptor to the poll set.
*/
void add_to_pfds(struct pollfd **pfds, int newfd, int *fdcount, int *fdsize)
{
    // double array size if don't have any room left
    if (*fdcount == *fdsize) {
        *fdsize *= 2;
        *pfds = realloc(*pfds, sizeof(**pfds) * (*fdsize));
    }

    (*pfds)[*fdcount].fd = newfd;
    (*pfds)[*fdcount].events = POLLIN;  // check for ready to read
    (*pfds)[*fdcount].revents = 0;

    (*fdcount)++;
}


/*
Remove a file descriptor at a given index from the poll set
*/
void del_from_pfds(struct pollfd pfds[], int i, int *fdcount)
{   
    // copy the one from the end over the one we want to delete
    pfds[i] = pfds[*fdcount-1];
    (*fdcount)--;
}


/*
Handle new, incoming connections.
*/
void handle_new_connection(
    int listener, 
    int *fdcount, 
    int *fdsize, 
    struct pollfd **pfds
) {
    struct sockaddr_storage remoteaddr; // client address
    socklen_t addrlen;
    int newfd;
    char remoteIP[INET6_ADDRSTRLEN];

    addrlen = sizeof(remoteaddr);
    newfd = accept(listener, (struct sockaddr *)&remoteaddr, &addrlen);

    if (newfd == -1) {
        perror("accept");
    }
    else {
        add_to_pfds(pfds, newfd, fdcount, fdsize);
        printf("pollserver: new connection from %s on socket %d\n",
            inet_ntop2(&remoteaddr, remoteIP, sizeof(remoteIP)), newfd);
    }
}


/*
Handle client data transmittion or hang ups.
*/
void handle_client_data(
    int listener,
    int *fdcount,
    struct pollfd *pfds,
    int *pfd_i
) {
    char buf[256];  // client data buffer
    
    int nbytes = recv(pfds[*pfd_i].fd, buf, sizeof(buf), 0);

    int sender_fd = pfds[*pfd_i].fd;

    if (nbytes <= 0) {
        if (nbytes == 0) {
            // connection closed
            printf("pollserver: socket %d hung up\n", sender_fd);
        }
        else {
            perror("recv");
        }

        close(pfds[*pfd_i].fd);
        del_from_pfds(pfds, *pfd_i, fdcount);

        // reexamine the slot we just deleted
        (*pfd_i)--;
    }
    else {
        printf("pollserver: recv from fd %d: %.*s", sender_fd, nbytes, buf);

        // send to everyone!
        for (int j = 0; j < *fdcount; j++) {
            int dest_fd = pfds[j].fd;

            // except the listener and ourserlves
            if (dest_fd != listener && dest_fd != sender_fd) {
                int r = send(dest_fd, buf, nbytes, 0);
                if (r == -1) {
                    perror("send");
                } 
            }
        }
    }
}

// TODO: comment all the function descriptions


void process_connections(
    int listener,
    int *fd_count,
    int *fd_size,
    struct pollfd **pfds
) {
    // check if someone is ready to read
    for (int i = 0; i < *fd_count; i++) {

        // we got one!
        if ((*pfds)[i].revents & (POLLIN | POLLHUP)) {

            // we are the listener and there is a new connection
            if ((*pfds)[i].fd == listener) {
                handle_new_connection(listener, fd_count, fd_size, pfds);
            }
            // we are just a regular client
            else {
                handle_client_data(listener, fd_count, *pfds, &i);
            }
        }
    }
}


int main(void)
{
    int listener;

    // start with a room for 5 connections
    // we will realloc more size if necessary
    int fdsize = 5;
    int fdcount = 0;
    struct pollfd *pfds = malloc(sizeof(*pfds) * fdsize);

    listener = get_listener_socket();
    if (listener == -1) {
        fprintf(stderr, "error getting listening socket\n");
        exit(1);
    }

    // add the listener to the set
    // report ready to read on incoming connection
    pfds[0].fd = listener;
    pfds[0].events = POLLIN;

    fdcount = 1;    // for listener
    puts("pollserver: waiting for connections...");

    for (;;) {
        int pollcount = poll(pfds, fdcount, -1);

        if (pollcount == -1) {
            perror("poll");
            exit(1);
        }

        // run through connections, looking for data to read
        process_connections(listener, &fdcount, &fdsize, &pfds);
    }

    free(pfds);
}