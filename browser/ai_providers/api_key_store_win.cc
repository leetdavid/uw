// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/ai_providers/api_key_store.h"

#include <windows.h>

#include <dpapi.h>

#include <map>
#include <optional>
#include <string>

#include "base/files/file_enumerator.h"
#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/important_file_writer.h"
#include "base/functional/bind.h"
#include "base/no_destructor.h"
#include "base/path_service.h"
#include "base/strings/string_number_conversions.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/thread_annotations.h"
#include "chrome/common/chrome_paths.h"

// Each key is a file in uw's user data folder, encrypted with DPAPI for the
// Windows user, as Chromium's own os_crypt protects its key on Windows. Every
// profile shares them, as every profile on the Mac shares the Keychain's.
// Tests start with a user data folder of their own, so they never meet the
// user's keys.
//
// The files are read once, while startup may still wait on the disk, and kept
// sealed in memory; changes are written on a background sequence. The
// browser's main thread never waits on the disk for a key (T424).

namespace uw {
namespace {

constexpr char kService[] = "uw-ai";

base::FilePath KeyFolder() {
  base::FilePath folder;
  base::PathService::Get(chrome::DIR_USER_DATA, &folder);
  return folder.AppendASCII(kService);
}

// The sealed keys by account, and the sequence that writes them.
class Keys {
 public:
  static Keys& Get() {
    static base::NoDestructor<Keys> keys;
    return *keys;
  }

  void Load() {
    base::AutoLock lock(lock_);
    LoadLocked();
  }

  std::optional<std::string> Sealed(const std::string& account) {
    base::AutoLock lock(lock_);
    LoadLocked();
    auto it = sealed_.find(account);
    if (it == sealed_.end()) {
      return std::nullopt;
    }
    return it->second;
  }

  void Set(const std::string& account, std::string sealed) {
    base::AutoLock lock(lock_);
    LoadLocked();
    sealed_[account] = sealed;
    writer_->PostTask(FROM_HERE,
                      base::BindOnce(
                          [](base::FilePath file, std::string bytes) {
                            base::CreateDirectory(file.DirName());
                            base::ImportantFileWriter::WriteFileAtomically(
                                file, bytes);
                          },
                          File(account), std::move(sealed)));
  }

  bool Delete(const std::string& account) {
    base::AutoLock lock(lock_);
    LoadLocked();
    if (!sealed_.erase(account)) {
      return false;
    }
    writer_->PostTask(
        FROM_HERE,
        base::BindOnce(base::IgnoreResult(&base::DeleteFile), File(account)));
    return true;
  }

 private:
  friend class base::NoDestructor<Keys>;

  Keys()
      : writer_(base::ThreadPool::CreateSequencedTaskRunner(
            {base::MayBlock(), base::TaskShutdownBehavior::BLOCK_SHUTDOWN})) {}

  static base::FilePath File(const std::string& account) {
    return KeyFolder().AppendASCII(base::HexEncode(account));
  }

  void LoadLocked() EXCLUSIVE_LOCKS_REQUIRED(lock_) {
    if (loaded_) {
      return;
    }
    loaded_ = true;
    base::FileEnumerator files(KeyFolder(), /*recursive=*/false,
                               base::FileEnumerator::FILES);
    for (base::FilePath file = files.Next(); !file.empty();
         file = files.Next()) {
      std::string account;
      std::string bytes;
      if (base::HexStringToString(file.BaseName().MaybeAsASCII(), &account) &&
          base::ReadFileToString(file, &bytes)) {
        sealed_[account] = std::move(bytes);
      }
    }
  }

  base::Lock lock_;
  bool loaded_ GUARDED_BY(lock_) = false;
  std::map<std::string, std::string> sealed_ GUARDED_BY(lock_);
  const scoped_refptr<base::SequencedTaskRunner> writer_;
};

}  // namespace

void LoadApiKeys() {
  Keys::Get().Load();
}

ApiKeyStore::ApiKeyStore() : service_name_(kService) {}
ApiKeyStore::~ApiKeyStore() = default;

bool ApiKeyStore::SetKey(const std::string& account, const std::string& key) {
  if (account.empty() || key.empty()) {
    return false;
  }
  DATA_BLOB plain = {static_cast<DWORD>(key.size()),
                     reinterpret_cast<BYTE*>(const_cast<char*>(key.data()))};
  DATA_BLOB sealed = {};
  if (!::CryptProtectData(&plain, L"uw", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &sealed)) {
    return false;
  }
  std::string bytes(reinterpret_cast<const char*>(sealed.pbData),
                    sealed.cbData);
  ::LocalFree(sealed.pbData);
  Keys::Get().Set(account, std::move(bytes));
  return true;
}

std::optional<std::string> ApiKeyStore::GetKey(const std::string& account) {
  std::optional<std::string> bytes =
      account.empty() ? std::nullopt : Keys::Get().Sealed(account);
  if (!bytes) {
    return std::nullopt;
  }
  DATA_BLOB sealed = {static_cast<DWORD>(bytes->size()),
                      reinterpret_cast<BYTE*>(bytes->data())};
  DATA_BLOB plain = {};
  if (!::CryptUnprotectData(&sealed, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &plain)) {
    return std::nullopt;
  }
  std::string key(reinterpret_cast<const char*>(plain.pbData), plain.cbData);
  ::SecureZeroMemory(plain.pbData, plain.cbData);
  ::LocalFree(plain.pbData);
  return key;
}

bool ApiKeyStore::DeleteKey(const std::string& account) {
  return !account.empty() && Keys::Get().Delete(account);
}

}  // namespace uw
