#!/bin/sh
set -eu

cd "$(dirname "$0")/.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
cc=${CC:-cc}

run_test() {
  name=$1
  shift
  # Allow optional compiler flags, e.g. CFLAGS=-fsanitize=address,undefined.
  "$cc" -std=c11 -Wall -Wextra -Werror -O2 ${CFLAGS:-} -I. "$@" -o "$out/$name"
  "$out/$name"
  echo "$name passed"
}

run_test msc -Itests/msc tests/msc/test_msc.c
run_test storage -Itests/storage -DBOOT_SELECTION_STORAGE_OFFSET=0x1FF000 \
  boot_storage.c tests/storage/test_storage.c
run_test display -Itests/display st7735.c tft_art.S tests/display/test_display.c
run_test esp8285 -Itests/esp8285 '-DWIFI_SSID="private"' '-DWIFI_PASSWORD="secret"' \
  esp8285.c tests/esp8285/test_esp8285.c
run_test offline -Itests/esp8285 '-DWIFI_SSID=""' esp8285.c tests/esp8285/test_esp8285.c
run_test wifi_only -Itests/esp8285 '-DWIFI_SSID="private"' '-DWIFI_PASSWORD="secret"' \
  esp8285_wifi_only.c tests/esp8285/test_wifi_only.c
