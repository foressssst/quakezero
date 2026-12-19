// spsc_ring.h
#ifndef SPSC_RING_H
#define SPSC_RING_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef SPSC_CACHE_LINE
#define SPSC_CACHE_LINE 64
#endif

#define SPSC_ALIGN(n) __attribute__((aligned(n)))

typedef struct {
    _Atomic uint32_t head;          // written by producer, read by consumer
    char pad1[SPSC_CACHE_LINE - sizeof(_Atomic uint32_t)];
    _Atomic uint32_t tail;          // written by consumer, read by producer
    char pad2[SPSC_CACHE_LINE - sizeof(_Atomic uint32_t)];
    uint32_t capacity;              // must be a power of two
    // elements follow the header; see spsc_ring_init
} spsc_ring_t;

/*
 * Initialise a ring buffer in caller-provided storage.
 * `storage` must have room for the ring header plus `capacity` elements of
 * the size passed to spsc_ring_push/spsc_ring_pop, and be suitably aligned
 * (e.g. SPSC_ALIGN(SPSC_CACHE_LINE)).
 * `capacity` must be a power of two and >= 2.
 */
static inline spsc_ring_t *spsc_ring_init(void *storage, uint32_t capacity)
{
    spsc_ring_t *ring = (spsc_ring_t *)storage;
    atomic_store_explicit(&ring->head, 0, memory_order_relaxed);
    atomic_store_explicit(&ring->tail, 0, memory_order_relaxed);
    ring->capacity = capacity;
    return ring;
}

/*
 * Push one element. Returns false if the ring is full.
 * Called only by the producer thread.
 */
static inline bool spsc_ring_push(spsc_ring_t *ring,
                                  size_t element_size,
                                  const void *element)
{
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_relaxed);
    uint32_t next = (head + 1) & (ring->capacity - 1);
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_acquire);
    void *slot;

    if (next == tail) {
        return false;
    }
    slot = (char *)ring + sizeof(spsc_ring_t) + (size_t)head * element_size;
    memcpy(slot, element, element_size);
    atomic_store_explicit(&ring->head, next, memory_order_release);
    return true;
}

/*
 * Pop one element. Returns false if the ring is empty.
 * Called only by the consumer thread.
 */
static inline bool spsc_ring_pop(spsc_ring_t *ring,
                                 void *data,
                                 size_t element_size)
{
    uint32_t tail = atomic_load_explicit(&ring->tail, memory_order_relaxed);
    uint32_t head = atomic_load_explicit(&ring->head, memory_order_acquire);
    const void *slot;
    uint32_t next;

    if (tail == head) {
        return false;
    }
    slot = (const char *)ring + sizeof(spsc_ring_t) + (size_t)tail * element_size;
    memcpy(data, slot, element_size);
    next = (tail + 1) & (ring->capacity - 1);
    atomic_store_explicit(&ring->tail, next, memory_order_release);
    return true;
}

#endif // SPSC_RING_H
