#!/bin/sh
set -eu

exec cmake -P "$(dirname -- "$0")/cmake/Build.cmake"
