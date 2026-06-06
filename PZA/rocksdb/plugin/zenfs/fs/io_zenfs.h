// Copyright (c) Facebook, Inc. and its affiliates. All Rights Reserved.
// Copyright (c) 2019-present, Western Digital Corporation
//  This source code is licensed under both the GPLv2 (found in the
//  COPYING file in the root directory) and Apache 2.0 License
//  (found in the LICENSE.Apache file in the root directory).

#pragma once

#if !defined(ROCKSDB_LITE) && defined(OS_LINUX)

#include <errno.h>
#include <libpmemobj.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "rocksdb/file_system.h"
#include "rocksdb/io_status.h"
#include "zbd_zenfs.h"

#define MAX_NAME 256
#define MAX_FILE 9
namespace ROCKSDB_NAMESPACE {

// const char* buffer_file_path = "/pmem0/files/file_pop.pool";
class ZoneExtent {
 public:
  uint64_t start_;
  uint64_t length_;
  Zone* zone_;

  explicit ZoneExtent(uint64_t start, uint64_t length, Zone* zone);
  Status DecodeFrom(Slice* input);
  void EncodeTo(std::string* output);
  void EncodeJson(std::ostream& json_stream);
  void SetExtent(uint64_t start, uint64_t length, Zone* zone) {
    start_ = start;
    length_ = length;
    zone_ = zone;
  }
};

class ZonePmExtent {
 public:
  PMEMoid oid_;
  uint64_t length_;
  explicit ZonePmExtent(PMEMoid start, uint64_t length);
  void FreePm();
};

class ZoneFile;

struct FileEntry {
  char name[MAX_NAME];
  uint64_t file_size;
  ZoneFile* file;
  char file_data[];
};

struct FileRoot {
  PMEMoid files[MAX_FILE];  
};

class FilePop {
 public:
  PMEMobjpool* pop;
  PMEMobjpool* log_pop;
  FileRoot* root;
  std::atomic<int> level_cnt[3] = {0, 0, 0};
  bool file_exists(const char* path) {
    struct stat buffer;
    return (stat(path, &buffer) == 0);
  }
  static FilePop& getInstance() {
    static FilePop instance("/pmem0/files/file_pop.pool");
    return instance;
  };
  FilePop(const char* path);
  ~FilePop();
  bool add_log_file(const char* data, ZoneFile* file_, uint32_t left);
  bool add_file(const char* name, const char* data, ZoneFile* file_,
                uint32_t left);
  void AppendPM();
  void ThreadWorker(int start_idx, int end_idx);
};


class PMCacheRoot{
  public:
    PMEMoid short_files[63];  
    PMEMoid mid_files[31];  
    PMEMoid long_files[15];  
    std::atomic_bool short_[63];
    std::atomic_bool mid[31];
    std::atomic_bool long_[15];
    std::atomic<int> short_cnt;
    std::atomic<int> mid_cnt;
    std::atomic<int> long_cnt;
};



class PMPop {
 public:
  PMEMobjpool* short_pop;
  PMEMobjpool* mid_pop;
  PMEMobjpool* long_pop;
  FileRoot* root;
  bool file_exists(const char* path) {
    struct stat buffer;
    return (stat(path, &buffer) == 0);
  }
  static PMPop& getInstance() {
    static PMPop instance;
    return instance;
  };
 
  PMPop();
  ~PMPop(){
    if (short_pop) pmemobj_close(short_pop);
    if (mid_pop) pmemobj_close(mid_pop);
    if (long_pop) pmemobj_close(long_pop);
  };

  bool add_file(const char* name, const char* data, ZoneFile* file_,uint32_t left);
  void AppendPM();
  void ThreadWorker(int start_idx, int end_idx);
};


/* Interface for persisting metadata for files */
class MetadataWriter {
 public:
  virtual ~MetadataWriter();
  virtual IOStatus Persist(ZoneFile* zoneFile) = 0;
};

class ZoneFile {
 private:
  const uint64_t NO_EXTENT = 0xffffffffffffffff;

  ZonedBlockDevice* zbd_;

  std::vector<ZoneExtent*> extents_;
  std::vector<std::string> linkfiles_;

  Zone* active_zone_;
  uint64_t extent_start_ = NO_EXTENT;
  uint64_t extent_filepos_ = 0;

  Env::WriteLifeTimeHint lifetime_;
  IOType io_type_; /* Only used when writing */
  uint64_t file_size_;
  uint64_t file_id_;

  uint32_t nr_synced_extents_ = 0;
  bool open_for_wr_ = false;
  std::mutex open_for_wr_mtx_;

  time_t m_time_;
  bool is_sparse_ = false;
  bool is_deleted_ = false;

  MetadataWriter* metadata_writer_ = NULL;

  std::mutex writer_mtx_;
  std::atomic<int> readers_{0};

  Env* env_;
  std::atomic<int64_t> start_t_{0};
  std::atomic<int64_t> end_t_{0};

 public:
  std::vector<ZonePmExtent*> pm_extents_;
  uint64_t expected_filesize_ = 0;
  bool with_pm_buffer_ = false;
  uint64_t actual_size_;
  // int pm_index = -1;
  int pm_extent_index = -1;
  uint64_t pm_data_size_;
  PMEMoid oid_;
  static const int SPARSE_HEADER_SIZE = 8;
  bool is_sst_;
  explicit ZoneFile(ZonedBlockDevice* zbd, uint64_t file_id_,
                    MetadataWriter* metadata_writer);
  void SetFileSizeSub(uint64_t sz) { file_size_ -= sz; };
  virtual ~ZoneFile();

  void AcquireWRLock();
  bool TryAcquireWRLock();
  void ReleaseWRLock();

  uint64_t GetSSTBlockingTime();
  uint64_t GetIOTime();
  IOStatus CloseWR();
  bool IsOpenForWR();

  IOStatus PersistMetadata();
  uint64_t GetAllExtentSize() { return extents_.size(); };
  IOStatus Append(void* buffer, int data_size);
  IOStatus AppendWithoutPm(void* data, int data_size);
  IOStatus BufferedAppend(char* data, uint32_t size);
  IOStatus SparseAppendwithPm(char* data, uint32_t data_size);
  IOStatus SparseAppend(char* data, uint32_t size);
  IOStatus SetWriteLifeTimeHint(Env::WriteLifeTimeHint lifetime);
  void SetIOType(IOType io_type);
  std::string GetFilename();
  time_t GetFileModificationTime();
  void SetFileModificationTime(time_t mt);
  uint64_t GetFileSize();
  void SetFileSize(uint64_t sz);
  void ClearExtents();

  uint32_t GetBlockSize() { return zbd_->GetBlockSize(); }
  ZonedBlockDevice* GetZbd() { return zbd_; }
  std::vector<ZoneExtent*>& GetAllExtents() { return extents_; }
  std::vector<ZoneExtent*> GetExtents() { return extents_; }
  Env::WriteLifeTimeHint GetWriteLifeTimeHint() { return lifetime_; }

  IOStatus PositionedRead(uint64_t offset, size_t n, Slice* result,
                          char* scratch, bool direct);
 IOStatus ReadWALExtents(uint64_t offset, size_t n, char* ptr,
                                  size_t* bytes_read); 
  IOStatus ReadPmExtent(uint64_t offset, size_t n, char* ptr,
                        size_t* bytes_read);
  IOStatus ReadSSDExtent(int cur_extent, int extent_end, uint64_t offset,
                         size_t n, char* ptr, size_t* bytes_read, bool direct);

  void ReadPm(uint64_t offset, size_t n, char* scratch, size_t* bytes_read);
  ZoneExtent* GetExtent(uint64_t file_offset, uint64_t* dev_offset);
  void PushExtent();
  void PushPmExtent(int i);

  IOStatus AllocateNewZone();
  IOStatus AllocateNewZoneWithPm(bool* with_pm_buffer);

  void EncodeTo(std::string* output, uint32_t extent_start);
  void EncodeUpdateTo(std::string* output) {
    EncodeTo(output, nr_synced_extents_);
  };
  void EncodeSnapshotTo(std::string* output) { EncodeTo(output, 0); };
  void EncodeJson(std::ostream& json_stream);
  void MetadataSynced() { nr_synced_extents_ = extents_.size(); };
  void MetadataUnsynced() { nr_synced_extents_ = 0; };

  IOStatus MigrateData(uint64_t offset, uint32_t length, Zone* target_zone);

  Status DecodeFrom(Slice* input);
  Status MergeUpdate(std::shared_ptr<ZoneFile> update, bool replace);

  uint64_t GetID() { return file_id_; }

  bool IsSparse() { return is_sparse_; };

  void SetSparse(bool is_sparse) { is_sparse_ = is_sparse; };
  uint64_t HasActiveExtent() { return extent_start_ != NO_EXTENT; };
  uint64_t GetExtentStart() { return extent_start_; };

  IOStatus Recover();

  void ReplaceExtentList(std::vector<ZoneExtent*> new_list);
  void AddLinkName(const std::string& linkfile);
  IOStatus RemoveLinkName(const std::string& linkfile);
  IOStatus RenameLink(const std::string& src, const std::string& dest);
  uint32_t GetNrLinks() { return linkfiles_.size(); }
  const std::vector<std::string>& GetLinkFiles() const { return linkfiles_; }
  std::string GetFileName() { return linkfiles_[0]; };

 private:
  void ReleaseActiveZone();
  void SetActiveZone(Zone* zone);
  // 私有改公有
  // IOStatus CloseActiveZone();

 public:
  IOStatus CloseActiveZone();
  std::shared_ptr<ZenFSMetrics> GetZBDMetrics() { return zbd_->GetMetrics(); };
  IOType GetIOType() const { return io_type_; };
  bool IsDeleted() const { return is_deleted_; };
  void SetDeleted() { is_deleted_ = true; };
  IOStatus RecoverSparseExtents(uint64_t start, uint64_t end, Zone* zone);

 public:
  class ReadLock {
   public:
    ReadLock(ZoneFile* zfile) : zfile_(zfile) {
      zfile_->writer_mtx_.lock();
      zfile_->readers_++;
      zfile_->writer_mtx_.unlock();
    }
    ~ReadLock() { zfile_->readers_--; }

   private:
    ZoneFile* zfile_;
  };
  class WriteLock {
   public:
    WriteLock(ZoneFile* zfile) : zfile_(zfile) {
      zfile_->writer_mtx_.lock();
      while (zfile_->readers_ > 0) {
      }
    }
    ~WriteLock() { zfile_->writer_mtx_.unlock(); }

   private:
    ZoneFile* zfile_;
  };
};

class ZonedWritableFile : public FSWritableFile {
 public:
  explicit ZonedWritableFile(ZonedBlockDevice* zbd, bool buffered,
                             std::shared_ptr<ZoneFile> zoneFile, bool is_sst);
  virtual ~ZonedWritableFile();

  virtual IOStatus Append(const Slice& data, const IOOptions& options,
                          IODebugContext* dbg) override;
  virtual IOStatus Append(const Slice& data, const IOOptions& opts,
                          const DataVerificationInfo& /* verification_info */,
                          IODebugContext* dbg) override {
    return Append(data, opts, dbg);
  }
  virtual IOStatus PositionedAppend(const Slice& data, uint64_t offset,
                                    const IOOptions& options,
                                    IODebugContext* dbg) override;
  virtual IOStatus PositionedAppend(
      const Slice& data, uint64_t offset, const IOOptions& opts,
      const DataVerificationInfo& /* verification_info */,
      IODebugContext* dbg) override {
    return PositionedAppend(data, offset, opts, dbg);
  }
  virtual IOStatus Truncate(uint64_t size, const IOOptions& options,
                            IODebugContext* dbg) override;
  virtual IOStatus Close(const IOOptions& options,
                         IODebugContext* dbg) override;
  virtual IOStatus Flush(const IOOptions& options,
                         IODebugContext* dbg) override;
  virtual IOStatus Sync(const IOOptions& options, IODebugContext* dbg) override;
  virtual IOStatus RangeSync(uint64_t offset, uint64_t nbytes,
                             const IOOptions& options,
                             IODebugContext* dbg) override;
  virtual IOStatus Fsync(const IOOptions& options,
                         IODebugContext* dbg) override;

  bool use_direct_io() const override { return !buffered; }
  bool IsSyncThreadSafe() const override { return true; };
  size_t GetRequiredBufferAlignment() const override {
    return zoneFile_->GetBlockSize();
  }
  void SetWriteLifeTimeHint(Env::WriteLifeTimeHint hint) override;
  virtual Env::WriteLifeTimeHint GetWriteLifeTimeHint() override {
    return zoneFile_->GetWriteLifeTimeHint();
  }

 private:
  IOStatus BufferedWrite(const Slice& data);
  IOStatus FlushBuffer();
  IOStatus DataSync();
  IOStatus CloseInternal();

  bool is_sst_;
  bool buffered;
  char* sparse_buffer;
  char* buffer;
  size_t buffer_sz;
  uint32_t block_sz;
  uint32_t buffer_pos;
  uint64_t wp;
  int write_temp;
  bool open;
  ZonedBlockDevice* zbd_;

  std::shared_ptr<ZoneFile> zoneFile_;
  MetadataWriter* metadata_writer_;

  std::mutex buffer_mtx_;
};

class ZonedSequentialFile : public FSSequentialFile {
 private:
  std::shared_ptr<ZoneFile> zoneFile_;
  uint64_t rp;
  bool direct_;

 public:
  explicit ZonedSequentialFile(std::shared_ptr<ZoneFile> zoneFile,
                               const FileOptions& file_opts)
      : zoneFile_(zoneFile),
        rp(0),
        direct_(file_opts.use_direct_reads && !zoneFile->IsSparse()) {}

  IOStatus Read(size_t n, const IOOptions& options, Slice* result,
                char* scratch, IODebugContext* dbg) override;
  IOStatus PositionedRead(uint64_t offset, size_t n, const IOOptions& options,
                          Slice* result, char* scratch,
                          IODebugContext* dbg) override;
  IOStatus Skip(uint64_t n) override;

  bool use_direct_io() const override { return direct_; };

  size_t GetRequiredBufferAlignment() const override {
    return zoneFile_->GetBlockSize();
  }

  IOStatus InvalidateCache(size_t /*offset*/, size_t /*length*/) override {
    return IOStatus::OK();
  }
};

class ZonedRandomAccessFile : public FSRandomAccessFile {
 private:
  std::shared_ptr<ZoneFile> zoneFile_;
  bool direct_;

 public:
  explicit ZonedRandomAccessFile(std::shared_ptr<ZoneFile> zoneFile,
                                 const FileOptions& file_opts)
      : zoneFile_(zoneFile),
        direct_(file_opts.use_direct_reads && !zoneFile->IsSparse()) {}

  IOStatus Read(uint64_t offset, size_t n, const IOOptions& options,
                Slice* result, char* scratch,
                IODebugContext* dbg) const override;

  IOStatus Prefetch(uint64_t /*offset*/, size_t /*n*/,
                    const IOOptions& /*options*/,
                    IODebugContext* /*dbg*/) override {
    return IOStatus::OK();
  }

  bool use_direct_io() const override { return direct_; }

  size_t GetRequiredBufferAlignment() const override {
    return zoneFile_->GetBlockSize();
  }

  IOStatus InvalidateCache(size_t /*offset*/, size_t /*length*/) override {
    return IOStatus::OK();
  }
};

}  // namespace ROCKSDB_NAMESPACE

#endif  // !defined(ROCKSDB_LITE) && defined(OS_LINUX)
