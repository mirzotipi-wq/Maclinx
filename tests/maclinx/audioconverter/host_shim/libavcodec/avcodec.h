#pragma once
// Declaration-only host adapter. No FFmpeg operation or AudioConverter object
// layout is exercised by the selection-entry-point test.
typedef struct AVCodecContext AVCodecContext;
typedef struct AVCodec AVCodec;
typedef struct AVFrame AVFrame;
enum AVCodecID { AV_CODEC_ID_NONE };
enum AVSampleFormat { AV_SAMPLE_FMT_NONE = -1 };
typedef struct AVPacket { unsigned char unused; } AVPacket;
