#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
task_tmp=$(mktemp -d)
trap 'rm -rf "$task_tmp"' EXIT
cc -Wall -Wextra -Werror -fsanitize=address,undefined -Imain \
  tests/prototype/pixels.c -o "$task_tmp/pixels"
"$task_tmp/pixels"
cc -O2 -fsanitize=address,undefined -Imain \
  tests/prototype/discriminator.c -o "$task_tmp/discriminator"
"$task_tmp/discriminator"
cc -Wall -Wextra -Werror -fsanitize=address,undefined -Imain \
  tests/prototype/pgm.c -o "$task_tmp/pgm"
"$task_tmp/pgm"
cc -Wall -Wextra -Werror -fsanitize=address,undefined -Imain \
  tests/prototype/controls_level.c -lm -o "$task_tmp/controls_level"
"$task_tmp/controls_level"
python3 -m unittest discover -s tests -p test_espsoup_c5.py
python3 -m unittest discover -s tests -p test_regression_tools.py
