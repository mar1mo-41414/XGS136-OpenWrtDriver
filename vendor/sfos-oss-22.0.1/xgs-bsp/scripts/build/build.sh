#!/bin/bash
# SPDX-License-Identifier: GPL-2.0

set -Eeo
echo "Build Run on " `date`

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" >/dev/null 2>&1 && pwd)"
TOP_DIR="${SCRIPT_DIR}/../../"

MODNAME=xgs-bsp
IMAGE_NAME=$MODNAME-builder
CONTAINER_NAME=build-$IMAGE_NAME

docker rm -f ${CONTAINER_NAME} > /dev/null 2>&1 || true
docker rmi ${IMAGE_NAME} > /dev/null 2>&1 || true

docker build -t ${IMAGE_NAME} -f scripts/build/Dockerfile .

# Don't exit on error here until we properly cleanup the container and image
set +e
tty -s && interactive_flag="--tty --interactive" || interactive_flag=""
docker run $interactive_flag --name ${CONTAINER_NAME} ${IMAGE_NAME}:latest
rc=$?
if [ $rc -eq 0 ]; then
	docker cp ${CONTAINER_NAME}:/workdir/upload_to_artifact .
	rc=$?
fi

if [ $rc -ne 0 ]; then
	echo "ERROR: Failed to build within the container"
fi

docker rm -f ${CONTAINER_NAME}
docker rmi ${IMAGE_NAME}
exit $rc
