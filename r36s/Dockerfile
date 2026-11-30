# Cross toolchain for the R36S clone (HiChip HC1600A, D-47): mipsel, MIPS32r2, o32 hard-float, glibc 2.19
# (the device has 2.20; older symbols load there), Linux 4.4 headers (the device runs 4.4), GCC 15 for C++20 and
# musttail (D-29). crosstool-NG builds it once into this image (~1 h); `./build.sh r36s` reuses the image.
FROM debian:bookworm
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential autoconf automake bison flex gawk gettext git help2man libncurses-dev libtool-bin \
      texinfo unzip wget xz-utils bzip2 patch file rsync python3 ca-certificates cmake ninja-build zip pkg-config \
    && rm -rf /var/lib/apt/lists/*
RUN wget -q https://github.com/crosstool-ng/crosstool-ng/releases/download/crosstool-ng-1.29.0/crosstool-ng-1.29.0.tar.xz \
    && tar xf crosstool-ng-1.29.0.tar.xz && cd crosstool-ng-1.29.0 && ./configure --prefix=/opt/ct-ng \
    && make -j"$(nproc)" && make install && cd / && rm -rf crosstool-ng-1.29.0*
# crosstool-NG refuses to build as root.
RUN useradd -m ct && mkdir -p /opt/x-tools && chown ct /opt/x-tools
USER ct
WORKDIR /home/ct
COPY --chown=ct crosstool.config defconfig
RUN /opt/ct-ng/bin/ct-ng defconfig && /opt/ct-ng/bin/ct-ng build.$(nproc) && rm -rf .build src
USER root
ENV PATH=/opt/x-tools/mipsel-c93-linux-gnu/bin:$PATH
