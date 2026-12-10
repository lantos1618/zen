#!/bin/sh
set -eu

stamp=/opt/zen-toolchain-0.27.2
if [ -f "$stamp" ]; then
    exit 0
fi

export DEBIAN_FRONTEND=noninteractive
apt-get update
apt-get install -y --no-install-recommends \
    build-essential ca-certificates curl nodejs pkg-config

temporary=$(mktemp -d)
trap 'rm -rf "$temporary"' EXIT HUP INT TERM

curl --fail --location --retry 3 \
    https://github.com/tree-sitter/tree-sitter/releases/download/v0.27.2/tree-sitter-linux-arm64.gz \
    -o "$temporary/tree-sitter.gz"
printf '%s  %s\n' \
    34fcc5c4fa7bdd2058a2a45a03b6eb9a49b03a93b6d52ec750f99b1516d98d33 \
    "$temporary/tree-sitter.gz" | sha256sum -c -
gzip -dc "$temporary/tree-sitter.gz" > "$temporary/tree-sitter"
install -m 755 "$temporary/tree-sitter" /usr/local/bin/tree-sitter

curl --fail --location --retry 3 \
    https://github.com/tree-sitter/tree-sitter/archive/refs/tags/v0.27.2.tar.gz \
    -o "$temporary/source.tar.gz"
tar -xzf "$temporary/source.tar.gz" -C "$temporary"
make -C "$temporary/tree-sitter-0.27.2" -j2 PREFIX=/usr/local install
ldconfig

node --version
gcc --version
tree-sitter --version
touch "$stamp"
apt-get clean
