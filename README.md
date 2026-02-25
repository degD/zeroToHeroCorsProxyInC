# ZeroToHeroCORS

The goal of this project is to build a minimal but
functional HTTPS CORS Proxy written entirely with C.
An SSL library will be used for writing HTTPS part.
But the goal is to write most of the functionality
from scratch. This project consists of several steps
to reach this goal in an approachable manner.

## Plan

1. Simple socket programming demo -> `socks` folder,
[beej's guide](https://beej.us/guide/bgnet/html/split/index.html) for reference.

2. HTTP echo server -> `echo` folder.

    2.1. Get an HTTP GET request (from curl, maybe).

    2.2. Read it all to a buffer.

    2.3. Print the buffered request to the console.

    2.4. Preferebly, send an HTTP response to terminate connection.

3. HTTP Proxy.
4. CORS HTTP Proxy.
5. CORS HTTPS Proxy.
