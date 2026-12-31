#!/bin/sh
set -eu

pio run -e m5stack-cores3

build_dir=.pio/build/m5stack-cores3
packages_dir="${PLATFORMIO_CORE_DIR:?}/packages"
mkdir -p dist
image=$(mktemp dist/.cores3-hello-world.XXXXXX)
trap 'rm -f "$image"' EXIT

# Match the Arduino upload layout and effective flash settings in espressif32 6.12.0.
python "$packages_dir/tool-esptoolpy/esptool.py" --chip esp32s3 merge_bin \
    --flash_mode dio --flash_freq 80m --flash_size 16MB \
    -o "$image" \
    0x0 "$build_dir/bootloader.bin" \
    0x8000 "$build_dir/partitions.bin" \
    0xe000 "$packages_dir/framework-arduinoespressif32/tools/partitions/boot_app0.bin" \
    0x10000 "$build_dir/firmware.bin"

mv -f "$image" dist/cores3-hello-world.bin
printf 'Flash image: %s\n' dist/cores3-hello-world.bin
