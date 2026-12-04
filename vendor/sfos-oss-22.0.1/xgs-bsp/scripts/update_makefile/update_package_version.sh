#!/bin/bash
# SPDX-License-Identifier: GPL-2.0

source scripts/common/getversion.sh

while [ "$#" -gt 0 ]; do
        case "$1" in
            --branch_name=*)
                branch_name="${1#*=}"
                ;;
            --makefile_path=*)
                makefile_path="${1#*=}"
                ;;
            --repository_name=*)
                repository_name="${1#*=}"
                ;;
            --artifacts_path=*)
                artifacts_path="${1#*=}"
                ;;
            --short_sha=*)
                short_sha="${1#*=}"
                ;;
            --service_name=*)
                service_name="${1#*=}"
                ;;
        esac
        shift
done

SEMVER=$(get_sem_version)
OSSVER=$(get_oss_version)

if [ -z "$SEMVER" ]
then
       echo "ERROR: SEMVER is NULL"
       exit 1
fi

if [ -z "$OSSVER" ]
then
       filename="$service_name"_"$SEMVER".tar.gz
else
       filename="$service_name"_"$OSSVER"_"$SEMVER".tar.gz
       sed -i "/PKG_OSSVER:=/c PKG_OSSVER:=$OSSVER"    ./$repository_name/$makefile_path
fi

md5=$(md5sum "$artifacts_path/$filename" | cut -d ' ' -f 1)
sed -i "/PKG_VERSION:=/c PKG_VERSION:=$SEMVER"		./$repository_name/$makefile_path
sed -i "/PKG_MD5SUM:=/c  PKG_MD5SUM:=$md5"		./$repository_name/$makefile_path
sed -i "/COMMIT_HASH:=/c COMMIT_HASH:=$short_sha" 	./$repository_name/$makefile_path
