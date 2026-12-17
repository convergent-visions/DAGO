FROM ubuntu:22.04

COPY --from=ghcr.io/astral-sh/uv:latest /uv /uvx /bin/

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    cmake git libgtest-dev gdb g++ libboost-all-dev \
    autoconf libtool pkg-config \
    protobuf-compiler libprotobuf-dev \
    protobuf-compiler-grpc libgrpc-dev libgrpc++-dev \
    build-essential \
    dos2unix \
    python3 \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY py_qap_solving_scripts/pyproject.toml /app/py_qap_solving_scripts/pyproject.toml
RUN uv pip install --system --break-system-packages --no-cache \
    -r /app/py_qap_solving_scripts/pyproject.toml

COPY . .

RUN find /app -type f -exec dos2unix {} + && \
    chmod +x /app/compile_project.sh /app/run_project.sh

COPY docker-entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

EXPOSE 30311 30312 30313 30314 30315

ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]
