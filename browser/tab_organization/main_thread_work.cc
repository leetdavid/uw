// Copyright 2026 The uw Authors. All rights reserved.

#include "uw/browser/tab_organization/main_thread_work.h"

#include <algorithm>

#include "base/memory/raw_ptr.h"
#include "base/strings/stringprintf.h"
#include "build/build_config.h"

#if BUILDFLAG(IS_MAC)
#include <CoreFoundation/CoreFoundation.h>
#else
#include "base/task/current_thread.h"
#include "base/task/task_observer.h"
#endif

namespace uw {

#if BUILDFLAG(IS_MAC)
class MainThreadWork::Watcher {
 public:
  explicit Watcher(MainThreadWork* work) {
    CFRunLoopObserverContext context = {.info = work};
    observer_ = CFRunLoopObserverCreate(
        kCFAllocatorDefault, kCFRunLoopBeforeWaiting | kCFRunLoopAfterWaiting,
        /*repeats=*/true, /*order=*/0,
        [](CFRunLoopObserverRef, CFRunLoopActivity activity, void* info) {
          auto* work = static_cast<MainThreadWork*>(info);
          if (activity == kCFRunLoopBeforeWaiting) {
            work->OnWait();
          } else {
            work->OnWake();
          }
        },
        &context);
    CFRunLoopAddObserver(CFRunLoopGetMain(), observer_, kCFRunLoopCommonModes);
  }

  ~Watcher() {
    CFRunLoopRemoveObserver(CFRunLoopGetMain(), observer_,
                            kCFRunLoopCommonModes);
    CFRelease(observer_);
  }

 private:
  CFRunLoopObserverRef observer_;
};
#else
class MainThreadWork::Watcher : public base::TaskObserver {
 public:
  explicit Watcher(MainThreadWork* work) : work_(work) {
    base::CurrentThread::Get()->AddTaskObserver(this);
  }

  ~Watcher() override { base::CurrentThread::Get()->RemoveTaskObserver(this); }

  // base::TaskObserver:
  void WillProcessTask(const base::PendingTask&, bool) override {
    work_->OnWake();
  }
  void DidProcessTask(const base::PendingTask&) override { work_->OnWait(); }

 private:
  const raw_ptr<MainThreadWork> work_;
};
#endif

MainThreadWork::MainThreadWork() : watcher_(std::make_unique<Watcher>(this)) {}

MainThreadWork::~MainThreadWork() = default;

base::TimeDelta MainThreadWork::Lap() {
  const base::TimeTicks now = base::TimeTicks::Now();
  const base::TimeDelta work =
      work_ + (awake_since_.is_null() ? base::TimeDelta() : now - awake_since_);
  awake_since_ = now;
  work_ = base::TimeDelta();
  longest_ = base::TimeDelta();
  return work;
}

void MainThreadWork::OnWake() {
  awake_since_ = base::TimeTicks::Now();
}

void MainThreadWork::OnWait() {
  if (awake_since_.is_null()) {
    return;
  }
  const base::TimeDelta worked = base::TimeTicks::Now() - awake_since_;
  awake_since_ = base::TimeTicks();
  work_ += worked;
  longest_ = std::max(longest_, worked);
}

std::string Summary(const std::string& name,
                    std::vector<base::TimeDelta> steps,
                    base::TimeDelta limit) {
  std::ranges::sort(steps);
  const auto at = [&](double share) {
    return steps[std::min(steps.size() - 1,
                          static_cast<size_t>(share * steps.size()))]
        .InMillisecondsF();
  };
  const auto over = std::ranges::count_if(
      steps, [&](base::TimeDelta step) { return step > limit; });
  return base::StringPrintf(
      "%s: %zu steps, median %.2f ms, p90 %.2f ms, p95 %.2f ms, max %.2f "
      "ms, %td over %.1f ms",
      name.c_str(), steps.size(), at(0.5), at(0.9), at(0.95),
      steps.back().InMillisecondsF(), over, limit.InMillisecondsF());
}

base::TimeDelta P95(std::vector<base::TimeDelta> steps) {
  std::ranges::sort(steps);
  return steps[steps.size() * 95 / 100];
}

}  // namespace uw
