# Use Ubuntu 18.04 (which has glibc 2.27) as a base image
FROM artifactory.dc.pa.sophos:6555/sfos-dev-docker/sfos-ubuntu-build:18.04-01

# Set environment variables to non-interactive
ENV DEBIAN_FRONTEND=noninteractive
ENV TERM=xterm
ENV TZ=Etc/UTC
ENV HOME=/workdir

RUN apt update && \
    apt install -y software-properties-common \
        build-essential \
        clang-10 \
        python3.8 \
	cmake \
        python3-pip  \
	bc \
	build-essential \
	bison \
	flex \
	automake \
	autoconf \
	pkg-config \
	autoconf-archive

# Set the working directory
WORKDIR $HOME
COPY . .

ENTRYPOINT ["./scripts/build/docker_helper.sh"]
