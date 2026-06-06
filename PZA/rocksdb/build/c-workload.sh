#!/bin/bash

rm /pmem0/strings/string_arrays.pool
rm /pmem0/files/file_pop.pool
rm /pmem0/files/log_pop.pool

echo "=== 初始化 ZenFS ==="
rm -rf /zenfs_aux01
blkzone reset /dev/nvme0n1
max_bk_jobs=12
# 重新格式化 ZenFS（建议每次测试前都重新 mkfs，保证干净）
../plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux01 --enable_gc=true --max_background_jobs=$max_bk_jobs --force
echo "Complete!"
# ZenFS 数据库路径（必须是 zenfs:// 开头）
DB_URI="zenfs://dev:nvme0n1"   

# 其他 YCSB A 参数
NUM_RECORDS=20000000       # 1000万条记录（YCSB常用规模）
NUM_OPS=200000              # 客户端数128线程，每条线程一百万，一共亿8千万条次操作
THREADS=128
VALUE_SIZE=1024
STATS=1


echo "=== 开始 Load /Run阶段（fillrandom）==="
./db_bench \
  --fs_uri=zenfs://dev:nvme0n1 \
  --benchmarks=YCSBLOAD,YCSBC \
  --num_record=$NUM_RECORDS \
  --num_op=$NUM_OPS \
  --max_background_jobs=$max_bk_jobs \
  --use_direct_io_for_flush_and_compaction \
  --threads=$THREADS \
  --seed=123 \
  



echo "=== 测试结束 ==="