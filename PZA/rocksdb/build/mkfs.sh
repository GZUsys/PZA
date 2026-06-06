# 判断文件是否存在并删除
if [ -f /pmem0/strings/string_arrays.pool ]; then
    rm /pmem0/strings/string_arrays.pool
fi
if [ -f /pmem0/files/file_pop.pool ]; then
    rm /pmem0/files/file_pop.pool
fi

rm /pmem0/files/log_pop.pool
# 判断目录是否存在并删除
if [ -d /zenfs_aux02 ]; then
    rm -r /zenfs_aux02
fi
blkzone reset /dev/nvme0n1

# 执行zenfs mkfs命令
/home/yc/DZR/rocksdb/plugin/zenfs/util/zenfs mkfs --zbd=/nvme0n1 --aux_path=/zenfs_aux02 --enable_gc=true --max_background_jobs=8 --force
