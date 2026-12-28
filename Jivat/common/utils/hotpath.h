#pragma once

#include <cstdint>

// Marks the code that runs for every NPC on every frame: the world tick and the pose update.
// Work that belongs to loading, such as a search by name, reports itself through slow(). Inside a Scope that is
// a mistake: the first report of each kind goes to the log, and gothic-hot-path-contract fails on any of them.
// Outside of a Scope a report costs one thread-local read.
class HotPath final {
  public:
    class Scope final {
      public:
        Scope() noexcept { ++depth; }
        ~Scope() { --depth; }
        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;
      };

    // Something that does not happen on every frame, such as a script callback. Lookups are allowed until it ends.
    class Event final {
      public:
        Event() noexcept : outer(depth) { depth = 0; }
        ~Event() { depth = outer; }
        Event(const Event&) = delete;
        Event& operator=(const Event&) = delete;
      private:
        const int32_t outer;
      };

    // `what` must be a string literal.
    static void slow(const char* what) noexcept {
      if(depth > 0)
        report(what);
      }

    static bool        active() noexcept { return depth > 0; }
    static uint64_t    slowCount() noexcept;
    static const char* firstSlow() noexcept; // since resetCount(), null when there were none
    static void        resetCount() noexcept;

  private:
    static void report(const char* what) noexcept;

    inline static constinit thread_local int32_t depth = 0;
  };
