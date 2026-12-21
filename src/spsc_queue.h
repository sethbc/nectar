#pragma once

#include <cstddef>

namespace nectar
{
/** Fixed-size single-producer, single-consumer queue.
 *
 *  One context (for example the audio callback) pushes, and one other
 *  context (for example the main loop) pops. On a single-core MCU this is
 *  safe without locks because each index is written by only one side, and
 *  the data is written before the index that publishes it.
 *
 *  Holds Size - 1 items. Size must be a power of two.
 */
template <typename T, size_t Size>
class SpscQueue
{
    static_assert((Size & (Size - 1)) == 0, "Size must be a power of two");

  public:
    /** @return false if the queue was full and the item was dropped. */
    bool Push(const T &item)
    {
        const size_t head = head_;
        const size_t next = (head + 1) & (Size - 1);
        if(next == tail_)
            return false;
        items_[head] = item;
        __asm__ volatile("" ::: "memory"); // keep the write before the publish
        head_ = next;
        return true;
    }

    /** @return false if the queue was empty. */
    bool Pop(T *item)
    {
        const size_t tail = tail_;
        if(tail == head_)
            return false;
        *item = items_[tail];
        __asm__ volatile("" ::: "memory");
        tail_ = (tail + 1) & (Size - 1);
        return true;
    }

    bool Empty() const { return head_ == tail_; }

  private:
    T               items_[Size];
    volatile size_t head_ = 0;
    volatile size_t tail_ = 0;
};

} // namespace nectar
