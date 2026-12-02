/* Original Maclinx range checks shared by spectral entry points.
 * These validate representable address arithmetic, not caller allocation sizes.
 * Invalid public inputs have no specified error channel; callers still own the
 * lifetime, alignment and capacity of all supplied arrays.
 */
#ifndef MACLINX_VDSP_CHECKED_SPAN_H
#define MACLINX_VDSP_CHECKED_SPAN_H

#include <vDSP/vDSP.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <limits.h>

struct vdspSpan {
    uintptr_t first;
    uintptr_t last;
};

static inline unsigned long vdspStrideMagnitude(vDSP_Stride stride)
{
    /* Do not negate LONG_MIN in the signed domain. */
    return stride < 0 ? (unsigned long)(-(stride + 1)) + 1UL
                      : (unsigned long)stride;
}

static inline bool vdspVectorSpan(const void *base, vDSP_Stride stride,
                                 size_t count, size_t elementSize,
                                 struct vdspSpan *span)
{
    if (!base || !stride || !count || !elementSize)
        return false;
    const unsigned long step = vdspStrideMagnitude(stride);
    if (count - 1 > (size_t)LONG_MAX / step)
        return false;
    const size_t distance = (count - 1) * step;
    if (distance > (size_t)PTRDIFF_MAX / elementSize)
        return false;
    const uintptr_t bytes = distance * elementSize;
    const uintptr_t address = (uintptr_t)base;
    uintptr_t low, high;
    if (stride < 0) {
        if (address < bytes)
            return false;
        low = address - bytes;
        high = address;
    } else {
        if (bytes > UINTPTR_MAX - address)
            return false;
        low = address;
        high = address + bytes;
    }
    if (elementSize - 1 > UINTPTR_MAX - high)
        return false;
    span->first = low;
    span->last = high + elementSize - 1;
    return true;
}

static inline bool vdspSpansOverlap(struct vdspSpan a, struct vdspSpan b)
{
    return a.first <= b.last && b.first <= a.last;
}

static inline bool vdspSplitSpans(const void *real, const void *imag,
                                 vDSP_Stride stride, size_t count,
                                 size_t elementSize, struct vdspSpan spans[2])
{
    if (!vdspVectorSpan(real, stride, count, elementSize, &spans[0]) ||
        !vdspVectorSpan(imag, stride, count, elementSize, &spans[1]))
        return false;
    if (!vdspSpansOverlap(spans[0], spans[1]))
        return true;
    if (count == 1)
        return false;

    /* Both components have the same stride. Interleaved components may share
     * a backing span, but must not share any actual scalar element. The span
     * checks above ensure this byte-step product is representable for N > 1.
     */
    const uintptr_t step = vdspStrideMagnitude(stride) * elementSize;
    const uintptr_t distance = spans[0].first > spans[1].first
        ? spans[0].first - spans[1].first : spans[1].first - spans[0].first;
    const uintptr_t phase = distance % step;
    return phase >= elementSize && step - phase >= elementSize;
}

static inline bool vdspSplitRangesDisjoint(const struct vdspSpan input[2],
                                          const struct vdspSpan output[2])
{
    return !vdspSpansOverlap(input[0], output[0]) &&
           !vdspSpansOverlap(input[0], output[1]) &&
           !vdspSpansOverlap(input[1], output[0]) &&
           !vdspSpansOverlap(input[1], output[1]);
}

static inline bool vdspFFTDirectionValid(FFTDirection direction)
{
    return direction == kFFTDirection_Forward ||
           direction == kFFTDirection_Inverse;
}

#endif
