FROM python:3.12-slim-bookworm

RUN pip install --no-cache-dir platformio==6.1.18

ENV PLATFORMIO_CORE_DIR=/opt/platformio \
    PLATFORMIO_SETTING_ENABLE_TELEMETRY=no

WORKDIR /workspace
CMD ["sh", "scripts/build.sh"]
