FROM ubuntu:24.04
ARG PSPDEV_RELEASE=v20261203
RUN apt-get update && apt-get install -y --no-install-recommends build-essential cmake ca-certificates curl libusb-0.1-4 \
    libreadline8t64 libgpgme11t64 libarchive13t64 libmpc3 libmpfr6 && rm -rf /var/lib/apt/lists/*
RUN case "$(uname -m)" in aarch64) A=ubuntu-24.04-arm-arm64;; *) A=ubuntu-latest-x86_64;; esac \
 && curl -fsSL "https://github.com/pspdev/pspdev/releases/download/${PSPDEV_RELEASE}/pspdev-$A.tar.gz" | tar xz -C /opt
ENV PSPDEV=/opt/pspdev PATH=/opt/pspdev/bin:$PATH
