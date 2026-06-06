#!/bin/bash

rm /pmem0/strings/string_arrays.pool
rm /pmem0/files/file_pop.pool
rm /pmem0/files/log_pop.pool

echo "Init filesystem (ZenFS)"
rm -r /zenfs_aux01
blkzone reset /dev/nvme0n1

../rocksdb/plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux01  --enable_gc=true --max_background_jobs=8 --force
echo "Complete!"
./ycsb -load -run -db rocksdb -P workloads/workloada -P rocksdb/rocksdb.properties -p rocksdb.max_background_jobs=4 -s
