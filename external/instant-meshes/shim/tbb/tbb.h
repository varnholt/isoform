// Isoform: a serial stand-in for the parts of Intel TBB that the Instant Meshes sources use. Every loop runs in
// order on the calling thread, so the remesher gives the same result on every platform and needs no TBB build.
#pragma once
#include <algorithm>
#include <cstddef>
#include <functional>
#include <queue>
#include <vector>

namespace tbb
{
template <typename Value>
class blocked_range
{
public:
   blocked_range(Value begin, Value end, std::size_t = 1) : begin_(begin), end_(end) {}
   Value begin() const { return begin_; }
   Value end() const { return end_; }
   std::size_t size() const { return static_cast<std::size_t>(end_ - begin_); }
   bool empty() const { return !(begin_ < end_); }

private:
   Value begin_, end_;
};

template <typename Value, typename Body>
void parallel_for(const blocked_range<Value>& range, const Body& body)
{
   body(range);
}

template <typename Index, typename Function>
void parallel_for(Index first, Index last, const Function& function)
{
   for (Index i = first; i < last; ++i)
   {
      function(i);
   }
}

template <typename Range, typename Value, typename Map, typename Reduce>
Value parallel_reduce(const Range& range, const Value& identity, const Map& map, const Reduce&)
{
   return map(range, identity);
}

template <typename Range, typename Value, typename Map, typename Reduce>
Value parallel_deterministic_reduce(const Range& range, const Value& identity, const Map& map, const Reduce&)
{
   return map(range, identity);
}

template <typename Iterator, typename Compare>
void parallel_sort(Iterator first, Iterator last, const Compare& compare)
{
   std::stable_sort(first, last, compare);
}

class spin_mutex
{
public:
   void lock() {}
   void unlock() {}
   class scoped_lock
   {
   public:
      explicit scoped_lock(spin_mutex&) {}
   };
};

template <typename Value, typename Compare = std::less<Value>>
class concurrent_priority_queue
{
public:
   void push(const Value& value) { queue_.push(value); }
   bool try_pop(Value& value)
   {
      if (queue_.empty())
      {
         return false;
      }
      value = queue_.top();
      queue_.pop();
      return true;
   }
   bool empty() const { return queue_.empty(); }

private:
   std::priority_queue<Value, std::vector<Value>, Compare> queue_;
};

template <typename Value>
using concurrent_vector = std::vector<Value>;

class task_scheduler_init
{
public:
   static constexpr int automatic = -1;
   explicit task_scheduler_init(int = automatic) {}
};
}  // namespace tbb
