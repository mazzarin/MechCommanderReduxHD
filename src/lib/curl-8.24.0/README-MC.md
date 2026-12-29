# curl 8.24.0

libcurl (curl's licence, `COPYING`), the HTTP and WebSocket of a system with none of its own to call: Linux, for the
downloads and the internet games. Windows has WinHTTP and the Mac NSURLSession, so neither has it in the game; the Mac
builds it into its tests, so the files over it are tried there too.

From its release `https://github.com/curl/curl/releases/tag/curl-8_24_0`, `curl-8.24.0.tar.xz` (3,043,492 bytes, SHA-256
`fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174`, GitHub's own digest of it). Kept, unchanged, 445 of
its files: `CMakeLists.txt`, `CMake/`, `include/`, `lib/`, `scripts/CMakeLists.txt` and `COPYING`. Its program, tests,
documents, examples and other build systems aren't. `lib/` is whole, as its build lists every file; the parts switched
off compile to nothing.

Built by its own CMake, which finds out what the system has, with `src/cmake/curl.cmake`'s switches:

- the static library alone, over the game's Mbed TLS (`src/lib/mbedtls-3.6.8`) with the game's configuration;
- HTTP, HTTPS and WebSocket, each other protocol off by its own switch;
- off: compression, HTTP/2, international names, the public suffix list, SSH; cookies, HSTS, alt-svc, DNS over HTTPS and
  `.netrc`; every sign-in but Basic, which a proxy at work may ask for;
- no place for certificates built in: the game names the file for each transfer (`src/apps/MCRedux/MCCertificates.h`).

Two things to keep to (`src/apps/MCRedux/MCCurl.cpp` does):

- `MCStartTlsThreading()` before `curl_global_init`, which starts Mbed TLS and so needs the game's locks;
- never `curl_global_cleanup`: it frees Mbed TLS's shared key store, which the internet games' links use too.

Its known holes are listed for this version at `https://curl.se/docs/vuln-8.24.0.json`.
