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
cc -Wall -Wextra -Werror -fsanitize=address,undefined -Imain \
  tests/prototype/touch.c -o "$task_tmp/touch"
"$task_tmp/touch"
cc -O2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -Imain \
  tests/prototype/probe.c -lm -o "$task_tmp/probe"
"$task_tmp/probe" | tail -n 1
python3 -m unittest discover -s tests -p test_espsoup_c5.py
python3 -m unittest discover -s tests -p test_regression_tools.py
