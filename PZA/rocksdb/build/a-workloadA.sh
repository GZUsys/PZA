#!/bin/bash
# for (( i=0; i<4; i++ ))
# do

# echo "=================================== Workload A iteration $i ============================="

rm /pmem0/strings/string_arrays.pool
rm /pmem0/files/file_pop.pool
rm /pmem0/files/log_pop.pool

rm -rf /zenfs_aux01
blkzone reset /dev/nvme0n1
# max_bk_jobs=$(( 4 + i * 2 ))
max_bk_jobs=12

# 重新格式化 ZenFS（建议每次测试前都重新 mkfs，保证干净）
../plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux01 --enable_gc=true --max_background_jobs=$max_bk_jobs --force
echo "Complete!"
# ZenFS 数据库路径（必须是 zenfs:// 开头）
DB_URI="zenfs://dev:nvme0n1"   

# 其他 YCSB B 参数
NUM_RECORDS=20000000       # 1000万条记录（YCSB常用规模）
NUM_OPS=312500            # 客户端数128线程，每条线程一百万，一共亿8千万条次操作
THREADS=128
STATS=1

echo "====================================== 开始 Load/run（fillrandom）=================================="
./db_bench \
  --fs_uri=zenfs://dev:nvme0n1 \
  --benchmarks=YCSBLOAD,YCSBA \
  --num_record=$NUM_RECORDS \
  --num_op=$NUM_OPS \
  --max_background_jobs=$max_bk_jobs \
  --use_direct_io_for_flush_and_compaction \
  --threads=$THREADS \
  --seed=123 2>&1 | grep -v "finished" | tee -a "workloadA_jobs.log"

# done


# echo "=== Load 完成，进入 Run 15 秒冷却（让后台 GC/Compaction 完成）==="
# sleep 10

# echo "=== 开始 Run 阶段（YCSB Workload B）==="
# ./db_bench \
#   --fs_uri=zenfs://dev:nvme0n1 \
#   --use_existing_db=true \
#   --benchmarks=YCSBB \
#   --num=$NUM_RECORDS \
#   --num_op=$NUM_OPS \
#   --threads=$THREADS \
#   --value_size=$VALUE_SIZE \
#   --max_background_jobs=$max_bk_jobs \
#  #   --stats_interval_seconds=5 \
# #   --report_bg_io_stats=true \
#   2>&1 | tee -a $LOG_FILE

# echo "=== 测试结束，结果已写入 $LOG_FILE ==="