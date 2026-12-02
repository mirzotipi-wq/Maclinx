/* Compile independently as C and C++ through the real Darwin source SDK.
 * No host declaration adapter belongs on this compilation's include path. */
#include <CoreMedia/CMTimeMapping.h>
#include <stddef.h>
#ifdef __cplusplus
#define MX_ASSERT static_assert
#define MX_ALIGNOF alignof
#else
#define MX_ASSERT _Static_assert
#define MX_ALIGNOF _Alignof
#endif

MX_ASSERT(sizeof(CMTimeValue)==8 && sizeof(CMTimeScale)==4 && sizeof(CMTimeEpoch)==8,"time scalar widths");
MX_ASSERT(sizeof(CMTimeFlags)==4 && sizeof(CMTimeRoundingMethod)==4,"time enum widths");
MX_ASSERT(sizeof(CMTime)==24 && MX_ALIGNOF(CMTime)==4,"time layout");
MX_ASSERT(offsetof(CMTime,value)==0 && offsetof(CMTime,timescale)==8 &&
          offsetof(CMTime,flags)==12 && offsetof(CMTime,epoch)==16,"time offsets");
MX_ASSERT(sizeof(CMTimeRange)==48 && MX_ALIGNOF(CMTimeRange)==4 &&
          offsetof(CMTimeRange,start)==0 && offsetof(CMTimeRange,duration)==24,"range layout");
MX_ASSERT(sizeof(CMTimeMapping)==96 && MX_ALIGNOF(CMTimeMapping)==4 &&
          offsetof(CMTimeMapping,source)==0 && offsetof(CMTimeMapping,target)==48,"mapping layout");

CMTime (*mx_time_sum_signature)(CMTime,CMTime)=CMTimeAdd;
CMTime (*mx_time_scale_signature)(CMTime,int32_t,CMTimeRoundingMethod)=CMTimeConvertScale;
CMTimeRange (*mx_time_intersection_signature)(CMTimeRange,CMTimeRange)=CMTimeRangeGetIntersection;
CMTimeMapping (*mx_time_mapping_signature)(CMTimeRange,CMTimeRange)=CMTimeMappingMake;
const CMTimeMapping *mx_time_invalid_constant=&kCMTimeMappingInvalid;
