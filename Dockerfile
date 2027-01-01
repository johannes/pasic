# syntax=docker/dockerfile:1
FROM ghcr.io/silkeh/clang:21

# Install any missing utilities (image already includes clang/cmake/build tools).
# libpulse0/libasound2t64: optional, let PLAY/SOUND reach the host's sound
# server through ./pasic-run (DEPENDENCIES.md).
# Common PHP extensions, enabled by default (Debian's conf.d), for examples
# and PHP interop: PDO SQLite (examples/addressbook.bas), mbstring, intl, XML
# (DOM, SimpleXML, XMLReader/Writer), cURL, BCMath, GMP, zip, readline, and
# GD (the graphics capability, designs/GRAPHICS.md); opcache is part of
# php8.4-cli. valgrind and gdb: for checking the extension.
RUN apt-get update && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        ninja-build \
        git \
        php8.4-dev \
        php8.4-cli \
        php8.4-sqlite3 \
        php8.4-mbstring \
        php8.4-intl \
        php8.4-xml \
        php8.4-curl \
        php8.4-bcmath \
        php8.4-gmp \
        php8.4-zip \
        php8.4-readline \
        php8.4-gd \
        valgrind \
        gdb \
        libpulse0 \
        libasound2t64 \
        && \
    apt-get clean && \
    rm -rf /var/lib/apt/lists/*

# Enable the extensions for every SAPI (the packages normally do this; be
# explicit, so they are available even if a package's postinst did not run).
# opcache is a zend_extension and needs no extension= line from us.
RUN phpenmod -v 8.4 -s ALL pdo_sqlite sqlite3 mbstring intl dom simplexml xml xmlreader xmlwriter xsl curl bcmath gmp zip readline gd opcache \
    && php -m | grep -qx pdo_sqlite && php -m | grep -qx gd && php -m | grep -qx mbstring && php -m | grep -qx intl

WORKDIR /workspace


