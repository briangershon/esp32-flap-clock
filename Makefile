.DEFAULT_GOAL := build
.PHONY: build upload

export PORT

build:
	docker build --tag cores3-hello-world-build .
	docker run --rm \
		--mount "type=bind,source=$(CURDIR),target=/workspace" \
		--mount "type=volume,source=cores3-hello-world-platformio,target=/opt/platformio" \
		cores3-hello-world-build

upload:
	@set -eu; \
	image=dist/cores3-hello-world.bin; \
	if [ ! -s "$$image" ]; then \
		printf '%s\n' 'Firmware image missing. Run make build first.' >&2; \
		exit 1; \
	fi; \
	port="$${PORT:-}"; \
	if [ -z "$$port" ]; then \
		set -- /dev/cu.usbmodem*; \
		if [ "$$#" -gt 1 ]; then \
			printf '%s\n' 'Multiple USB serial ports found. Run make upload PORT=<device> with one of:' "$$@" >&2; \
			exit 1; \
		fi; \
		if [ ! -c "$$1" ]; then \
			printf '%s\n' 'No CoreS3 serial port found. Connect a USB data cable and hold Reset until the green LED lights.' >&2; \
			exit 1; \
		fi; \
		port="$$1"; \
	fi; \
	if [ ! -c "$$port" ]; then \
		printf 'Serial device not found: %s\n' "$$port" >&2; \
		exit 1; \
	fi; \
	exec uvx --from esptool==5.1.0 esptool --chip esp32s3 --port "$$port" \
		--before default-reset --after hard-reset write-flash 0x0 "$$image"
