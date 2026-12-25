# TradeOS Linux — Pure C++20 Minimal Trading OS Container (Zero Python)
FROM ubuntu:24.04 AS builder

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ make pkg-config libssl-dev libcairo2-dev libx11-dev ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . /src/
RUN make

FROM ubuntu:24.04

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
    libssl3 libcairo2 libx11-6 iproute2 ethtool numactl ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /opt/tradeos
COPY --from=builder /src/engine/tradeos-engine /opt/tradeos/bin/tradeos-engine
COPY --from=builder /src/desktop/tradeos-desktop /opt/tradeos/bin/tradeos-desktop
COPY tuning/ /opt/tradeos/tuning/

CMD ["/opt/tradeos/bin/tradeos-desktop", "--headless-test"]
