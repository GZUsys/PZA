// Copyright (c) Facebook, Inc. and its affiliates. All Rights Reserved.
// Copyright (c) 2019-present, Western Digital Corporation
//  This source code is licensed under both the GPLv2 (found in the
//  COPYING file in the root directory) and Apache 2.0 License
//  (found in the LICENSE.Apache file in the root directory).

#if !defined(ROCKSDB_LITE) && !defined(OS_WIN)

#include "io_zenfs.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <libpmemobj.h>
#include <libzbd/zbd.h>
#include <linux/blkzoned.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "rocksdb/env.h"
#include "util/coding.h"

namespace ROCKSDB_NAMESPACE {

ZonePmExtent::ZonePmExtent(PMEMoid start, uint64_t length)
    : oid_(start), length_(length) {}
void ZonePmExtent::FreePm() { pmemobj_free(&oid_); }

ZoneExtent::ZoneExtent(uint64_t start, uint64_t length, Zone* zone)
    : start_(start), length_(length), zone_(zone) {}

Status ZoneExtent::DecodeFrom(Slice* input) {
  if (input->size() != (sizeof(start_) + sizeof(length_)))
    return Status::Corruption("ZoneExtent", "Error: length missmatch");

  GetFixed64(input, &start_);
  GetFixed64(input, &length_);
  return Status::OK();
}

FilePop::FilePop(const char* path) {
  const char* log_pool = "/pmem0/files/log_pop.pool";
  // 普通文件池
  if (file_exists(path)) {
    if ((pop = pmemobj_open(path, "FilePop")) == nullptr) {
      throw std::runtime_error("Failed to open pm_pool");
    }
  } else {
    if ((pop = pmemobj_create(path, "FilePop", PMEMOBJ_MIN_POOL * 32, 0666)) ==
        nullptr) {
      throw std::runtime_error("Failed to create pm_pool");
    }
  }
  // wal文件池
  if (file_exists(log_pool)) {
    if ((log_pop = pmemobj_open(log_pool, "LogPop")) == nullptr) {
      throw std::runtime_error("Failed to open log_pop_pm_pool");
    }
  } else {
    if ((log_pop = pmemobj_create(log_pool, "LogPop", PMEMOBJ_MIN_POOL * 384,
                                  0666)) == nullptr) {
      throw std::runtime_error("Failed to create log_pop_pm_pool");
    }
  }
  root = (FileRoot*)pmemobj_direct(pmemobj_root(pop, sizeof(FileRoot)));
}

FilePop::~FilePop() {
  if (pop) pmemobj_close(pop);
  if (log_pop) pmemobj_close(log_pop);
}

bool FilePop::add_log_file(const char* data, ZoneFile* file_, uint32_t left) {
  size_t data_len = left;
  PMEMoid oid;
  if (pmemobj_alloc(log_pop, &oid, data_len, 0, nullptr, nullptr) != 0) {
    return false;
  }

  char* pmem_addr = static_cast<char*>(pmemobj_direct(oid));
  memcpy(pmem_addr, data, data_len);
  pmemobj_persist(log_pop, pmem_addr, data_len);  // 确保持久化

  // 将其记录到ZoneFile对象中
  file_->pm_extents_.push_back(new ZonePmExtent(oid, data_len));

  return true;
}

bool FilePop::add_file(const char* name, const char* data, ZoneFile* file_,
                       uint32_t left) {
  size_t data_len = left;  // 包含终止符
  size_t total_size = sizeof(FileEntry) + data_len;
  // int lifetime = file_->GetWriteLifeTimeHint() - 3;
  // 缓存满了将其刷入ssd

 
  // TODO
  //  if (level_cnt[lifetime] >= 3) {
  //    ThreadWorker(lifetime * 3, lifetime * 3 + 2);
  //    level_cnt[lifetime] = 0;
  //  }


  if (pmemobj_alloc(pop, &file_->oid_, total_size, 0, nullptr, nullptr) != 0) {
    return false;
  }
 
  FileEntry* entry = (FileEntry*)pmemobj_direct(file_->oid_);

 
  strncpy(entry->name, name, MAX_NAME - 1);
  entry->name[MAX_NAME - 1] = '\0';
  entry->file_size = data_len;
  entry->file = file_;
  pmemobj_memcpy_persist(pop, entry->file_data, data, data_len);

  
  file_->pm_extent_index = file_->GetAllExtents().size();
  pmemobj_persist(pop, &file_->oid_, sizeof(PMEMoid));
 
  // pmemobj_free(&file->oid_);
  return true;
}


void FilePop::AppendPM() {
  std::vector<std::thread> threads;
  for (int i = 0; i < 3; ++i) {
    threads.emplace_back(&FilePop::ThreadWorker, this, i * 3 - 1,
                         (i + 1) * 3 - 1);
  }
  for (auto& t : threads) {
    t.join();
  }
}

void FilePop::ThreadWorker(int start_idx, int end_idx) {
  for (int i = start_idx; i <= end_idx; i++) {
    if (!OID_IS_NULL(root->files[i])) {
      FileEntry* entry = (FileEntry*)pmemobj_direct(root->files[i]);
      entry->file->AppendWithoutPm(entry->file_data, entry->file_size);
      entry->file->SetFileSizeSub(entry->file_size);  
      entry->file->CloseActiveZone();
      entry->file->with_pm_buffer_ = false;  
      
      pmemobj_free(&root->files[i]); 
    }
  }
}


PMPop::PMPop(){
   const char* short_pool = "/pmem0/files/short.pool";
   const char* mid_pool = "/pmem0/files/mid.pool";
   const char* long_pool = "/pmem0/files/long.pool";
 
  if (file_exists(short_pool)) {
    if ((short_pop = pmemobj_open(short_pool, "FilePop")) == nullptr) {
      throw std::runtime_error("Failed to open pm_pool");
    }
  } else {
    
    if ((short_pop = pmemobj_create(short_pool, "FilePop", PMEMOBJ_MIN_POOL * 256, 0666)) ==
        nullptr) {
      throw std::runtime_error("Failed to create pm_pool");
    }
  }
 
  if (file_exists(mid_pool)) {
    if ((mid_pop = pmemobj_open(mid_pool, "MidPop")) == nullptr) {
      throw std::runtime_error("Failed to open mid_pop_pm_pool");
    }
  } else {
    if ((mid_pop = pmemobj_create(mid_pool, "MidPop", PMEMOBJ_MIN_POOL * 128,
                                  0666)) == nullptr) {
      throw std::runtime_error("Failed to create mid_pop_pm_pool");
    }
  }
  // long文件池
  if (file_exists(long_pool)) {
    if ((long_pop = pmemobj_open(long_pool, "LongPop")) == nullptr) {
      throw std::runtime_error("Failed to open long_pop_pm_pool");
    }
  } else {
    if ((long_pop = pmemobj_create(long_pool, "LongPop", PMEMOBJ_MIN_POOL * 64,
                                   0666)) == nullptr) {
      throw std::runtime_error("Failed to create long_pop_pm_pool");
    }
  }
}

void ZoneExtent::EncodeTo(std::string* output) {
  PutFixed64(output, start_);
  PutFixed64(output, length_);
}

void ZoneExtent::EncodeJson(std::ostream& json_stream) {
  json_stream << "{";
  json_stream << "\"start\":" << start_ << ",";
  json_stream << "\"length\":" << length_;
  json_stream << "}";
}

enum ZoneFileTag : uint32_t {
  kFileID = 1,
  kFileNameDeprecated = 2,
  kFileSize = 3,
  kWriteLifeTimeHint = 4,
  kExtent = 5,
  kModificationTime = 6,
  kActiveExtentStart = 7,
  kIsSparse = 8,
  kLinkedFilename = 9,
};

void ZoneFile::EncodeTo(std::string* output, uint32_t extent_start) {
  PutFixed32(output, kFileID);
  PutFixed64(output, file_id_);

  PutFixed32(output, kFileSize);
  PutFixed64(output, file_size_);

  PutFixed32(output, kWriteLifeTimeHint);
  PutFixed32(output, (uint32_t)lifetime_);

  for (uint32_t i = extent_start; i < extents_.size(); i++) {
    std::string extent_str;

    PutFixed32(output, kExtent);
    extents_[i]->EncodeTo(&extent_str);
    PutLengthPrefixedSlice(output, Slice(extent_str));
  }

  PutFixed32(output, kModificationTime);
  PutFixed64(output, (uint64_t)m_time_);

  /* We store the current extent start - if there is a crash
   * we know that this file wrote the data starting from
   * active extent start up to the zone write pointer.
   * We don't need to store the active zone as we can look it up
   * from extent_start_ */
  PutFixed32(output, kActiveExtentStart);
  PutFixed64(output, extent_start_);

  if (is_sparse_) {
    PutFixed32(output, kIsSparse);
  }

  for (uint32_t i = 0; i < linkfiles_.size(); i++) {
    PutFixed32(output, kLinkedFilename);
    PutLengthPrefixedSlice(output, Slice(linkfiles_[i]));
  }
}

void ZoneFile::EncodeJson(std::ostream& json_stream) {
  json_stream << "{";
  json_stream << "\"id\":" << file_id_ << ",";
  json_stream << "\"size\":" << file_size_ << ",";
  json_stream << "\"hint\":" << lifetime_ << ",";

  for (const auto& name : GetLinkFiles())
    json_stream << "\"filename\":\"" << name << "\",";

  json_stream << "\"extents\":[";

  /*for (const auto& name : GetLinkFiles())
    json_stream << "\"filename\":\"" << name << "\",";*/

  bool first_element = true;
  for (ZoneExtent* extent : extents_) {
    if (first_element) {
      first_element = false;
    } else {
      json_stream << ",";
    }
    extent->EncodeJson(json_stream);
  }
  json_stream << "]}";
}

Status ZoneFile::DecodeFrom(Slice* input) {
  uint32_t tag = 0;

  GetFixed32(input, &tag);
  if (tag != kFileID || !GetFixed64(input, &file_id_))
    return Status::Corruption("ZoneFile", "File ID missing");

  while (true) {
    Slice slice;
    ZoneExtent* extent;
    Status s;

    if (!GetFixed32(input, &tag)) break;

    switch (tag) {
      case kFileSize:
        if (!GetFixed64(input, &file_size_))
          return Status::Corruption("ZoneFile", "Missing file size");
        break;
      case kWriteLifeTimeHint:
        uint32_t lt;
        if (!GetFixed32(input, &lt))
          return Status::Corruption("ZoneFile", "Missing life time hint");
        lifetime_ = (Env::WriteLifeTimeHint)lt;
        break;
      case kExtent:
        extent = new ZoneExtent(0, 0, nullptr);
        GetLengthPrefixedSlice(input, &slice);
        s = extent->DecodeFrom(&slice);
        if (!s.ok()) {
          delete extent;
          return s;
        }
        extent->zone_ = zbd_->GetIOZone(extent->start_);
        if (!extent->zone_)
          return Status::Corruption("ZoneFile", "Invalid zone extent");
        extent->zone_->used_capacity_ += extent->length_;
        extents_.push_back(extent);
        break;
      case kModificationTime:
        uint64_t ct;
        if (!GetFixed64(input, &ct))
          return Status::Corruption("ZoneFile", "Missing creation time");
        m_time_ = (time_t)ct;
        break;
      case kActiveExtentStart:
        uint64_t es;
        if (!GetFixed64(input, &es))
          return Status::Corruption("ZoneFile", "Active extent start");
        extent_start_ = es;
        break;
      case kIsSparse:
        is_sparse_ = true;
        break;
      case kLinkedFilename:
        if (!GetLengthPrefixedSlice(input, &slice))
          return Status::Corruption("ZoneFile", "LinkFilename missing");

        if (slice.ToString().length() == 0)
          return Status::Corruption("ZoneFile", "Zero length Linkfilename");

        linkfiles_.push_back(slice.ToString());
        break;
      default:
        return Status::Corruption("ZoneFile", "Unexpected tag");
    }
  }

  MetadataSynced();
  return Status::OK();
}


Status ZoneFile::MergeUpdate(std::shared_ptr<ZoneFile> update, bool replace) {
  if (file_id_ != update->GetID())
    return Status::Corruption("ZoneFile update", "ID missmatch");

  SetFileSize(update->GetFileSize());
  SetWriteLifeTimeHint(update->GetWriteLifeTimeHint());
  SetFileModificationTime(update->GetFileModificationTime());

  if (replace) {
    std::cout << "清理旧extent" << std::endl;
    ClearExtents();
  }

  std::vector<ZoneExtent*> update_extents = update->GetExtents();
  for (long unsigned int i = 0; i < update_extents.size(); i++) {
    ZoneExtent* extent = update_extents[i];
    Zone* zone = extent->zone_;
    zone->used_capacity_ += extent->length_;
    extents_.push_back(new ZoneExtent(extent->start_, extent->length_, zone));
   
  }
  extent_start_ = update->GetExtentStart();
  is_sparse_ = update->IsSparse();
  MetadataSynced();

  linkfiles_.clear();
  for (const auto& name : update->GetLinkFiles()) linkfiles_.push_back(name);

  return Status::OK();
}

ZoneFile::ZoneFile(ZonedBlockDevice* zbd, uint64_t file_id,
                   MetadataWriter* metadata_writer)
    : zbd_(zbd),
      active_zone_(NULL),
      extent_start_(NO_EXTENT),
      extent_filepos_(0),
      lifetime_(Env::WLTH_NOT_SET),
      io_type_(IOType::kUnknown),
      file_size_(0),
      file_id_(file_id),
      nr_synced_extents_(0),
      m_time_(0),
      metadata_writer_(metadata_writer) {
  env_ = Env::Default();
}

std::string ZoneFile::GetFilename() { return linkfiles_[0]; }
time_t ZoneFile::GetFileModificationTime() { return m_time_; }

uint64_t ZoneFile::GetFileSize() { return file_size_; }
void ZoneFile::SetFileSize(uint64_t sz) { file_size_ = sz; }
void ZoneFile::SetFileModificationTime(time_t mt) { m_time_ = mt; }
void ZoneFile::SetIOType(IOType io_type) { io_type_ = io_type; }

ZoneFile::~ZoneFile() { ClearExtents(); }

void ZoneFile::ClearExtents() {
  for (auto e = std::begin(extents_); e != std::end(extents_); ++e) {
    Zone* zone = (*e)->zone_;

    assert(zone && zone->used_capacity_ >= (*e)->length_);
    zone->used_capacity_ -= (*e)->length_;
    zone->invaild_data_ += (*e)->length_;
    delete *e;
  }
  extents_.clear();
}

IOStatus ZoneFile::CloseActiveZone() {
  IOStatus s = IOStatus::OK();

  if (active_zone_) {
    bool full = active_zone_->IsFull();
    s = active_zone_->Close();
    ReleaseActiveZone();
    if (!s.ok()) {
      return s;
    }
    zbd_->PutOpenIOZoneToken();
    if (full) {
      zbd_->PutActiveIOZoneToken();
    }
  }

  end_t_ = env_->NowMicros();
  zbd_->UnLockLevelMutex(lifetime_);

  return s;
}

void ZoneFile::AcquireWRLock() {
  open_for_wr_mtx_.lock();
  open_for_wr_ = true;
}

bool ZoneFile::TryAcquireWRLock() {
  if (!open_for_wr_mtx_.try_lock()) return false;
  open_for_wr_ = true;
  return true;
}

void ZoneFile::ReleaseWRLock() {
  assert(open_for_wr_);
  open_for_wr_ = false;
  open_for_wr_mtx_.unlock();
}

bool ZoneFile::IsOpenForWR() { return open_for_wr_; }

IOStatus ZoneFile::CloseWR() {
  IOStatus s;
  /* Mark up the file as being closed */
  extent_start_ = NO_EXTENT;
  s = PersistMetadata();
  if (!s.ok()) return s;
  ReleaseWRLock();
  return CloseActiveZone();
}

IOStatus ZoneFile::PersistMetadata() {
  assert(metadata_writer_ != NULL);
  return metadata_writer_->Persist(this);
}

ZoneExtent* ZoneFile::GetExtent(uint64_t file_offset, uint64_t* dev_offset) {
  for (unsigned int i = 0; i < extents_.size(); i++) {
    if (file_offset < extents_[i]->length_) {
      *dev_offset = extents_[i]->start_ + file_offset;
      return extents_[i];
    } else {
      file_offset -= extents_[i]->length_;
    }
  }
  return NULL;
}


IOStatus ZoneFile::ReadSSDExtent(int start_extent, int end_extent,
                                 uint64_t offset, size_t n, char* ptr,
                                 size_t* bytes_read, bool direct) {
  *bytes_read = 0;  
  for (int i = start_extent; i < end_extent && *bytes_read < n; i++) {
    ZoneExtent* extent = extents_[i];
    uint64_t extent_start = extent->start_;
    uint64_t extent_end = extent_start + extent->length_;

    
    uint64_t read_offset = extent_start + offset;
    if (read_offset >= extent_end) {
      offset -= extent->length_;  
      continue;
    }

    
    size_t to_read = std::min(n - *bytes_read,
                              static_cast<size_t>(extent_end - read_offset));

    
    bool aligned = (to_read % zbd_->GetBlockSize() == 0);
    size_t padding = 0;
    if (direct && !aligned) {
      padding = zbd_->GetBlockSize() - (to_read % zbd_->GetBlockSize());
      to_read += padding;
      aligned = true;
    }

   
    ssize_t r =
        zbd_->Read(ptr + *bytes_read, read_offset, to_read, direct && aligned);
    if (r <= 0) break;

    
    size_t actual_read = r;
    if (padding > 0) {
      if (actual_read > to_read - padding) {
        actual_read -= padding;
      } else {
        actual_read = 0;  
      }
    }

    *bytes_read += actual_read;
    offset = 0;  


  }
  return IOStatus::OK();
}



IOStatus ZoneFile::ReadPmExtent(uint64_t offset, size_t n, char* ptr,
                                size_t* bytes_read) {
  *bytes_read = 0;  
  // PMEMoid oid = FilePop::getInstance().root->files[pm_index];
  if (OID_IS_NULL(oid_)) {
    return IOStatus::IOError("PM not found");
  }

  FileEntry* entry = (FileEntry*)pmemobj_direct(oid_);

  
  if (offset >= entry->file_size) {
    return IOStatus::OK();  
  }

  size_t to_read = std::min(n, static_cast<size_t>(entry->file_size - offset));
  memcpy(ptr, entry->file_data + offset, to_read);
  *bytes_read = to_read;
  
  return IOStatus::OK();
}

IOStatus ZoneFile::ReadWALExtents(uint64_t offset, size_t n, char* ptr,
                                  size_t* bytes_read) {
 
  if (bytes_read == nullptr) {
    return IOStatus::InvalidArgument("bytes_read cannot be nullptr");
  }
  if (ptr == nullptr && n > 0) {  
    return IOStatus::InvalidArgument("ptr cannot be nullptr when n > 0");
  }
  if (n == 0) {
    *bytes_read = 0;
    return IOStatus::OK();
  }

  *bytes_read = 0;
  uint64_t global_offset = offset;
  uint64_t total_pm_data_size =
      0;  
  uint64_t accumulated_offset =
      0;  

  
  for (const auto& extent : pm_extents_) {
    if (extent == nullptr) {
      return IOStatus::Corruption("pm_extents_ contains nullptr extent");
    }
    if (extent->length_ == 0) {
      return IOStatus::Corruption("pm_extents_ has extent with zero length");
    }
    total_pm_data_size += extent->length_;
  }

  
  if (offset >= total_pm_data_size) {
    *bytes_read = 0;
    return IOStatus::Corruption("Read offset exceeds total PM data size");
  }

 
  for (const auto& extent : pm_extents_) {
    if (*bytes_read >= n) {
      break;  
    }

    const uint64_t extent_start = accumulated_offset;
    const uint64_t extent_end = accumulated_offset + extent->length_;
    accumulated_offset = extent_end;  

    
    if (global_offset >= extent_end) {
      continue;
    }

   
    const uint64_t local_offset = global_offset - extent_start;
    const size_t available_in_extent =
        static_cast<size_t>(extent->length_ - local_offset);
    const size_t to_read = std::min(n - *bytes_read, available_in_extent);

    
    char* pmem_src = static_cast<char*>(pmemobj_direct(extent->oid_));
    if (!pmem_src) {
      return IOStatus::IOError("Failed to map PMEM extent oid");
    }

    
    memcpy(ptr + *bytes_read, pmem_src + local_offset, to_read);

   
    *bytes_read += to_read;
    global_offset += to_read;
  }


  return IOStatus::OK();
}

IOStatus ZoneFile::PositionedRead(uint64_t offset, size_t n, Slice* result,
                                  char* scratch, bool direct) {
  ZenFSMetricsLatencyGuard guard(zbd_->GetMetrics(), ZENFS_READ_LATENCY,
                                 Env::Default());
  zbd_->GetMetrics()->ReportQPS(ZENFS_READ_QPS, 1);

  ReadLock lck(this);

  char* ptr;
  uint64_t r_off;
  size_t r_sz;
  ssize_t r = 0;
  size_t read = 0;
  int cur_extent = 0;
  ZoneExtent* extent = nullptr;
  uint64_t extent_end;
  IOStatus s;
  int segment = 0;  
  uint64_t file_offset = offset;
  
  if (offset >= file_size_) {
    *result = Slice(scratch, 0);
    return IOStatus::OK();
  }

  r_off = 0;
  
  if (is_sparse_) {
    size_t pm_read = 0;
    ReadWALExtents(offset, n, scratch, &pm_read);
    *result = Slice(scratch, pm_read);
    return IOStatus::OK();
  }
  
  if (!with_pm_buffer_) {
   
    extent = GetExtent(offset, &r_off);
    extent_end = extent->start_ + extent->length_;
    if ((offset + n) > file_size_)
      r_sz = file_size_ - offset;
    else
      r_sz = n;

    ptr = scratch;
    while (read != r_sz) {
      size_t pread_sz = r_sz - read;
      if ((pread_sz + r_off) > extent_end) pread_sz = extent_end - r_off;
      /* We may get some unaligned direct reads due to non-aligned extent
       * lengths, so increase read request size to be aligned to next blocksize
       * boundary.
       */
      bool aligned = (pread_sz % zbd_->GetBlockSize() == 0);
      size_t bytes_to_align = 0;
      if (direct && !aligned) {
        bytes_to_align =
            zbd_->GetBlockSize() - (pread_sz % zbd_->GetBlockSize());
        pread_sz += bytes_to_align;
        aligned = true;
      }
      r = zbd_->Read(ptr, r_off, pread_sz, direct && aligned);
      if (r <= 0) break;
      /* Verify and update the the bytes read count (if read size was
       * incremented, for alignment purposes).
       */
      if ((size_t)r <= pread_sz - bytes_to_align)
        pread_sz = (size_t)r;
      else
        pread_sz -= bytes_to_align;
      ptr += pread_sz;
      read += pread_sz;
      r_off += pread_sz;

      if (read != r_sz && r_off == extent_end) {
        extent = GetExtent(offset + read, &r_off);
        if (!extent) {
          /* read beyond end of (synced) file data */
          size_t remaining = r_sz - read;
          size_t pm_read = 0;
          ReadPm(offset + read, remaining, ptr, &pm_read);
          read += pm_read;
          break;
        }
        r_off = extent->start_;
        extent_end = extent->start_ + extent->length_;
      }
    }
    if (r < 0) {
      s = IOStatus::IOError("pread error\n");
      read = 0;
    }
    *result = Slice((char*)scratch, read);
    return s;
  } else {
   
    for (int i = 0; i < pm_extent_index; i++) {
      if (file_offset < extents_[i]->length_) {
        //  r_off = extents_[i]->start_ + file_offset;
        cur_extent = i;
        extent = extents_[i];
        segment = 1;
        break;
      } else {
        file_offset -= extents_[i]->length_;
      }
    }
    
    if (!extent) {
      
      if (file_offset < pm_data_size_) {
        segment = 2;
      } else {
        file_offset -= pm_data_size_;  
        for (unsigned int i = pm_extent_index; i < extents_.size(); i++) {
          if (file_offset < extents_[i]->length_) {
            //   r_off = extents_[i]->start_ + file_offset;
            extent = extents_[i];
            cur_extent = i;
            segment = 3;  
            break;
          } else {
            file_offset -= extents_[i]->length_;
          }
        }
      }
    }
  }
  
  if (!extent && segment != 2) {
    *result = Slice(scratch, 0);
    return s;
  }
  
  if ((offset + n) > file_size_)
    r_sz = file_size_ - offset;
  else
    r_sz = n;

  ptr = scratch;



  switch (segment) {
    case 1: {
      size_t part_read = 0;

      
      ReadSSDExtent(cur_extent, pm_extent_index, file_offset, r_sz, scratch,
                    &part_read, direct);
      read += part_read;

      
      if (read < r_sz) {
        size_t pm_read = 0;
        ReadPmExtent(0, r_sz - read, scratch + read, &pm_read);
        read += pm_read;
      }

      
      if (read < r_sz) {
        size_t ssd_read = 0;
        ReadSSDExtent(pm_extent_index, extents_.size(), 0, r_sz - read,
                      scratch + read, &ssd_read, direct);
        read += ssd_read;
      }
      break;
    }
    case 2: {
      

      ReadPmExtent(file_offset, r_sz, scratch, &read);

      
      if (read < r_sz) {
        size_t ssd_read = 0;
        ReadSSDExtent(pm_extent_index, extents_.size(), 0, r_sz - read,
                      scratch + read, &ssd_read, direct);
        read += ssd_read;
      }
      break;
    }
    case 3: {
     
      // uint64_t post_pm_offset = offset - GetPrePMExtentsSize() -
      // pm_data_size_;
      ReadSSDExtent(cur_extent, extents_.size(), file_offset, r_sz, scratch,
                    &read, direct);
      break;
    }
  }

  *result = Slice((char*)scratch, read);
  return IOStatus::OK();
}

void ZoneFile::ReadPm(uint64_t offset, size_t n, char* scratch,
                      size_t* bytes_read) {
  
  if (OID_IS_NULL(oid_)) {
    std::cout << "File not found in PM" << std::endl;
  }
  FileEntry* entry = (FileEntry*)pmemobj_direct(oid_);
  
  if (offset >= entry->file_size) {
  
  }
  
 
  size_t bytes_to_read =
      std::min(n, static_cast<size_t>(entry->file_size - offset));

  memcpy(scratch, entry->file_data + offset, bytes_to_read);
  *bytes_read = bytes_to_read;
  
}

void ZoneFile::PushExtent() {
  uint64_t length;

  assert(file_size_ >= extent_filepos_);

  if (!active_zone_) return;

  length = file_size_ - extent_filepos_;
  if (length == 0) return;

  assert(length <= (active_zone_->wp_ - extent_start_));
  extents_.push_back(new ZoneExtent(extent_start_, length, active_zone_));
 
  active_zone_->used_capacity_ += length;
  extent_start_ = active_zone_->wp_;
  extent_filepos_ = file_size_;
}


void ZoneFile::PushPmExtent(int i) {
  uint64_t length;
  assert(file_size_ >= extent_filepos_);
  if (!active_zone_) return;
  length = file_size_ - extent_filepos_;
  if (length == 0) return;

  assert(length <= (active_zone_->wp_ - extent_start_));
  
  extents_.insert(extents_.begin() + i,
                  new ZoneExtent(extent_start_, length, active_zone_));
  active_zone_->used_capacity_ += length;
  extent_start_ = active_zone_->wp_;
  extent_filepos_ = file_size_;
}

IOStatus ZoneFile::AllocateNewZone() {
  Zone* zone;

  start_t_ = env_->NowMicros();
  zbd_->LockLevelMutex(lifetime_);
  zbd_->called_AllocateNewZone++;
  IOStatus s;
  s = zbd_->AllocateIOZone(lifetime_, io_type_, &zone);

  if (!s.ok()) return s;
  if (!zone) {
    return IOStatus::NoSpace("Zone allocation failure\n");
  }

  SetActiveZone(zone);
  extent_start_ = active_zone_->wp_;
  extent_filepos_ = file_size_;

  /* Persist metadata so we can recover the active extent using
     the zone write pointer in case there is a crash before syncing */
  return PersistMetadata();
}

IOStatus ZoneFile::AllocateNewZoneWithPm(bool* with_pm_buffer) {
  Zone* zone;

  start_t_ = env_->NowMicros();
  zbd_->LockLevelMutex(lifetime_);
  zbd_->called_AllocateNewZone++;
  IOStatus s;
  s = zbd_->AllocateIOZoneWithPm(lifetime_, io_type_, &zone, with_pm_buffer);

  if (!s.ok()) return s;
  if (!zone) {
    return IOStatus::NoSpace("Zone allocation failure\n");
  }

  SetActiveZone(zone);
  extent_start_ = active_zone_->wp_;
  extent_filepos_ = file_size_;

  /* Persist metadata so we can recover the active extent using
     the zone write pointer in case there is a crash before syncing */
  return PersistMetadata();
}


/* Byte-aligned writes without a sparse header */
IOStatus ZoneFile::BufferedAppend(char* buffer, uint32_t data_size) {
  uint32_t left = data_size;
  uint32_t wr_size;
  uint32_t block_sz = GetBlockSize();
  IOStatus s;
  bool use_pm_buffer = false;  
  // zbd_->LockLevelMutex(lifetime_);

  if (active_zone_ == NULL) {
    s = AllocateNewZone();
    if (!s.ok()) return s;
  }

  while (left) {
    wr_size = left;
    if (wr_size > active_zone_->capacity_) wr_size = active_zone_->capacity_;

    /* Pad to the next block boundary if needed */
    uint32_t align = wr_size % block_sz;
    uint32_t pad_sz = 0;

    if (align) pad_sz = block_sz - align;

    /* the buffer size s aligned on block size, so this is ok*/
    if (pad_sz) memset(buffer + wr_size, 0x0, pad_sz);

    uint64_t extent_length = wr_size;

    s = active_zone_->Append(buffer, wr_size + pad_sz);

    if (!s.ok()) return s;

    extents_.push_back(
        new ZoneExtent(extent_start_, extent_length, active_zone_));

    extent_start_ = active_zone_->wp_;
    active_zone_->used_capacity_ += extent_length;
    file_size_ += extent_length;
    left -= extent_length;

    if (active_zone_->capacity_ == 0) {
      s = CloseActiveZone();
      if (!s.ok()) {
        return s;
      }
      if (left) {
        memmove((void*)(buffer), (void*)(buffer + wr_size), left);
      }
      
      if (with_pm_buffer_) {
        s = AllocateNewZone();  
      } else {
        s = AllocateNewZoneWithPm(&use_pm_buffer);  
      }

      
      if (use_pm_buffer && !with_pm_buffer_) {
        with_pm_buffer_ = true;
        
        FilePop::getInstance().add_file(linkfiles_[0].c_str(),
                                        buffer,  
                                        this, left);
        pm_data_size_ = left;       
        actual_size_ = file_size_;  
        file_size_ += left;         
        return IOStatus::OK();      
      }
      

      if (!s.ok()) return s;
    }
  }

  // zbd_->UnLockLevelMutex(lifetime_);

  return IOStatus::OK();
}

IOStatus ZoneFile::SparseAppendwithPm(char* sparse_buffer, uint32_t data_size) {
  if (data_size == 0) {
    return IOStatus::OK();  
  }

  uint32_t block_sz = GetBlockSize();
  uint32_t total_data_size = data_size;
  uint32_t pad_sz = 0;

  
  uint32_t align = total_data_size % block_sz;
  if (align != 0) {
    pad_sz = block_sz - align;
  }

  
  if (pad_sz > 0) {
    memset(sparse_buffer + ZoneFile::SPARSE_HEADER_SIZE + total_data_size, 0x0,
           pad_sz);
  }

  
  EncodeFixed64(sparse_buffer,
                total_data_size);  

  
  uint32_t pm_write_size =
      ZoneFile::SPARSE_HEADER_SIZE + total_data_size + pad_sz;
  FilePop& pm_instance = FilePop::getInstance();

  
  if (linkfiles_.empty()) {
    return IOStatus::IOError("No valid file path for PM storage");
  }

  
  pm_instance.add_log_file(sparse_buffer,  
                           this,
                           pm_write_size  
  );

  file_size_ += total_data_size;
  
  actual_size_ = file_size_;  

  
  return IOStatus::OK();
}

/* Byte-aligned, sparse writes with inline metadata
   the caller reserves 8 bytes of data for a size header */
// TODO
IOStatus ZoneFile::SparseAppend(char* sparse_buffer, uint32_t data_size) {
  uint32_t left = data_size;
  uint32_t wr_size;
  uint32_t block_sz = GetBlockSize();
  IOStatus s;
  bool use_pm_buffer = false;
  // zbd_->LockLevelMutex(lifetime_);

  if (active_zone_ == NULL) {
    s = AllocateNewZone();
    if (!s.ok()) return s;
  }

  while (left) {
    wr_size = left + ZoneFile::SPARSE_HEADER_SIZE;
    if (wr_size > active_zone_->capacity_) wr_size = active_zone_->capacity_;

    /* Pad to the next block boundary if needed */
    uint32_t align = wr_size % block_sz;
    uint32_t pad_sz = 0;

    if (align) pad_sz = block_sz - align;

    /* the sparse buffer has block_sz extra bytes tail allocated for padding, so
     * this is safe */
    if (pad_sz) memset(sparse_buffer + wr_size, 0x0, pad_sz);

    uint64_t extent_length = wr_size - ZoneFile::SPARSE_HEADER_SIZE;
    EncodeFixed64(sparse_buffer, extent_length);

    s = active_zone_->Append(sparse_buffer, wr_size + pad_sz);

    if (!s.ok()) {
      std::cout << "Append Status -> " << s.getState() << "\n";
      return s;
    }

    extents_.push_back(
        new ZoneExtent(extent_start_ + ZoneFile::SPARSE_HEADER_SIZE,
                       extent_length, active_zone_));

    extent_start_ = active_zone_->wp_;
    active_zone_->used_capacity_ += extent_length;
    file_size_ += extent_length;
    left -= extent_length;

    if (active_zone_->capacity_ == 0) {
      s = CloseActiveZone();
      if (!s.ok()) {
        return s;
      }
      // std::cout<<"spare append"<<std::endl;
      if (left) {
        memmove((void*)(sparse_buffer + ZoneFile::SPARSE_HEADER_SIZE),
                (void*)(sparse_buffer + wr_size), left);
      }
      
      if (with_pm_buffer_) {
        s = AllocateNewZone();  
      } else {
        s = AllocateNewZoneWithPm(&use_pm_buffer);  
      }

      
      if (use_pm_buffer && !with_pm_buffer_) {
        with_pm_buffer_ = true;
        
        FilePop::getInstance().add_file(
            linkfiles_[0].c_str(),
            sparse_buffer + ZoneFile::SPARSE_HEADER_SIZE,  
            this, left);
        pm_data_size_ = left;       
        actual_size_ = file_size_;  
        file_size_ += left;         
        return IOStatus::OK();      
      }

      
      if (!s.ok()) return s;
    }
  }

  // zbd_->UnLockLevelMutex(lifetime_);

  return IOStatus::OK();
}



/*
   Append version1.0
*/

IOStatus ZoneFile::Append(void* data, int data_size) {
  uint32_t left = data_size;
  uint32_t wr_size, offset = 0;
  IOStatus s = IOStatus::OK();
  bool use_pm_buffer = false;
  


    if (!active_zone_ ) { 
    s = AllocateNewZone();
    if (!s.ok()) return s;
  }

  while (left) {
    if (active_zone_->capacity_ == 0) {
      // 将zone同步extent
      PushExtent();

      s = CloseActiveZone();  // close twice?
      if (!s.ok()) {
        return s;
      }
     
      if (with_pm_buffer_) {
        s = AllocateNewZone();
      } else {
        s = AllocateNewZoneWithPm(&use_pm_buffer);
      }

     
      if (use_pm_buffer && !with_pm_buffer_) {
        
        with_pm_buffer_ = true;
        
        FilePop::getInstance().add_file(linkfiles_[0].c_str(),
                                        (char*)data + offset, this, left);
        pm_data_size_ = left;
        actual_size_ = file_size_;
        file_size_ += left;

        return IOStatus::OK();
      }

      // s = AllocateNewZone();
      if (!s.ok()) return s;
    }

    wr_size = left;
    if (wr_size > active_zone_->capacity_) wr_size = active_zone_->capacity_;

    s = active_zone_->Append((char*)data + offset, wr_size);

    if (!s.ok()) return s;

    file_size_ += wr_size;
    left -= wr_size;
    offset += wr_size;
  }

  // zbd_->UnLockLevelMutex(lifetime_);

  return IOStatus::OK();
}




IOStatus ZoneFile::AppendWithoutPm(void* data, int data_size) {
  uint32_t left = data_size;
  uint32_t wr_size, offset = 0;
  IOStatus s = IOStatus::OK();
  // zbd_->LockLevelMutex(lifetime_);
  if (!active_zone_) {
    s = AllocateNewZone();
    if (!s.ok()) return s;
  }
  int index = pm_extent_index;
  while (left) {
    if (active_zone_->capacity_ == 0) {
      PushPmExtent(index);
      index++;
      s = CloseActiveZone();  // close twice?
      if (!s.ok()) {
        return s;
      }
      s = AllocateNewZone();
      if (!s.ok()) return s;
    }
    wr_size = left;
    if (wr_size > active_zone_->capacity_) wr_size = active_zone_->capacity_;
    s = active_zone_->Append((char*)data + offset, wr_size);
    if (!s.ok()) return s;
    file_size_ += wr_size;
    left -= wr_size;
    offset += wr_size;
  }
  PushPmExtent(index);
  // zbd_->UnLockLevelMutex(lifetime_);

  return IOStatus::OK();
}

IOStatus ZoneFile::RecoverSparseExtents(uint64_t start, uint64_t end,
                                        Zone* zone) {
  /* Sparse writes, we need to recover each individual segment */
  IOStatus s;
  uint32_t block_sz = GetBlockSize();
  uint64_t next_extent_start = start;
  char* buffer;
  int recovered_segments = 0;
  int ret;

  ret = posix_memalign((void**)&buffer, sysconf(_SC_PAGESIZE), block_sz);
  if (ret) {
    return IOStatus::IOError("Out of memory while recovering");
  }

  while (next_extent_start < end) {
    uint64_t extent_length;

    ret = zbd_->Read(buffer, next_extent_start, block_sz, false);
    if (ret != (int)block_sz) {
      s = IOStatus::IOError("Unexpected read error while recovering");
      break;
    }

    extent_length = DecodeFixed64(buffer);
    if (extent_length == 0) {
      s = IOStatus::IOError("Unexexpeted extent length while recovering");
      break;
    }
    recovered_segments++;

    zone->used_capacity_ += extent_length;
    extents_.push_back(new ZoneExtent(next_extent_start + SPARSE_HEADER_SIZE,
                                      extent_length, zone));
  

    uint64_t extent_blocks = (extent_length + SPARSE_HEADER_SIZE) / block_sz;
    if ((extent_length + SPARSE_HEADER_SIZE) % block_sz) {
      extent_blocks++;
    }
    next_extent_start += extent_blocks * block_sz;
  }

  free(buffer);
  return s;
}

IOStatus ZoneFile::Recover() {
  /* If there is no active extent, the file was either closed gracefully
     or there were no writes prior to a crash. All good.*/
  if (!HasActiveExtent()) return IOStatus::OK();

  /* Figure out which zone we were writing to */
  Zone* zone = zbd_->GetIOZone(extent_start_);

  if (zone == nullptr) {
    return IOStatus::IOError(
        "Could not find zone for extent start while recovering");
  }

  if (zone->wp_ < extent_start_) {
    return IOStatus::IOError("Zone wp is smaller than active extent start");
  }

  /* How much data do we need to recover? */
  uint64_t to_recover = zone->wp_ - extent_start_;

  /* Do we actually have any data to recover? */
  if (to_recover == 0) {
    /* Mark up the file as having no missing extents */
    extent_start_ = NO_EXTENT;
    return IOStatus::OK();
  }

  /* Is the data sparse or was it writted direct? */
  if (is_sparse_) {
    IOStatus s = RecoverSparseExtents(extent_start_, zone->wp_, zone);
    if (!s.ok()) return s;
  } else {
    /* For non-sparse files, the data is contigous and we can recover directly
       any missing data using the WP */
    zone->used_capacity_ += to_recover;
    extents_.push_back(new ZoneExtent(extent_start_, to_recover, zone));
   
  }

  /* Mark up the file as having no missing extents */
  extent_start_ = NO_EXTENT;

  /* Recalculate file size */
  file_size_ = 0;
  for (uint32_t i = 0; i < extents_.size(); i++) {
    file_size_ += extents_[i]->length_;
  }

  return IOStatus::OK();
}

void ZoneFile::ReplaceExtentList(std::vector<ZoneExtent*> new_list) {
  assert(!IsOpenForWR() && new_list.size() > 0);
  assert(new_list.size() == extents_.size());

  WriteLock lck(this);
  extents_ = new_list;
}

void ZoneFile::AddLinkName(const std::string& linkf) {
  linkfiles_.push_back(linkf);
}

IOStatus ZoneFile::RenameLink(const std::string& src, const std::string& dest) {
  auto itr = std::find(linkfiles_.begin(), linkfiles_.end(), src);
  if (itr != linkfiles_.end()) {
    linkfiles_.erase(itr);
    linkfiles_.push_back(dest);
  } else {
    return IOStatus::IOError("RenameLink: Failed to find the linked file");
  }
  return IOStatus::OK();
}

IOStatus ZoneFile::RemoveLinkName(const std::string& linkf) {
  assert(GetNrLinks());
  auto itr = std::find(linkfiles_.begin(), linkfiles_.end(), linkf);
  if (itr != linkfiles_.end()) {
    linkfiles_.erase(itr);
  } else {
    return IOStatus::IOError("RemoveLinkInfo: Failed to find the link file");
  }
  return IOStatus::OK();
}

IOStatus ZoneFile::SetWriteLifeTimeHint(Env::WriteLifeTimeHint lifetime) {
  // std::cout<<"filename"<<linkfiles_[0]<< "SetWriteLifeTimeHint: " << lifetime
  // << std::endl;
  lifetime_ = lifetime;
  return IOStatus::OK();
}

void ZoneFile::ReleaseActiveZone() {
  assert(active_zone_ != nullptr);
  bool ok = active_zone_->Release();
  assert(ok);
  (void)ok;

  active_zone_ = nullptr;
}

void ZoneFile::SetActiveZone(Zone* zone) {
  assert(active_zone_ == nullptr);
  assert(zone->IsBusy());
  active_zone_ = zone;
}

ZonedWritableFile::ZonedWritableFile(ZonedBlockDevice* zbd, bool _buffered,
                                     std::shared_ptr<ZoneFile> zoneFile,
                                     bool is_sst) {
  assert(zoneFile->IsOpenForWR());
  wp = zoneFile->GetFileSize();

  zbd_ = zbd;
  is_sst_ = is_sst;
  buffered = _buffered;
  block_sz = zbd->GetBlockSize();
  zoneFile_ = zoneFile;
  buffer_pos = 0;
  sparse_buffer = nullptr;
  buffer = nullptr;

  if (buffered) {
    if (zoneFile->IsSparse()) {
      size_t sparse_buffer_sz;

      sparse_buffer_sz =
          1024 * 1024 + block_sz; /* one extra block size for padding */
      int ret = posix_memalign((void**)&sparse_buffer, sysconf(_SC_PAGESIZE),
                               sparse_buffer_sz);

      if (ret) sparse_buffer = nullptr;

      assert(sparse_buffer != nullptr);

      buffer_sz = sparse_buffer_sz - ZoneFile::SPARSE_HEADER_SIZE - block_sz;
      buffer = sparse_buffer + ZoneFile::SPARSE_HEADER_SIZE;
    } else {
      buffer_sz = 1024 * 1024;
      int ret =
          posix_memalign((void**)&buffer, sysconf(_SC_PAGESIZE), buffer_sz);

      if (ret) buffer = nullptr;
      assert(buffer != nullptr);
    }
  }

  open = true;
}

ZonedWritableFile::~ZonedWritableFile() {
  IOStatus s = CloseInternal();
  if (buffered) {
    if (sparse_buffer != nullptr) {
      free(sparse_buffer);
    } else {
      free(buffer);
    }
  }

  if (!s.ok()) {
    zoneFile_->GetZbd()->SetZoneDeferredStatus(s);
  }
}

MetadataWriter::~MetadataWriter() {}

IOStatus ZonedWritableFile::Truncate(uint64_t size,
                                     const IOOptions& /*options*/,
                                     IODebugContext* /*dbg*/) {
  zoneFile_->SetFileSize(size);
  return IOStatus::OK();
}

IOStatus ZonedWritableFile::DataSync() {
  if (buffered) {
    IOStatus s;
    buffer_mtx_.lock();
    /* Flushing the buffer will result in a new extent added to the list*/
    s = FlushBuffer();
    buffer_mtx_.unlock();
    if (!s.ok()) {
      return s;
    }

    /* We need to persist the new extent, if the file is not sparse,
     * as we can't use the active zone WP, which is block-aligned, to recover
     * the file size */
    if (!zoneFile_->IsSparse()) return zoneFile_->PersistMetadata();
  } else {
    /* For direct writes, there is no buffer to flush, we just need to push
       an extent for the latest written data */
    
    zoneFile_->PushExtent();
  }

  return IOStatus::OK();
}

IOStatus ZonedWritableFile::Fsync(const IOOptions& /*options*/,
                                  IODebugContext* /*dbg*/) {
  IOStatus s;
  ZenFSMetricsLatencyGuard guard(zoneFile_->GetZBDMetrics(),
                                 zoneFile_->GetIOType() == IOType::kWAL
                                     ? ZENFS_WAL_SYNC_LATENCY
                                     : ZENFS_NON_WAL_SYNC_LATENCY,
                                 Env::Default());
  zoneFile_->GetZBDMetrics()->ReportQPS(ZENFS_SYNC_QPS, 1);

  s = DataSync();
  if (!s.ok()) return s;

  /* As we've already synced the metadata in DataSync, no need to do it again */
  if (buffered && !zoneFile_->IsSparse()) return IOStatus::OK();

  return zoneFile_->PersistMetadata();
}

IOStatus ZonedWritableFile::Sync(const IOOptions& /*options*/,
                                 IODebugContext* /*dbg*/) {
  return DataSync();
}

IOStatus ZonedWritableFile::Flush(const IOOptions& /*options*/,
                                  IODebugContext* /*dbg*/) {
  return IOStatus::OK();
}

IOStatus ZonedWritableFile::RangeSync(uint64_t offset, uint64_t nbytes,
                                      const IOOptions& /*options*/,
                                      IODebugContext* /*dbg*/) {
  if (wp < offset + nbytes) return DataSync();

  return IOStatus::OK();
}

IOStatus ZonedWritableFile::Close(const IOOptions& /*options*/,
                                  IODebugContext* /*dbg*/) {
  return CloseInternal();
}

IOStatus ZonedWritableFile::CloseInternal() {
  if (!open) {
    return IOStatus::OK();
  }

  IOStatus s = DataSync();
  if (!s.ok()) return s;

  s = zoneFile_->CloseWR();
  if (!s.ok()) return s;

  open = false;
  return s;
}

IOStatus ZonedWritableFile::FlushBuffer() {
  IOStatus s;

  if (buffer_pos == 0) return IOStatus::OK();

  if (zoneFile_->IsSparse()) {
    
    s = zoneFile_->SparseAppendwithPm(sparse_buffer, buffer_pos);
    

  } else {
    
    s = zoneFile_->BufferedAppend(buffer, buffer_pos);
  }

  if (!s.ok()) {
    return s;
  }

  wp += buffer_pos;
  buffer_pos = 0;

  return IOStatus::OK();
}

IOStatus ZonedWritableFile::BufferedWrite(const Slice& slice) {
  uint32_t data_left = slice.size();
  char* data = (char*)slice.data();
  IOStatus s;

  while (data_left) {
    uint32_t buffer_left = buffer_sz - buffer_pos;
    uint32_t to_buffer;

    if (!buffer_left) {
      s = FlushBuffer();
      if (!s.ok()) return s;
      buffer_left = buffer_sz;
    }

    to_buffer = data_left;
    if (to_buffer > buffer_left) {
      to_buffer = buffer_left;
    }

    memcpy(buffer + buffer_pos, data, to_buffer);
    buffer_pos += to_buffer;
    data_left -= to_buffer;
    data += to_buffer;
  }

  return IOStatus::OK();
}

IOStatus ZonedWritableFile::Append(const Slice& data,
                                   const IOOptions& /*options*/,
                                   IODebugContext* /*dbg*/) {
  IOStatus s;
  ZenFSMetricsLatencyGuard guard(zoneFile_->GetZBDMetrics(),
                                 zoneFile_->GetIOType() == IOType::kWAL
                                     ? ZENFS_WAL_WRITE_LATENCY
                                     : ZENFS_NON_WAL_WRITE_LATENCY,
                                 Env::Default());
  zoneFile_->GetZBDMetrics()->ReportQPS(ZENFS_WRITE_QPS, 1);
  zoneFile_->GetZBDMetrics()->ReportThroughput(ZENFS_WRITE_THROUGHPUT,
                                               data.size());

  if (buffered) {
    buffer_mtx_.lock();
    s = BufferedWrite(data);
    buffer_mtx_.unlock();
  } else {
    s = zoneFile_->Append((void*)data.data(), data.size());
    if (s.ok()) wp += data.size();
  }

  return s;
}

IOStatus ZonedWritableFile::PositionedAppend(const Slice& data, uint64_t offset,
                                             const IOOptions& /*options*/,
                                             IODebugContext* /*dbg*/) {
  IOStatus s;
  ZenFSMetricsLatencyGuard guard(zoneFile_->GetZBDMetrics(),
                                 zoneFile_->GetIOType() == IOType::kWAL
                                     ? ZENFS_WAL_WRITE_LATENCY
                                     : ZENFS_NON_WAL_WRITE_LATENCY,
                                 Env::Default());
  zoneFile_->GetZBDMetrics()->ReportQPS(ZENFS_WRITE_QPS, 1);
  zoneFile_->GetZBDMetrics()->ReportThroughput(ZENFS_WRITE_THROUGHPUT,
                                               data.size());

  if (offset != wp) {
    assert(false);
    return IOStatus::IOError("positioned append not at write pointer");
  }

  if (buffered) {
    buffer_mtx_.lock();
    s = BufferedWrite(data);
    buffer_mtx_.unlock();
  } else {
    s = zoneFile_->Append((void*)data.data(), data.size());
    if (s.ok()) wp += data.size();
  }

  return s;
}

void ZonedWritableFile::SetWriteLifeTimeHint(Env::WriteLifeTimeHint hint) {
  zoneFile_->SetWriteLifeTimeHint(hint);
}

IOStatus ZonedSequentialFile::Read(size_t n, const IOOptions& /*options*/,
                                   Slice* result, char* scratch,
                                   IODebugContext* /*dbg*/) {
  IOStatus s;

  s = zoneFile_->PositionedRead(rp, n, result, scratch, direct_);
  if (s.ok()) rp += result->size();

  return s;
}

IOStatus ZonedSequentialFile::Skip(uint64_t n) {
  if (rp + n >= zoneFile_->GetFileSize())
    return IOStatus::InvalidArgument("Skip beyond end of file");
  rp += n;
  return IOStatus::OK();
}

IOStatus ZonedSequentialFile::PositionedRead(uint64_t offset, size_t n,
                                             const IOOptions& /*options*/,
                                             Slice* result, char* scratch,
                                             IODebugContext* /*dbg*/) {
  return zoneFile_->PositionedRead(offset, n, result, scratch, direct_);
}

IOStatus ZonedRandomAccessFile::Read(uint64_t offset, size_t n,
                                     const IOOptions& /*options*/,
                                     Slice* result, char* scratch,
                                     IODebugContext* /*dbg*/) const {
  return zoneFile_->PositionedRead(offset, n, result, scratch, direct_);
}


IOStatus ZoneFile::MigrateData(uint64_t offset, uint32_t length,
                               Zone* target_zone) {
  uint32_t step = 128 << 10;
  uint32_t read_sz = step;
  int block_sz = zbd_->GetBlockSize();

  assert(offset % block_sz == 0);
  if (offset % block_sz != 0) {
    return IOStatus::IOError("MigrateData offset is not aligned!\n");
  }

  char* buf;
  int ret = posix_memalign((void**)&buf, block_sz, step);
  if (ret) {
    return IOStatus::IOError("failed allocating alignment write buffer\n");
  }

  int pad_sz = 0;
  while (length > 0) {
    read_sz = length > read_sz ? read_sz : length;
    pad_sz = read_sz % block_sz == 0 ? 0 : (block_sz - (read_sz % block_sz));

    int r = zbd_->Read(buf, offset, read_sz + pad_sz, true);
    if (r < 0) {
      free(buf);
      return IOStatus::IOError(strerror(errno));
    }
    target_zone->Append(buf, r);
    length -= read_sz;
    offset += r;
  }

  free(buf);

  return IOStatus::OK();
}

}  // namespace ROCKSDB_NAMESPACE

#endif  // !defined(ROCKSDB_LITE) && !defined(OS_WIN)
