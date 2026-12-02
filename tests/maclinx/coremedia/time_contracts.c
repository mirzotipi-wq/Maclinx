/* Original public-contract checks and independent rational arithmetic oracle.
 * The oracle uses compiler 128-bit integers; production uses portable limbs.
 * Native execution excludes CF serialization, and is not guest ABI evidence. */
#include <CoreMedia/CMTimeMapping.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(CMTime)==24, "CMTime size");
_Static_assert(_Alignof(CMTime)==4, "CMTime alignment");
_Static_assert(offsetof(CMTime,timescale)==8 && offsetof(CMTime,flags)==12 && offsetof(CMTime,epoch)==16,
               "CMTime fields");
_Static_assert(sizeof(CMTimeRange)==48 && sizeof(CMTimeMapping)==96, "time aggregates");

static unsigned checks, failures;
static void check(int ok,const char *name)
{
    ++checks;
    if (!ok) {
        if (failures<40) fprintf(stderr,"FAIL coremedia-time.%s\n",name);
        ++failures;
    }
}
static void equal_time(CMTime actual,CMTime expected,const char *name)
{
    int ok=actual.value==expected.value && actual.timescale==expected.timescale &&
           actual.flags==expected.flags && actual.epoch==expected.epoch;
    if (!ok && failures<40)
        fprintf(stderr,"  %s actual={%" PRId64 ",%" PRId32 ",%" PRIu32 ",%" PRId64
                "} expected={%" PRId64 ",%" PRId32 ",%" PRIu32 ",%" PRId64 "}\n",name,
                actual.value,actual.timescale,(uint32_t)actual.flags,actual.epoch,
                expected.value,expected.timescale,(uint32_t)expected.flags,expected.epoch);
    check(ok,name);
}
static int same_value(CMTime actual,CMTime expected)
{
    return CMTIME_IS_NUMERIC(actual) && CMTIME_IS_NUMERIC(expected) &&
        actual.epoch==expected.epoch &&
        (__int128)actual.value*expected.timescale==(__int128)expected.value*actual.timescale;
}
static int64_t gcd(int64_t a,int64_t b)
{
    while (b) { int64_t r=a%b; a=b; b=r; }
    return a;
}
static __int128 rounded(__int128 numerator,int64_t denominator,unsigned method,int up)
{
    __int128 q=numerator/denominator, rem=numerator%denominator;
    int negative=numerator<0;
    __int128 magnitude=rem<0 ? -rem : rem;
    int away=0;
    if (magnitude) {
        switch (method) {
            case kCMTimeRoundingMethod_RoundHalfAwayFromZero: away=magnitude*2>=denominator; break;
            case kCMTimeRoundingMethod_RoundTowardZero: break;
            case kCMTimeRoundingMethod_RoundAwayFromZero: away=1; break;
            case kCMTimeRoundingMethod_QuickTime: away=up || (negative && q==0); break;
            case kCMTimeRoundingMethod_RoundTowardPositiveInfinity: away=!negative; break;
            case kCMTimeRoundingMethod_RoundTowardNegativeInfinity: away=negative; break;
        }
    }
    return q+(away ? (negative ? -1 : 1) : 0);
}
static CMTime rational_result(__int128 numerator,int64_t denominator,int32_t scale,
                              int64_t epoch,CMTimeFlags carried)
{
    for (;scale>0;scale/=2) {
        __int128 n=numerator*scale;
        __int128 q=rounded(n,denominator,kCMTimeRoundingMethod_Default,0);
        if (q<INT64_MIN || q>INT64_MAX) continue;
        CMTime result={(int64_t)q,scale,kCMTimeFlags_Valid|carried,epoch};
        if (n%denominator) result.flags|=kCMTimeFlags_HasBeenRounded;
        return result;
    }
    return numerator<0 ? kCMTimeNegativeInfinity : kCMTimePositiveInfinity;
}
static CMTime oracle_sum(CMTime a,CMTime b,int subtract)
{
    int64_t epoch=a.epoch==b.epoch ? 0 : (a.epoch==0 ? b.epoch : a.epoch);
    if (a.epoch && b.epoch && a.epoch!=b.epoch) return kCMTimeInvalid;
    int64_t denominator=(int64_t)a.timescale*b.timescale;
    int64_t lcm=denominator/gcd(a.timescale,b.timescale);
    int32_t scale=lcm>INT32_MAX ? INT32_MAX : (int32_t)lcm;
    __int128 n=(__int128)a.value*b.timescale+
        (subtract ? -(__int128)b.value*a.timescale : (__int128)b.value*a.timescale);
    return rational_result(n,denominator,scale,epoch,(a.flags|b.flags)&kCMTimeFlags_HasBeenRounded);
}
static CMTime oracle_product(CMTime a,int32_t factor)
{
    return rational_result((__int128)a.value*factor,a.timescale,a.timescale,a.epoch,
                           a.flags&kCMTimeFlags_HasBeenRounded);
}
static void focused(void)
{
    CMTime min=CMTimeMake(INT64_MIN,1), max=CMTimeMake(INT64_MAX,2);
    equal_time(CMTimeSubtract(min,min),kCMTimeZero,"subtract_min_cancels");
    equal_time(CMTimeAdd(max,CMTimeMake(1,2)),CMTimeMake(INT64_C(4611686018427387904),1),
               "sum_rounded_after_carry");
    equal_time(CMTimeAdd(CMTimeMake(INT64_MAX,1),CMTimeMake(-INT64_MAX,2)),max,
               "sum_cancellation_before_overflow");
    equal_time(CMTimeMultiply(max,2),CMTimeMake(INT64_MAX,1),"multiply_before_rescale");
    equal_time(CMTimeAdd(CMTimeMake(1,50000),CMTimeMake(1,50001)),
               oracle_sum(CMTimeMake(1,50000),CMTimeMake(1,50001),0),"large_lcm_max_timescale");
    equal_time(CMTimeMakeWithSeconds(-9223372036854775808.0,1),min,"seconds_negative_limit");
    // The unsigned quotient is UINT64_MAX with remainder 3/4. Its rounding
    // carry must report overflow instead of wrapping the magnitude to zero.
    equal_time(CMTimeConvertScale(CMTimeMake(INT64_C(8198552921648689607),4),9,
               kCMTimeRoundingMethod_Default),kCMTimePositiveInfinity,"convert_rounding_carry_overflow");
    equal_time(CMTimeConvertScale(CMTimeMake(-INT64_C(8198552921648689607),4),9,
               kCMTimeRoundingMethod_Default),kCMTimeNegativeInfinity,"convert_negative_rounding_carry_overflow");
    check(same_value(CMTimeAbsoluteValue(CMTimeMake(INT64_MIN,2)),
                     CMTimeMake(INT64_C(4611686018427387904),1)),"absolute_negative_limit");
}
static void seconds_rounding(void)
{
    // Original cases from the public constructor contract: a changed seconds
    // round trip must carry HasBeenRounded, including loss in multiplication.
    // https://developer.apple.com/documentation/coremedia/cmtimemakewithseconds(_:preferredtimescale:)
    const struct {
        double seconds;
        int32_t requested_scale;
        int64_t value;
        int32_t scale;
        int rounded;
        const char *name;
    } cases[]={
        {0x1.ffffffffffff6p+47,3,INT64_C(844424930131967),3,1,"seconds.product_precision_positive"},
        {-0x1.ffffffffffff6p+47,3,-INT64_C(844424930131967),3,1,"seconds.product_precision_negative"},
        {0x1.ffffffffffff6p+47,32,INT64_C(9007199254740982),32,0,"seconds.exact_large_positive"},
        {-0x1.ffffffffffff6p+47,32,-INT64_C(9007199254740982),32,0,"seconds.exact_large_negative"},
        {1.75,1,1,1,1,"seconds.truncate_positive"},
        {-1.75,1,-1,1,1,"seconds.truncate_negative"},
        {0.07,100,7,100,1,"seconds.preserve_truncation_flag"},
        {-0.07,100,-7,100,1,"seconds.preserve_negative_truncation_flag"},
        {0x1p-1074,1,0,1,1,"seconds.subnormal_positive"},
        {-0x1p-1074,1,0,1,1,"seconds.subnormal_negative"},
        {1.0,INT32_MAX,INT32_MAX,INT32_MAX,0,"seconds.maximum_scale_exact"},
        {-1.0,INT32_MAX,-INT32_MAX,INT32_MAX,0,"seconds.maximum_scale_negative_exact"},
        {0.5,INT32_MAX,INT32_MAX/2,INT32_MAX,1,"seconds.maximum_scale_fraction"},
        {-0.5,INT32_MAX,-(INT32_MAX/2),INT32_MAX,1,"seconds.maximum_scale_negative_fraction"},
        {0x1p+62,3,INT64_C(4611686018427387904),1,0,"seconds.odd_scale_overflow_reduction"},
        {-0x1p+63,INT32_MAX,INT64_MIN,1,0,"seconds.maximum_scale_overflow_reduction"},
    };
    for (size_t i=0;i<sizeof(cases)/sizeof(*cases);++i) {
        CMTime actual=CMTimeMakeWithSeconds(cases[i].seconds,cases[i].requested_scale);
        CMTime expected=CMTimeMake(cases[i].value,cases[i].scale);
        if (cases[i].rounded) expected.flags|=kCMTimeFlags_HasBeenRounded;
        equal_time(actual,expected,cases[i].name);
        check(CMTimeGetSeconds(actual)==cases[i].seconds || CMTIME_HAS_BEEN_ROUNDED(actual),
              "seconds.changed_round_trip_is_marked");
        equal_time(CMTimeMultiply(actual,1),expected,"seconds.rounding_flag_survives_multiply");
    }
    equal_time(CMTimeMakeWithSeconds(1.0,0),kCMTimeInvalid,"seconds.zero_scale_invalid");
    equal_time(CMTimeMakeWithSeconds(1.0,INT32_MIN),kCMTimeInvalid,"seconds.negative_scale_invalid");
    equal_time(CMTimeMakeWithSeconds(INFINITY,INT32_MAX),kCMTimePositiveInfinity,"seconds.positive_infinity");
    equal_time(CMTimeMakeWithSeconds(-INFINITY,INT32_MAX),kCMTimeNegativeInfinity,"seconds.negative_infinity");
    // Preserve the existing NaN quirk documented beside CMTimeMakeWithSeconds.
    CMTime nan=CMTimeMake(INT64_MIN,600);
    nan.flags|=kCMTimeFlags_HasBeenRounded;
    equal_time(CMTimeMakeWithSeconds(NAN,600),nan,"seconds.quirk_nan_preserved");
    equal_time(CMTimeMakeWithSeconds(NAN,0),kCMTimeInvalid,"seconds.nan_invalid_scale");
}
static void numeric_oracle(void)
{
    const int64_t values[]={0,1,-1,INT64_MAX,INT64_MIN,INT64_MAX-1,INT64_MIN+1,
                            INT64_C(12345678901234567),-INT64_C(12345678901234567)};
    const int32_t scales[]={1,2,3,600,48000,50000,50001,INT32_MAX,INT32_MAX-1};
    const int32_t factors[]={0,1,-1,2,-3,INT32_MAX,INT32_MIN};
    for (size_t i=0;i<sizeof(values)/sizeof(*values);++i)
        for (size_t s=0;s<sizeof(scales)/sizeof(*scales);++s) {
            CMTime a=CMTimeMake(values[i],scales[s]);
            if (i%2) a.flags|=kCMTimeFlags_HasBeenRounded;
            for (size_t f=0;f<sizeof(factors)/sizeof(*factors);++f)
                equal_time(CMTimeMultiply(a,factors[f]),oracle_product(a,factors[f]),"oracle.multiply");
            for (size_t j=0;j<sizeof(values)/sizeof(*values);++j)
                for (size_t t=0;t<sizeof(scales)/sizeof(*scales);++t) {
                    CMTime b=CMTimeMake(values[j],scales[t]);
                    equal_time(CMTimeAdd(a,b),oracle_sum(a,b,0),"oracle.add");
                    equal_time(CMTimeSubtract(a,b),oracle_sum(a,b,1),"oracle.subtract");
                    __int128 cross=(__int128)a.value*b.timescale-(__int128)b.value*a.timescale;
                    check(CMTimeCompare(a,b)==(cross<0 ? -1 : cross>0),"oracle.compare");
                }
            for (size_t t=0;t<sizeof(scales)/sizeof(*scales);++t)
                for (unsigned method=1;method<=6;++method) {
                    __int128 n=(__int128)a.value*scales[t];
                    __int128 q=rounded(n,a.timescale,method,scales[t]>a.timescale);
                    CMTime expected;
                    if (q<INT64_MIN || q>INT64_MAX) expected=n<0 ? kCMTimeNegativeInfinity : kCMTimePositiveInfinity;
                    else {
                        expected=(CMTime){(int64_t)q,scales[t],a.flags,0};
                        if (n%a.timescale) expected.flags|=kCMTimeFlags_HasBeenRounded;
                    }
                    equal_time(CMTimeConvertScale(a,scales[t],method),expected,"oracle.rounding");
                }
        }
}
static void special_values(void)
{
    CMTime order[]={kCMTimeNegativeInfinity,CMTimeMake(-1,1),kCMTimeZero,
        CMTimeMake(1,1),kCMTimeIndefinite,kCMTimePositiveInfinity,kCMTimeInvalid};
    for (size_t i=0;i<sizeof(order)/sizeof(*order);++i)
        for (size_t j=0;j<sizeof(order)/sizeof(*order);++j)
            check(CMTimeCompare(order[i],order[j])==(i<j ? -1 : i>j),"special.total_order");
    equal_time(CMTimeAdd(kCMTimePositiveInfinity,kCMTimeNegativeInfinity),kCMTimeInvalid,"special.opposite_infinity");
    equal_time(CMTimeSubtract(kCMTimeNegativeInfinity,kCMTimeNegativeInfinity),kCMTimeInvalid,"special.same_infinity_subtract");
    equal_time(CMTimeAdd(kCMTimePositiveInfinity,kCMTimeIndefinite),kCMTimePositiveInfinity,"special.infinity_precedes_indefinite");
    equal_time(CMTimeAdd(kCMTimeInvalid,kCMTimePositiveInfinity),kCMTimeInvalid,"special.invalid_precedes_infinity");
    equal_time(CMTimeMultiply(kCMTimePositiveInfinity,-2),kCMTimeNegativeInfinity,"special.multiply_sign");
    equal_time(CMTimeMultiply(kCMTimeIndefinite,2),kCMTimeIndefinite,"special.indefinite_product");
    check(isnan(CMTimeGetSeconds(kCMTimeInvalid)) && isnan(CMTimeGetSeconds(kCMTimeIndefinite)),"special.nan_seconds");
    check(isinf(CMTimeGetSeconds(kCMTimePositiveInfinity)) && CMTimeGetSeconds(kCMTimeNegativeInfinity)<0,
          "special.infinite_seconds");
    equal_time(CMTimeMake(1,0),kCMTimeInvalid,"invalid.zero_scale");
    equal_time(CMTimeMake(1,-1),kCMTimeInvalid,"invalid.negative_scale");
    equal_time(CMTimeMakeWithSeconds(-0.0,600),CMTimeMake(0,600),"seconds.signed_zero_integer_value");
    check(!signbit(CMTimeGetSeconds(CMTimeMakeWithSeconds(-0.0,600))),"seconds.integer_zero_is_positive");
    equal_time(CMTimeMakeWithSeconds(9223372036854775808.0,1),kCMTimePositiveInfinity,"seconds.positive_overflow");
    equal_time(CMTimeMakeWithSeconds(-9223372036854775808.0,2),
               CMTimeMake(INT64_MIN,1),"seconds.negative_limit_reduced_scale");
    CMTime a=CMTimeMakeWithEpoch(2,3,7),b=CMTimeMakeWithEpoch(4,3,7);
    equal_time(CMTimeAdd(a,b),CMTimeMake(6,3),"epoch.same_epoch_sum_duration");
    equal_time(CMTimeSubtract(b,a),CMTimeMake(2,3),"epoch.same_epoch_difference_duration");
    equal_time(CMTimeAdd(a,CMTimeMake(1,3)),CMTimeMakeWithEpoch(3,3,7),"epoch.duration_offset");
    equal_time(CMTimeAdd(a,CMTimeMakeWithEpoch(4,3,8)),kCMTimeInvalid,"epoch.incompatible_sum");
    check(CMTimeCompare(CMTimeMakeWithEpoch(INT64_MIN,1,8),a)>0,"epoch.precedes_value");
}
static void empty_range_unions(void)
{
    // A zero-duration interval adds no times to the smallest containing range.
    // https://developer.apple.com/documentation/coremedia/cmtimerangegetunion(_:otherrange:)
    const int64_t epochs[]={0,7};
    const int64_t anchors[]={0,2,3,5,10};
    for (size_t e=0;e<sizeof(epochs)/sizeof(*epochs);++e) {
        CMTimeRange range=CMTimeRangeMake(CMTimeMakeWithEpoch(2,1,epochs[e]),CMTimeMake(3,1));
        for (size_t a=0;a<sizeof(anchors)/sizeof(*anchors);++a) {
            CMTimeRange empty=CMTimeRangeMake(CMTimeMakeWithEpoch(anchors[a],1,epochs[e]),CMTimeMake(0,600));
            check(CMTimeRangeEqual(CMTimeRangeGetUnion(range,empty),range),"range.union_empty_right");
            check(CMTimeRangeEqual(CMTimeRangeGetUnion(empty,range),range),"range.union_empty_left");
        }
    }
    CMTimeRange empty=CMTimeRangeMake(CMTimeMake(10,1),kCMTimeZero);
    CMTimeRange bad[]={
        kCMTimeRangeInvalid,
        CMTimeRangeMake(CMTimeMake(2,1),CMTimeMake(-1,1)),
        CMTimeRangeMake(CMTimeMake(2,1),CMTimeMakeWithEpoch(0,1,4)),
        CMTimeRangeMake((CMTime){2,0,kCMTimeFlags_Valid,0},CMTimeMake(3,1)),
        CMTimeRangeMake(CMTimeMake(2,1),(CMTime){0,0,kCMTimeFlags_Valid,0}),
        CMTimeRangeMake(CMTimeMakeWithEpoch(2,1,8),CMTimeMake(3,1)),
        CMTimeRangeMake(CMTimeMakeWithEpoch(2,1,8),kCMTimeZero),
        CMTimeRangeMake(kCMTimeNegativeInfinity,kCMTimePositiveInfinity),
    };
    for (size_t i=0;i<sizeof(bad)/sizeof(*bad);++i) {
        check(CMTIME_IS_INVALID(CMTimeRangeGetUnion(empty,bad[i]).start),"range.union_empty_left_keeps_guards");
        check(CMTIME_IS_INVALID(CMTimeRangeGetUnion(bad[i],empty).start),"range.union_empty_right_keeps_guards");
    }
    CMTimeRange range=CMTimeRangeMake(CMTimeMake(2,1),CMTimeMake(3,1));
    CMTimeRange special=CMTimeRangeMake(CMTimeMake(10,1),kCMTimePositiveInfinity);
    check(CMTIME_IS_POSITIVE_INFINITY(CMTimeRangeGetUnion(range,special).duration),
          "range.union_infinite_duration_not_empty");
    special.duration=kCMTimeIndefinite;
    check(CMTIME_IS_INDEFINITE(CMTimeRangeGetUnion(special,range).duration),
          "range.union_indefinite_duration_not_empty");
}
static void ranges_and_mappings(void)
{
    CMTimeRange range=CMTimeRangeMake(CMTimeMake(2,1),CMTimeMake(3,1));
    check(CMTimeRangeContainsTime(range,CMTimeMake(2,1)),"range.includes_start");
    check(CMTimeRangeContainsTime(range,CMTimeMake(9,2)),"range.includes_fraction");
    check(!CMTimeRangeContainsTime(range,CMTimeMake(5,1)),"range.excludes_end");
    equal_time(CMTimeClampToRange(CMTimeMake(7,1),range),CMTimeMake(5,1),"range.clamp_after_end");
    equal_time(CMTimeClampToRange(CMTimeMake(-1,1),range),CMTimeMake(2,1),"range.clamp_before_start");
    equal_time(CMTimeClampToRange(CMTimeMake(7,1),kCMTimeRangeZero),kCMTimeInvalid,"range.empty_clamp_invalid");
    CMTimeRange negative=CMTimeRangeMake(CMTimeMake(3,1),CMTimeMake(-1,1));
    equal_time(CMTimeRangeGetEnd(negative),kCMTimeInvalid,"range.negative_duration_invalid");
    check(!CMTimeRangeContainsTimeRange(range,negative),"range.negative_cannot_be_contained");
    CMTimeRange overlap=CMTimeRangeMake(CMTimeMake(4,1),CMTimeMake(2,1));
    CMTimeRange intersection=CMTimeRangeGetIntersection(range,overlap);
    equal_time(intersection.start,CMTimeMake(4,1),"range.intersection_start");
    equal_time(intersection.duration,CMTimeMake(1,1),"range.intersection_duration");
    CMTimeRange united=CMTimeRangeGetUnion(range,overlap);
    equal_time(united.start,CMTimeMake(2,1),"range.union_start");
    equal_time(united.duration,CMTimeMake(4,1),"range.union_duration");
    CMTimeRange e1=CMTimeRangeMake(CMTimeMakeWithEpoch(2,1,7),CMTimeMake(3,1));
    CMTimeRange e2=CMTimeRangeMake(CMTimeMakeWithEpoch(3,1,8),CMTimeMake(1,1));
    equal_time(CMTimeRangeGetEnd(e1),CMTimeMakeWithEpoch(5,1,7),"range.end_preserves_epoch");
    check(!CMTimeRangeContainsTime(e1,CMTimeMakeWithEpoch(3,1,8)),"range.excludes_other_epoch");
    check(!CMTIME_IS_VALID(CMTimeRangeGetUnion(e1,e2).duration),"range.union_rejects_epochs");
    check(!CMTIME_IS_VALID(CMTimeRangeGetIntersection(e1,e2).duration),"range.intersection_rejects_epochs");
    check(!CMTIME_IS_VALID(CMTimeRangeFromTimeToTime(e1.start,e2.start).duration),"range.construction_rejects_epochs");
    check(!CMTIME_IS_VALID(CMTimeRangeGetIntersection(range,kCMTimeRangeInvalid).start),"range.intersection_invalid_propagates");
    CMTimeRange badEpoch=range; badEpoch.duration.epoch=4;
    CMTimeMapping mapping=CMTimeMappingMake(badEpoch,range);
    check(!CMTIME_IS_VALID(mapping.target.start),"mapping.source_duration_epoch_invalid");
    mapping=CMTimeMappingMake(range,badEpoch);
    check(!CMTIME_IS_VALID(mapping.target.start),"mapping.target_duration_epoch_invalid");
    mapping=CMTimeMappingMake(range,overlap);
    check(CMTimeRangeEqual(mapping.source,range) && CMTimeRangeEqual(mapping.target,overlap),"mapping.preserves_ranges");
    mapping=CMTimeMappingMakeEmpty(range);
    check(!CMTIME_IS_VALID(mapping.source.start) && CMTimeRangeEqual(mapping.target,range),"mapping.empty_source");
    mapping=CMTimeMappingMakeEmpty(badEpoch);
    check(!CMTIME_IS_VALID(mapping.target.start),"mapping.empty_target_epoch_invalid");
}
int main(void)
{
    focused(); seconds_rounding(); special_values(); ranges_and_mappings(); empty_range_unions(); numeric_oracle();
    printf("%s coremedia-time assertions=%u failures=%u\n",failures ? "FAIL" : "PASS",checks,failures);
    return failures ? 1 : 0;
}
