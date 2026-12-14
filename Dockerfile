# ==============================================================================
# PrismQuanta Linux Ecosystem Container (Multi-Stage)
#
# Builds the PrismQuanta C++17 interface, the zero-dependency TUI/CLI installer,
# and all selected Linux-compatible quanta_* binaries (up to all 18 Linux repos,
# including glia_sorrel, lista_sorrel, quantalista-tui/bridge, QuantaSerene,
# tissdb, quanta_alarma, kb_cli/kb_review, parent_controller, etc.).
#
# Examples:
#   # Full Linux ecosystem (all 18 Linux-compatible quanta_* repos)
#   docker build -t prismquanta:latest .
#
#   # Core zero-dependency set only (faster build)
#   docker build --build-arg QUANTA_PROJECTS=core -t prismquanta:core .
#
#   # Selected subset of repositories
#   docker build --build-arg QUANTA_PROJECTS=quanta_glia,quanta_alarma,quanta_tissu -t prismquanta:mini .
#
#   # Launch interactive shell with all binaries on PATH (~/.quanta/bin)
#   docker run --rm -it prismquanta:latest
# ==============================================================================

FROM debian:bookworm-slim AS builder

ARG DEBIAN_FRONTEND=noninteractive
ARG QUANTA_ORG_URL=https://github.com/drtamarojgreen
ARG QUANTA_PROJECTS=all
ARG ENABLE_OPTIONAL_DEPS=libpq,net_crypto
ARG BUILD_JOBS=2
ARG RUN_SDD_TESTS=1

RUN apt-get update && apt-get install -y --no-install-recommends \
        bash \
        build-essential \
        ca-certificates \
        cmake \
        curl \
        g++ \
        git \
        libcurl4-openssl-dev \
        libical-dev \
        libpq-dev \
        libssl-dev \
        make \
        ninja-build \
        pkg-config \
        python3 \
    && rm -rf /var/lib/apt/lists/*

ENV WORKSPACE_ROOT=/opt/prismquanta/src
ENV QUANTA_STAGE=/opt/quanta

WORKDIR ${WORKSPACE_ROOT}/prismquanta
COPY . .

# 1. Build & verify prismquanta/installer (unit tests + adversarial SDD selftest + 5 SDD suites)
RUN cmake -S installer -B installer/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    && cmake --build installer/build -j "${BUILD_JOBS}" \
    && ctest --test-dir installer/build --output-on-failure \
    && if [ "${RUN_SDD_TESTS}" = "1" ]; then \
         bash installer/tests/sdd/selftest/run_selftest.sh installer/build/installer_sdd_tests; \
       fi

# 2. Build & verify prismquanta/interface (pq_daemon + prismquanta_interface)
RUN cmake -S interface -B interface/build -G Ninja -DCMAKE_BUILD_TYPE=Release \
    && cmake --build interface/build -j "${BUILD_JOBS}" \
    && ctest --test-dir interface/build --output-on-failure

# 3. Stage PrismQuanta's own binaries into /opt/quanta/bin
RUN mkdir -p "${QUANTA_STAGE}/bin" "${QUANTA_STAGE}/share" \
    && cp installer/build/prismquanta_installer "${QUANTA_STAGE}/bin/prismquanta_installer" \
    && cp interface/build/pq_daemon "${QUANTA_STAGE}/bin/pq_daemon" \
    && cp interface/build/prismquanta_interface "${QUANTA_STAGE}/bin/prismquanta_interface" \
    && chmod 755 "${QUANTA_STAGE}/bin/"*

# 4. Clone requested Linux quanta_* repositories locally and build/install them
RUN set -eu; \
    CLONE_ARGS="--clone-only --workspace ${WORKSPACE_ROOT} --org-url ${QUANTA_ORG_URL}"; \
    DEP_ARGS=""; \
    if [ -n "${ENABLE_OPTIONAL_DEPS}" ]; then \
        OLD_IFS="$IFS"; IFS=','; \
        for dep in ${ENABLE_OPTIONAL_DEPS}; do \
            [ -n "$dep" ] && DEP_ARGS="${DEP_ARGS} --enable-dep ${dep}"; \
        done; \
        IFS="$OLD_IFS"; \
    fi; \
    if [ "${QUANTA_PROJECTS}" = "all" ]; then \
        sh install.sh ${CLONE_ARGS}; \
        ALL_LINUX="quanta_alarma,quanta_cerebra,quanta_cogno,quanta_dorsa,quanta_ethos,quanta_glia,quanta_haba,quanta_lista,quanta_memora,quanta_occipita,quanta_porto,quanta_pulsa,quanta_quilida,quanta_retina,quanta_sensa,quanta_serene,quanta_synapse,quanta_tissu"; \
        "${QUANTA_STAGE}/bin/prismquanta_installer" \
            --workspace-root "${WORKSPACE_ROOT}" \
            --quanta-home "${QUANTA_STAGE}" \
            --bin-dir "${QUANTA_STAGE}/bin" \
            --projects "${ALL_LINUX}" \
            ${DEP_ARGS} \
            --jobs "${BUILD_JOBS}" \
            --no-path; \
    elif [ "${QUANTA_PROJECTS}" = "core" ]; then \
        sh install.sh ${CLONE_ARGS}; \
        "${QUANTA_STAGE}/bin/prismquanta_installer" \
            --workspace-root "${WORKSPACE_ROOT}" \
            --quanta-home "${QUANTA_STAGE}" \
            --bin-dir "${QUANTA_STAGE}/bin" \
            --install-core \
            ${DEP_ARGS} \
            --jobs "${BUILD_JOBS}" \
            --no-path; \
    else \
        sh install.sh ${CLONE_ARGS} --projects "${QUANTA_PROJECTS}"; \
        "${QUANTA_STAGE}/bin/prismquanta_installer" \
            --workspace-root "${WORKSPACE_ROOT}" \
            --quanta-home "${QUANTA_STAGE}" \
            --bin-dir "${QUANTA_STAGE}/bin" \
            --projects "${QUANTA_PROJECTS}" \
            ${DEP_ARGS} \
            --jobs "${BUILD_JOBS}" \
            --no-path; \
    fi

# ==============================================================================
# Stage 2: Minimal Linux Runtime Image
# ==============================================================================
FROM debian:bookworm-slim AS runtime

ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        bash \
        ca-certificates \
        curl \
        git \
        libcurl4 \
        libical3 \
        libpq5 \
        libssl3 \
        libstdc++6 \
        python3 \
    && rm -rf /var/lib/apt/lists/* \
    && useradd -m -s /bin/bash prismquanta

ENV QUANTA_HOME=/home/prismquanta/.quanta
ENV GLIA_HOME=/home/prismquanta/.glia
ENV PRISM_QUANTA_ROOT=/home/prismquanta/prismquanta
ENV PATH="/home/prismquanta/.quanta/bin:${PATH}"

COPY --from=builder --chown=prismquanta:prismquanta /opt/quanta /home/prismquanta/.quanta
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/config /home/prismquanta/prismquanta/config
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/rules /home/prismquanta/prismquanta/rules
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/prompts /home/prismquanta/prismquanta/prompts
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/scripts /home/prismquanta/prismquanta/scripts
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/environment.txt /home/prismquanta/prismquanta/environment.txt
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/setup_environment.sh /home/prismquanta/prismquanta/setup_environment.sh
COPY --from=builder --chown=prismquanta:prismquanta /opt/prismquanta/src/prismquanta/install.sh /home/prismquanta/prismquanta/install.sh

RUN mkdir -p /home/prismquanta/.glia /home/prismquanta/prismquanta/logs /home/prismquanta/prismquanta/memory \
    && if [ -f /home/prismquanta/.quanta/share/quanta_glia/rules.xml ]; then \
         cp /home/prismquanta/.quanta/share/quanta_glia/rules.xml /home/prismquanta/.glia/rules.xml; \
       fi \
    && chown -R prismquanta:prismquanta /home/prismquanta/.glia /home/prismquanta/prismquanta

USER prismquanta
WORKDIR /home/prismquanta/prismquanta

CMD ["/bin/bash"]
