# curl (src/lib/curl-8.24.0, its README-MC.md), over the game's Mbed TLS, and the game's files that use it: the
# downloads and the internet games of a system with no HTTP of its own to call. A Linux build puts them in the game; the
# Mac's in its tests alone (src/mac/CMakeLists.txt), so they're tried on both.
#
# Include it after libraries.cmake, which has Mbed TLS (mc_mbedtls). MC_SRC is the src folder. It gives:
#
#   CURL::libcurl    curl as a static library, with Mbed TLS and what it needs of the system
#   MC_CURL_SOURCES  the game's files over it: plain C++, built without the precompiled header

# curl is built by its own CMake, which finds out what the system has. Its switches are set in a function, so none
# outlives it: SDL's CMake and others read some of the same names.
function(mc_add_curl)
  # The static library alone: no program, tests, documents or installing.
  set(BUILD_SHARED_LIBS OFF)
  set(BUILD_STATIC_LIBS ON)
  set(BUILD_CURL_EXE OFF)
  set(BUILD_TESTING OFF)
  set(BUILD_EXAMPLES OFF)
  set(BUILD_LIBCURL_DOCS OFF)
  set(BUILD_MISC_DOCS OFF)
  set(ENABLE_CURL_MANUAL OFF)
  set(CURL_DISABLE_INSTALL ON)
  set(CURL_ENABLE_EXPORT_TARGET OFF)
  set(PICKY_COMPILER OFF)
  # Where it finds Perl, it wants the folder of its documents, which isn't kept.
  set(CMAKE_DISABLE_FIND_PACKAGE_Perl ON)

  # HTTP and WebSocket alone (this version has no one switch for it).
  foreach(protocol DICT FILE FTP GOPHER IMAP IPFS LDAP LDAPS MQTT POP3 RTSP SMTP TELNET TFTP)
    set(CURL_DISABLE_${protocol} ON)
  endforeach()

  # Nothing kept or read from one transfer to the next, no name looked up another way, and no sign-in but Basic, which a
  # proxy at work may ask for.
  foreach(part ALTSVC COOKIES DOH HSTS NETRC AWS BEARER_AUTH DIGEST_AUTH KERBEROS_AUTH NEGOTIATE_AUTH)
    set(CURL_DISABLE_${part} ON)
  endforeach()

  # No library of the build machine's.
  set(USE_NGHTTP2 OFF)
  set(USE_LIBIDN2 OFF)
  set(CURL_USE_LIBPSL OFF)
  set(CURL_USE_LIBSSH2 OFF)

  # These it reads from the cache alone. No certificates of its own either: the game names their file for each transfer
  # (apps/MCRedux/MCCertificates.h), so no path of the build machine's is built in.
  foreach(library ZLIB BROTLI ZSTD)
    set(CURL_${library} OFF CACHE STRING "Set by src/cmake/curl.cmake" FORCE)
  endforeach()

  foreach(place BUNDLE PATH)
    set(CURL_CA_${place} none CACHE STRING "Set by src/cmake/curl.cmake" FORCE)
  endforeach()

  # The game's Mbed TLS, by its target's name, which brings its headers' folders and the game's configuration. Its check
  # for this function would link a library not built yet.
  set(CURL_USE_MBEDTLS ON)
  set(MBEDTLS_INCLUDE_DIR ${MC_MBEDTLS_DIR}/include)
  set(MBEDTLS_LIBRARY mc_mbedtls)
  set(MBEDX509_LIBRARY mc_mbedtls)
  set(MBEDCRYPTO_LIBRARY mc_mbedtls)
  set(HAVE_MBEDTLS_DES_CRYPT_ECB 1)

  add_subdirectory(${MC_SRC}/lib/curl-8.24.0 curl EXCLUDE_FROM_ALL)
  target_compile_options(libcurl_static PRIVATE -w)
endfunction()

mc_add_curl()

set(MC_CURL_SOURCES)

foreach(name MCCertificates MCCurl MCHttpGetCurl MCWebSocketCurl)
  list(APPEND MC_CURL_SOURCES ${MC_SRC}/apps/MCRedux/${name}.cpp)
endforeach()

# The trust the relay's own TLS link asks (MCSystemTrust.h): Mbed TLS alone, with the same file of certificates.
list(APPEND MC_CURL_SOURCES ${MC_SRC}/apps/MCRedux/MCSystemTrustLinux.cpp)

set_source_files_properties(${MC_CURL_SOURCES} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
