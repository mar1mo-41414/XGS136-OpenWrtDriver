#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# this is sample script, refer more samples at build/ in sfos-kmod-samples repo

set -Eeo
echo "Build Run on " `date`

source scripts/common/getversion.sh

MODNAME=xgs-bsp

SEMVER=$(get_sem_version)
OSSVER=$(get_oss_version)

if [ -z "$SEMVER" ]
then
    echo "ERROR: SEMVER is NULL"
    exit 1
fi

if [ -z "$OSSVER" ]
then
    ARTIFACT_TAR_FILENAME="$MODNAME"_"$SEMVER".tar.gz
else
    ARTIFACT_TAR_FILENAME="$MODNAME"_"$OSSVER"_"$SEMVER".tar.gz
fi

function log_and_exec() {
	cmd=$*
	echo "${cmd}"
	eval "${cmd}"
}

TOP_DIR=$(git rev-parse --show-toplevel)
ARTIFACT_UPLOAD_FOLDER=${TOP_DIR}/upload_to_artifact
WORK_DIR=${TOP_DIR}/workdir

# Clean any pre-existing workdir directory
rm -rf $WORK_DIR && mkdir -p $WORK_DIR

# Compile and copy tool to WORKDIR
echo -e "\033[4m\nCompiling ${MODNAME}\033[m ..."
log_and_exec "cd ${TOP_DIR}"
log_and_exec "./mk x86_64"
find . -not -path "./workdir/*" \( -name "*.h" \) -exec cp --parents {} $WORK_DIR/ \;
log_and_exec "cp -ap ${TOP_DIR}/install $WORK_DIR/"
ls $WORK_DIR

# Generate .tar.gz of the workdir
echo -e "\033[4m\nGenerating $ARTIFACT_TAR_FILENAME\n\033[m"
log_and_exec "tar -czvf $ARTIFACT_TAR_FILENAME -C $WORK_DIR ."
ls -l $ARTIFACT_TAR_FILENAME

# publish .tar.gz to ARTIFACT_UPLOAD_FOLDER
log_and_exec "rm -rf ${ARTIFACT_UPLOAD_FOLDER} && mkdir -p ${ARTIFACT_UPLOAD_FOLDER}"
log_and_exec "mv $ARTIFACT_TAR_FILENAME ${ARTIFACT_UPLOAD_FOLDER}/"

