# ZeroToHeroCORS

The goal of this project is to build a minimal but
functional HTTPS CORS Proxy written entirely with C.
An SSL library will be used for writing HTTPS part.
But the goal is to write most of the functionality
from scratch. This project consists of several steps
to reach this goal in an approachable manner.

**What is CORS?** Cross-Origin Resource Sharing (CORS) is a browser
security mechanism that blocks web pages from making requests to a
different domain than the one that served them. A CORS proxy sits
between the browser and the target server, adding the appropriate
HTTP headers so the browser permits the cross-origin response, which is useful
for development, testing, or controlled API access.

## Prerequisites

- A C compiler (e.g., `gcc`)
- A POSIX-compatible OS (Linux or macOS)
- `curl` for testing (optional)

## Build

Each component is a single C file. Compile with `gcc`:

```sh
# Echo server
gcc -o echo/echoserver echo/echoserver.c

# HTTP Proxy
gcc -o proxy/proxy proxy/proxy.c

# Sockets demos (examples)
gcc -o socks/tcp/server socks/tcp/server.c
gcc -o socks/tcp/client socks/tcp/client.c
```

## Usage

### Echo server

Listens on port `10036`.

```sh
./echo/echoserver
# In another terminal:
curl http://localhost:10036/
```

### HTTP Proxy

```sh
./proxy/proxy {source} {target} {target-port}

# Example: proxy requests from localhost to example.com
./proxy/proxy localhost example.com 80
# In another terminal:
curl -x http://localhost:10636/ http://example.com/

# Use '*' to allow any source
./proxy/proxy '*' example.com 80
```

The proxy listens on port `10636`.

## Plan

✅ 1. Simple socket programming demo -> `socks` folder,
[beej's guide](https://beej.us/guide/bgnet/html/split/index.html) for reference.

✅ 2. HTTP echo server -> `echo` folder.
   Receives a GET request, reads it into a buffer, prints it, and sends a valid HTTP response.

✅🚫 3. HTTP Proxy -> `proxy` folder.
   Routes requests from a source client to a target server and back, with source filtering, match-all (`*`) support, and timeout. Variable-length body handling is still in progress (`corsproxy` dir).

🚫 4. CORS HTTP Proxy.

🚫 5. CORS HTTPS Proxy.


Steps marked 🚫 are incomplete.

## Contributing

Contributions are welcome. The main areas that need work:

- **Variable-length body handling** -- the `corsproxy` dir has early progress on this. See [RFC 7230: 3.3](https://www.rfc-editor.org/rfc/rfc7230#section-3.3.3).
- **HTTP header parsing** -- a minimal, reusable library for reading and rewriting headers (needed for CORS manipulation).
- **Routing** -- a consistent, modular routing layer.
- **Tests** -- unit tests and integration tests.
- **Documentation** -- inline code comments and expanded docs.
- **HTTPS** -- TLS support; [BearSSL](https://bearssl.org/) is the candidate library due to its small footprint.

Open an issue or send a pull request if you'd like to tackle any of the above.

## License

MIT