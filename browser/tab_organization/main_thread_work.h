// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_BROWSER_TAB_ORGANIZATION_MAIN_THREAD_WORK_H_
#define UW_BROWSER_TAB_ORGANIZATION_MAIN_THREAD_WORK_H_

#include <memory>
#include <string>
#include <vector>

#include "base/time/time.h"

namespace uw {

// How long the main thread works, for the tests that measure uw's speed. On
// the Mac, that is the time from when its run loop wakes until it waits for
// something to do again. Waiting on another process, such as the window
// server, counts as work, since nothing else runs meanwhile. Elsewhere it is
// the time its tasks take, so what is measured must run in a task, and what
// the system calls directly is left out.
class MainThreadWork {
 public:
  MainThreadWork();
  MainThreadWork(const MainThreadWork&) = delete;
  MainThreadWork& operator=(const MainThreadWork&) = delete;
  ~MainThreadWork();

  // The work since the last lap.
  base::TimeDelta Lap();
  // The longest it worked without a break since the last lap, which is how
  // long a click or a key could go unanswered.
  base::TimeDelta longest() const { return longest_; }

 private:
  // Calls OnWake() and OnWait() as the thread starts to work and stops.
  class Watcher;

  void OnWake();
  void OnWait();

  // Null while the thread waits.
  base::TimeTicks awake_since_ = base::TimeTicks::Now();
  base::TimeDelta work_;
  base::TimeDelta longest_;
  std::unique_ptr<Watcher> watcher_;
};

// The middle, the slow end, and how many of `steps` took longer than `limit`,
// in a line for the log.
std::string Summary(const std::string& name,
                    std::vector<base::TimeDelta> steps,
                    base::TimeDelta limit);

// What 95% of `steps` keep to.
base::TimeDelta P95(std::vector<base::TimeDelta> steps);

}  // namespace uw

#endif  // UW_BROWSER_TAB_ORGANIZATION_MAIN_THREAD_WORK_H_
