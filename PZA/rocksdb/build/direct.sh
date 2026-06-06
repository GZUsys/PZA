#!/bin/bash

# LOOP_COUNT=5 

# for ((i=1; i<=LOOP_COUNT; i++)); do

echo "========== RocksDB with ZNS SSD =========="
echo ""

rm /pmem0/strings/string_arrays.pool
rm /pmem0/files/file_pop.pool
rm /pmem0/files/log_pop.pool

#重新编译rocksdb
echo "Building db_bench..."
cd ..

# 进入 zenfs 插件的 util 目录并编译
echo "Building zenfs plugin..."
cd plugin/zenfs/util
make

# 进入上一级目录并创建 zenfs 文件系统
echo "Creating zenfs file system..."
cd ../../..
cd build

echo "Init filesystem (ZenFS)"
rm -r /zenfs_aux01
blkzone reset /dev/nvme0n1

max_bk_jobs=8


../plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux01 --enable_gc=true --max_background_jobs=$max_bk_jobs --force

echo "Complete!"

cp ../db_bench .
sleep 1

echo "FillRand+Overwrite 420KV 400M"
#大概40GB的数据
# ./db_bench --fs_uri=zenfs://dev:nvme0n1 --benchmarks=fillseq--use_direct_io_for_flush_and_compaction \
# 				--key_size=20 --value_size=1024 --num=40000000 --max_background_jobs=$max_bk_jobs --seed=1 --histogram=1
# ./db_bench --fs_uri=zenfs://dev:nvme0n1 --benchmarks=fillrandom --use_direct_io_for_flush_and_compaction \
# 				--key_size=20 --value_size=1024 --num=50000000 --max_background_jobs=$max_bk_jobs --seed=123 --histogram=1
./db_bench --fs_uri=zenfs://dev:nvme0n1 --benchmarks=fillrandom,,stats  --use_direct_io_for_flush_and_compaction \
				--key_size=20 --value_size=1024 --num=5000000  --max_background_jobs=$max_bk_jobs --seed=1 --histogram=1
# echo "=============== 第 $i/$LOOP_COUNT 次测试执行完成 ==============="

# done