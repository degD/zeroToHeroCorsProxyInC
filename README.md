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
2. HTTP echo server.
3. HTTP Proxy.
4. CORS HTTP Proxy.
5. CORS HTTPS Proxy.
