#!/bin/sh
set -eu
cd "$(dirname "$0")"
temp=$(mktemp -d)
trap 'rm -rf "$temp"' EXIT
cc -std=gnu11 -O2 -Wall -Wextra -Werror -I. rtp_demo.c -o "$temp/rtp-demo"
"$temp/rtp-demo" "$@"
