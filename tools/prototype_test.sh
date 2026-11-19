#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
task_tmp=$(mktemp -d)
trap 'rm -rf "$task_tmp"' EXIT
cc -Wall -Wextra -Werror -fsanitize=address,undefined -Imain \
  tests/prototype/pixels.c -o "$task_tmp/pixels"
"$task_tmp/pixels"
python3 -m unittest discover -s tests -p test_espsoup_c5.py
