# Web Server Plan

## Scope

Build a small, educational, IPv4-only web server in pure C. It will support a limited HTTP/1.1 subset, C-defined routes, static files, and an optional HTTPS extension implemented with BearSSL.

The server is a learning project, not a production-ready or security-audited deployment target.

## 1. Plain HTTP Server Core

Build the POSIX networking layer without HTTP parsing or TLS.

- Create an IPv4 TCP listener with `getaddrinfo()` configured for `AF_INET`, `SOCK_STREAM`, and `AI_PASSIVE`.
- Set `SO_REUSEADDR`, then bind and listen.
- Run an accept loop and fork one child process per accepted connection.
- Have the parent close its copy of each client socket and continue accepting connections.
- Have the child close its copy of the listening socket, serve one connection, close the client socket, and exit.
- Install a `SIGCHLD` handler with `sigaction()` and `waitpid(..., WNOHANG)` to reap child processes.
- Implement byte-oriented read and write helpers. `write_all()` must handle partial writes.
- Define a transport interface so the HTTP layer can use either plain sockets or BearSSL later.

The HTTP layer must not know whether its bytes come from TCP or TLS.

### Sources

- [Beej's Guide to Network Programming](https://beej.us/guide/bgnet/)
- [`socket(2)`](https://man7.org/linux/man-pages/man2/socket.2.html), [`bind(2)`](https://man7.org/linux/man-pages/man2/bind.2.html), [`listen(2)`](https://man7.org/linux/man-pages/man2/listen.2.html), [`accept(2)`](https://man7.org/linux/man-pages/man2/accept.2.html)
- [`recv(2)`](https://man7.org/linux/man-pages/man2/recv.2.html), [`send(2)`](https://man7.org/linux/man-pages/man2/send.2.html)
- [`fork(2)`](https://man7.org/linux/man-pages/man2/fork.2.html), [`sigaction(2)`](https://man7.org/linux/man-pages/man2/sigaction.2.html), [`waitpid(2)`](https://man7.org/linux/man-pages/man2/waitpid.2.html)

## 2. Limited HTTP/1.1 Layer

Implement HTTP message parsing and response writing over the transport interface.

- Read until `\r\n\r\n`, subject to a configured header-size limit.
- Parse an HTTP/1.1 request line with an origin-form target, such as `/about` or `/search?q=c`.
- Split the request target into a path and optional query string; route using only the path.
- Parse bounded, case-insensitive headers and require a valid `Host` header.
- Support `GET`, `HEAD`, and `POST`.
- Support request bodies only through one validated `Content-Length`, with a configured maximum body size.
- Reject `Transfer-Encoding`, conflicting duplicate `Content-Length` values, malformed requests, oversized headers, and oversized bodies.
- Serve one request and one response per connection and send `Connection: close`.
- Write an exact byte-based `Content-Length` for every response body. Suppress the body for `HEAD` responses.
- Implement `200`, `201`, `204`, `400`, `404`, `405`, `413`, `431`, and `500` responses.

Treat all network input and response bodies as byte arrays. Do not use `strlen()` for data received from a socket or binary response bodies.

### Sources

- [RFC 9112: HTTP/1.1](https://www.rfc-editor.org/rfc/rfc9112.html)
- [RFC 9110: HTTP Semantics](https://www.rfc-editor.org/rfc/rfc9110.html)
- [RFC 3986: Uniform Resource Identifier Syntax](https://www.rfc-editor.org/rfc/rfc3986.html)
- [MDN HTTP messages](https://developer.mozilla.org/en-US/docs/Web/HTTP/Guides/Messages)
- [picohttpparser](https://github.com/h2o/picohttpparser), as a parser reference only
- [OWASP HTTP Request Smuggling](https://owasp.org/www-community/attacks/HTTP_Request_Smuggling)

## 3. C Routes and Static Files

Build the application-facing API after HTTP framing is reliable.

- Define a compile-time route table containing a method, exact path, and handler function.
- Return `404` if no path exists and `405` if the path exists but no handler accepts the method.
- Expose method, path, query string, selected headers, and raw body bytes to handlers.
- Provide response helpers for status, headers, content type, and byte bodies.
- Keep JSON parsing, form parsing, authentication, and templates outside the server core.
- Add one explicit static-file mount, such as `/assets/`; dynamic routes otherwise remain exact matches.
- Configure a document root in C and serve regular files under that root only.
- Reject empty, absolute, `.`, and `..` path components and malformed percent encodings.
- Prevent symbolic-link escapes with descriptor-based traversal using `openat()` and `O_NOFOLLOW`.
- Return `404` for missing files and directories. Do not provide directory listings or index-file resolution.
- Start with a small explicit MIME map: HTML, CSS, JavaScript, JSON, plain text, PNG, JPEG, SVG, and `application/octet-stream`.

### Sources

- [OWASP Path Traversal](https://owasp.org/www-community/attacks/Path_Traversal)
- [`openat(2)`](https://man7.org/linux/man-pages/man2/openat.2.html), [`open(2)`](https://man7.org/linux/man-pages/man2/open.2.html), [`fstat(2)`](https://man7.org/linux/man-pages/man2/fstat.2.html)
- [IANA Media Types](https://www.iana.org/assignments/media-types/media-types.xhtml)
- RFC 3986 sections on path syntax and percent encoding

## 4. Optional BearSSL HTTPS Extension

Add HTTPS only after HTTP is thoroughly tested over plain TCP.

- Keep the parser, router, static handler, and response writer unchanged.
- Add a separate HTTPS listener that serves the same route table as HTTP.
- Configure PEM certificate-chain and private-key paths in C.
- Decode the PEM inputs and initialize BearSSL server credentials at startup.
- For every accepted TLS socket, create a per-connection BearSSL context and complete its handshake.
- Expose decrypted reads and encrypted writes through the common transport interface.
- Call the same connection-serving function used by the plain HTTP listener.
- Build HTTPS as a separate target so plain HTTP compiles and runs without BearSSL installed.
- Test with a locally generated self-signed certificate, `curl -k`, and `openssl s_client`.

### Sources

- [BearSSL](https://www.bearssl.org/)
- [BearSSL API documentation](https://www.bearssl.org/apidoc/index.html)
- [BearSSL source browser](https://www.bearssl.org/git/BearSSL/tree/?id=HEAD)
- [RFC 8446: TLS 1.3](https://www.rfc-editor.org/rfc/rfc8446.html)
- [`curl` documentation](https://curl.se/docs/manpage.html)
- [`openssl-s_client(1)`](https://docs.openssl.org/master/man1/openssl-s_client/)

## Protocol Boundaries for v1

- HTTP/1.1 only. HTTP/2 is out of scope.
- IPv4 only.
- Origin-form request targets only.
- `GET`, `HEAD`, and `POST` are the initial documented methods.
- Do not accept request bodies for `GET` or `HEAD` initially.
- Reject chunked request bodies and all `Transfer-Encoding` values.
- Do not implement persistent connections, pipelining, `Expect: 100-continue`, WebSocket upgrades, `CONNECT`, trailers, compression, ranges, or directory indexes.
- Route handlers may be added later for other methods after the framing layer is well tested.
