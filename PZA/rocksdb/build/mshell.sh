#!/bin/bash

echo "========== RocksDB with ZNS SSD =========="
echo ""

rm /pmem0/strings/string_arrays.pool
rm /pmem0/files/file_pop.pool
rm /pmem0/files/log_pop.pool

#重新编译rocksdb
echo "Building db_bench..."
cd ..
DEBUG_LEVEL=0 ROCKSDB_PLUGINS=zenfs make -j32 db_bench install
if [ $? -ne 0 ]; then
    echo "Error: Failed to build db_bench."
    exit 1
fi

# 进入 zenfs 插件的 util 目录并编译
echo "Building zenfs plugin..."
cd plugin/zenfs/util
make
if [ $? -ne 0 ]; then
    echo "Error: Failed to build zenfs plugin."
    exit 1
fi

# 进入上一级目录并创建 zenfs 文件系统
echo "Creating zenfs file system..."
cd ../../..
cd build


if [ ! $1 ] 
then
	echo "$0 workload_type (1: random, 2:sequential, 3:zippyDB)"
	exit 1 
fi

if [ $1 -ne 6 ]
then

echo ""
echo "Init filesystem (ZenFS)"
rm -r /zenfs_aux01
blkzone reset /dev/nvme0n1

max_bk_jobs=$2
num=43886080

../plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux01 --enable_gc=true --max_background_jobs=$max_bk_jobs --force

echo "Complete!"
fi
cp ../db_bench .
sleep 1

echo "FillRand+Overwrite 420KV 300M"

./db_bench --fs_uri=zenfs://dev:nvme0n1 --benchmarks=fillrandom,stats --use_direct_io_for_flush_and_compaction \
				--key_size=20 --value_size=1024 --num=5000000 --max_background_jobs=$max_bk_jobs --seed=123 --histogram=1
