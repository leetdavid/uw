// Copyright 2026 The uw Authors. All rights reserved.

#ifndef UW_COMPONENTS_LOOK_REMEMBER_H_
#define UW_COMPONENTS_LOOK_REMEMBER_H_

#include <type_traits>

#include "base/containers/lru_cache.h"
#include "base/no_destructor.h"

namespace uw {

// More colors than the open windows' themes have between them.
inline constexpr int kRemembered = 32;

// What `work` gives for `key`, worked out once while `key` is among the last
// few asked for. The color math is slow, and every window asks again for the
// same colors each time it changes theme or paints. Each caller's lambda has
// its own type, so each keeps its own results. `work` must depend only on
// `key`. For the UI thread only.
template <typename Key, typename Work>
std::invoke_result_t<Work> Remember(const Key& key, Work work) {
  using Results = base::LRUCache<Key, std::invoke_result_t<Work>>;
  static base::NoDestructor<Results> results(kRemembered);
  auto found = results->Get(key);
  if (found == results->end()) {
    found = results->Put(key, work());
  }
  return found->second;
}

}  // namespace uw

#endif  // UW_COMPONENTS_LOOK_REMEMBER_H_
