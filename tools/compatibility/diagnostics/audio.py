"""Opt-in measurements of WAV samples and callback timestamps.

These functions analyze supplied evidence, not the audio hardware. They assign no
timing pass threshold and do not infer underruns or end-to-end latency. Integer
rail samples can suggest clipping but cannot establish that clipping occurred.

WAV: little-endian RIFF, integer PCM 8/16/24/32, IEEE float32, and their
WAVEFORMATEXTENSIBLE forms when all container bits are valid. Integer PCM accepts
the conventional 16-byte format header. Non-extensible IEEE float requires the
complete 18-byte WAVEFORMATEX header with cbSize=0. Compressed audio, RF64, RIFX
and reduced-valid-bit containers are explicitly unsupported.

Public format contracts (implementation and tests are original):
https://learn.microsoft.com/en-us/windows/win32/xaudio2/resource-interchange-file-format--riff-
https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatex
https://learn.microsoft.com/en-us/windows/win32/api/mmreg/ns-mmreg-waveformatextensible
https://learn.microsoft.com/en-us/windows/win32/medfound/mf-mt-audio-bits-per-sample-attribute
Timestamp differences use integer nanoseconds, as described for monotonic_ns:
https://docs.python.org/3/library/time.html#time.monotonic_ns
"""

from __future__ import annotations

from dataclasses import dataclass
import math
from pathlib import Path
import statistics
import struct
from typing import Iterable, Iterator


class AudioAnalysisError(ValueError):
    """Unsupported or malformed input; no measurement was fabricated."""


@dataclass(frozen=True)
class _Wave:
    path: Path
    encoding: str
    channels: int
    sample_rate: int
    bits: int
    block_align: int
    data_offset: int
    data_bytes: int
    trailing_bytes: int

    @property
    def frames(self) -> int:
        return self.data_bytes // self.block_align


def _read_wave(path: str | Path) -> _Wave:
    path = Path(path)
    with path.open("rb") as source:
        source.seek(0, 2)
        file_size = source.tell()
        source.seek(0)
        header = source.read(12)
        if len(header) != 12 or header[:4] != b"RIFF" or header[8:] != b"WAVE":
            raise AudioAnalysisError("expected a little-endian RIFF/WAVE file")
        riff_end = 8 + struct.unpack_from("<I", header, 4)[0]
        if riff_end < 12 or riff_end > file_size:
            raise AudioAnalysisError("RIFF length is outside the file")
        fmt = None
        fmt_size = 0
        data = None
        offset = 12
        while offset < riff_end:
            if riff_end - offset < 8:
                raise AudioAnalysisError("truncated RIFF chunk header")
            source.seek(offset)
            chunk_id, size = struct.unpack("<4sI", source.read(8))
            payload = offset + 8
            end = payload + size
            next_offset = end + (size & 1)
            if next_offset > riff_end:
                raise AudioAnalysisError("chunk length or padding exceeds RIFF length")
            if chunk_id == b"fmt ":
                if fmt is not None:
                    raise AudioAnalysisError("multiple format chunks are unsupported")
                fmt = source.read(min(size, 40))
                fmt_size = size
            elif chunk_id == b"data":
                if data is not None:
                    raise AudioAnalysisError("multiple data chunks are unsupported")
                data = (payload, size)
            offset = next_offset
        if fmt is None or len(fmt) < 16 or data is None:
            raise AudioAnalysisError("WAV requires a complete fmt chunk and a data chunk")
        tag, channels, rate, byte_rate, align, bits = struct.unpack_from("<HHIIHH", fmt)
        if tag == 3:
            if len(fmt) < 18:
                raise AudioAnalysisError("IEEE float WAV requires a complete WAVEFORMATEX header")
            if struct.unpack_from("<H", fmt, 16)[0] != 0:
                raise AudioAnalysisError("IEEE float WAV requires cbSize=0")
        if tag == 0xFFFE:
            if len(fmt) < 40:
                raise AudioAnalysisError("truncated extensible format")
            extra, valid_bits, channel_mask = struct.unpack_from("<HHI", fmt, 16)
            if extra < 22 or 18 + extra > fmt_size:
                raise AudioAnalysisError("invalid extensible format length")
            # Public subtype GUIDs encode the format tag in their first DWORD.
            if fmt[28:40] != bytes.fromhex("00001000800000aa00389b71"):
                raise AudioAnalysisError("unsupported WAV subtype GUID")
            tag = struct.unpack_from("<I", fmt, 24)[0]
            if valid_bits != bits:
                raise AudioAnalysisError("reduced-valid-bit PCM is unsupported")
            if channel_mask and channel_mask.bit_count() != channels:
                raise AudioAnalysisError("channel mask does not match channel count")
        if tag == 1 and bits in (8, 16, 24, 32):
            encoding = "integer_pcm"
        elif tag == 3 and bits == 32:
            encoding = "ieee_float"
        else:
            raise AudioAnalysisError(f"unsupported WAV encoding tag={tag}, bits={bits}")
        if not channels or not rate:
            raise AudioAnalysisError("channel count and sample rate must be positive")
        if align != channels * (bits // 8) or byte_rate != rate * align:
            raise AudioAnalysisError("inconsistent WAV frame alignment or byte rate")
        if data[1] % align:
            raise AudioAnalysisError("data chunk contains a partial audio frame")
        return _Wave(path, encoding, channels, rate, bits, align,
                     data[0], data[1], file_size - riff_end)


def _frames(wav: _Wave) -> Iterator[tuple[int, tuple[float, ...], tuple[bool, ...]]]:
    width = wav.bits // 8
    scale = 1 << (wav.bits - 1)
    index = 0
    with wav.path.open("rb") as source:
        source.seek(wav.data_offset)
        remaining = wav.frames
        while remaining:
            count = min(4096, remaining)
            block = source.read(count * wav.block_align)
            if len(block) != count * wav.block_align:
                raise AudioAnalysisError("audio data was truncated while reading")
            for frame in range(count):
                values, rails = [], []
                start = frame * wav.block_align
                for channel in range(wav.channels):
                    at = start + channel * width
                    if wav.encoding == "ieee_float":
                        value = struct.unpack_from("<f", block, at)[0]
                        rail = abs(value) == 1.0
                    else:
                        raw = int.from_bytes(block[at:at + width], "little", signed=width != 1)
                        if width == 1:
                            raw -= scale
                        value = raw / scale
                        rail = raw in (-scale, scale - 1)
                    values.append(value)
                    rails.append(rail)
                yield index, tuple(values), tuple(rails)
                index += 1
            remaining -= count


def _finite_number(value: object, name: str, *, positive: bool = False) -> float:
    if isinstance(value, bool):
        raise AudioAnalysisError(f"{name} must be a finite number")
    try:
        result = float(value)
    except (TypeError, ValueError, OverflowError) as error:
        raise AudioAnalysisError(f"{name} must be a finite number") from error
    if not math.isfinite(result) or (positive and result <= 0):
        raise AudioAnalysisError(f"{name} must be {'positive and ' if positive else ''}finite")
    return result


def _solve_tone(sums: dict) -> tuple[float, float, float] | None:
    """Fit x = a*sin(w*t) + b*cos(w*t) + dc, with scaled pivot checks."""
    if sums["count"] < 3:
        return None
    matrix = [
        [sums["ss"], sums["sc"], sums["s"], sums["xs"]],
        [sums["sc"], sums["cc"], sums["c"], sums["xc"]],
        [sums["s"], sums["c"], sums["count"], sums["sum"]],
    ]
    # This guards numerical singularity, not audio quality or a pass criterion.
    precision = 16 * math.ulp(float(sums["count"]))
    for column in range(3):
        pivot = max(range(column, 3), key=lambda row: abs(matrix[row][column]))
        if abs(matrix[pivot][column]) <= precision:
            return None
        matrix[column], matrix[pivot] = matrix[pivot], matrix[column]
        divisor = matrix[column][column]
        matrix[column] = [value / divisor for value in matrix[column]]
        for row in range(3):
            if row != column:
                factor = matrix[row][column]
                matrix[row] = [a - factor * b for a, b in zip(matrix[row], matrix[column])]
    result = tuple(matrix[row][3] for row in range(3))
    return result if all(math.isfinite(value) for value in result) else None


def _tone_report(wav: _Wave, frequency: float, sums: list[dict]) -> list[dict]:
    fits = [_solve_tone(channel) for channel in sums]
    residuals = [0.0] * wav.channels
    first_crossing = [None] * wav.channels
    last_crossing = [None] * wav.channels
    crossings = [0] * wav.channels
    previous = [None] * wav.channels
    omega = 2 * math.pi * frequency / wav.sample_rate
    for index, values, _ in _frames(wav):
        sine, cosine = math.sin(omega * index), math.cos(omega * index)
        for channel, (value, fit) in enumerate(zip(values, fits)):
            if fit is None or not math.isfinite(value):
                previous[channel] = None
                continue
            a, b, dc = fit
            error = value - (a * sine + b * cosine + dc)
            residuals[channel] += error * error
            centered = value - dc
            old = previous[channel]
            if old is not None and old <= 0 < centered:
                crossing = index - 1 + (-old) / (centered - old)
                if first_crossing[channel] is None:
                    first_crossing[channel] = crossing
                last_crossing[channel] = crossing
                crossings[channel] += 1
            previous[channel] = centered
    reports = []
    for channel, fit in enumerate(fits):
        if fit is None:
            reports.append({"status": "insufficient_or_singular_samples"})
            continue
        a, b, dc = fit
        estimate = None
        # Missing samples may hide whole crossings; do not turn a partial count
        # into an apparently measured frequency over the full time span.
        if crossings[channel] >= 2 and sums[channel]["count"] == wav.frames:
            span = last_crossing[channel] - first_crossing[channel]
            if span > 0:
                estimate = (crossings[channel] - 1) * wav.sample_rate / span
        reports.append({
            "status": "measured",
            "reference_hz": frequency,
            "fitted_peak_amplitude": math.hypot(a, b),
            "fitted_phase_radians": math.atan2(b, a),
            "fitted_dc": dc,
            "residual_rms": math.sqrt(residuals[channel] / sums[channel]["count"]),
            "rising_crossings": crossings[channel],
            "zero_crossing_estimate_hz": estimate,
            "frequency_error_hz": None if estimate is None else estimate - frequency,
        })
    return reports


def _reference_report(actual: _Wave, reference_path: str | Path) -> dict:
    reference = _read_wave(reference_path)
    if (actual.sample_rate, actual.channels, actual.frames) != (
            reference.sample_rate, reference.channels, reference.frames):
        raise AudioAnalysisError("reference must have matching sample rate, channels and frame count")
    sums = [{"count": 0, "nonfinite_pairs": 0, "square": 0.0, "sum": 0.0,
             "max": 0.0, "max_step": 0.0, "pairs": 0, "previous": None} for _ in range(actual.channels)]
    for (_, values, _), (_, expected, _) in zip(_frames(actual), _frames(reference)):
        for value, want, total in zip(values, expected, sums):
            if not math.isfinite(value) or not math.isfinite(want):
                total["nonfinite_pairs"] += 1
                total["previous"] = None
                continue
            error = value - want
            total["count"] += 1
            total["sum"] += error
            total["square"] += error * error
            total["max"] = max(total["max"], abs(error))
            if total["previous"] is not None:
                total["pairs"] += 1
                total["max_step"] = max(total["max_step"], abs(error - total["previous"]))
            total["previous"] = error
    return {
        "path": str(reference.path),
        "alignment": "frame_zero_to_frame_zero_without_resynchronization",
        "channels": [{
            "finite_pairs": total["count"],
            "nonfinite_pairs": total["nonfinite_pairs"],
            "adjacent_finite_pairs": total["pairs"],
            "rms_error": math.sqrt(total["square"] / total["count"]) if total["count"] else None,
            "mean_error": total["sum"] / total["count"] if total["count"] else None,
            "max_abs_error": total["max"] if total["count"] else None,
            "max_abs_adjacent_error_step": total["max_step"] if total["pairs"] else None,
        } for total in sums],
    }


def analyze_wav(path: str | Path, *, expected_tone_hz: float | None = None,
                reference_path: str | Path | None = None,
                max_step: float | None = None) -> dict:
    """Measure normalized channel samples without declaring audio compatibility.

    ``max_step`` is an optional caller-supplied adjacent-sample magnitude limit.
    No continuity threshold is invented when it is absent. Tone fitting assumes
    one stationary sinusoid plus DC; zero-crossing frequency is only meaningful
    for that signal. A reference is compared at matching sample indices, with no
    delay compensation or resampling. Files are streamed in bounded blocks.
    """
    wav = _read_wave(path)
    if max_step is not None:
        max_step = _finite_number(max_step, "max_step")
        if max_step < 0:
            raise AudioAnalysisError("max_step must be nonnegative")
    if expected_tone_hz is not None:
        expected_tone_hz = _finite_number(expected_tone_hz, "expected_tone_hz", positive=True)
        if expected_tone_hz >= wav.sample_rate / 2:
            raise AudioAnalysisError("expected tone must be below the Nyquist frequency")
    sums = [{
        "count": 0, "nonfinite": 0, "nan": 0, "infinity": 0, "zeros": 0,
        "rails": 0, "outside": 0, "sum": 0.0, "square": 0.0, "peak": 0.0,
        "previous": None, "pairs": 0, "max_step": 0.0, "max_step_frame": None,
        "steps_over_limit": 0, "s": 0.0, "c": 0.0, "ss": 0.0, "cc": 0.0,
        "sc": 0.0, "xs": 0.0, "xc": 0.0,
    } for _ in range(wav.channels)]
    omega = 2 * math.pi * expected_tone_hz / wav.sample_rate if expected_tone_hz else None
    for index, values, rails in _frames(wav):
        sine, cosine = (math.sin(omega * index), math.cos(omega * index)) if omega else (0, 0)
        for value, rail, total in zip(values, rails, sums):
            if not math.isfinite(value):
                total["nonfinite"] += 1
                total["nan" if math.isnan(value) else "infinity"] += 1
                total["previous"] = None
                continue
            total["count"] += 1
            total["sum"] += value
            total["square"] += value * value
            total["peak"] = max(total["peak"], abs(value))
            total["zeros"] += value == 0
            total["rails"] += rail
            total["outside"] += abs(value) > 1
            if total["previous"] is not None:
                step = abs(value - total["previous"])
                total["pairs"] += 1
                if total["max_step_frame"] is None or step > total["max_step"]:
                    total["max_step"] = step
                    total["max_step_frame"] = index
                if max_step is not None and step > max_step:
                    total["steps_over_limit"] += 1
            total["previous"] = value
            if omega:
                for key, increment in (("s", sine), ("c", cosine), ("ss", sine * sine),
                                       ("cc", cosine * cosine), ("sc", sine * cosine),
                                       ("xs", value * sine), ("xc", value * cosine)):
                    total[key] += increment
    report = {
        "schema_version": 1,
        "kind": "wav_analysis",
        "measurement_domain": "file_samples",
        "source": str(wav.path),
        "format": {"encoding": wav.encoding, "bits_per_sample": wav.bits,
                   "channels": wav.channels, "sample_rate_hz": wav.sample_rate,
                   "frames": wav.frames, "duration_seconds": wav.frames / wav.sample_rate,
                   "data_bytes": wav.data_bytes, "trailing_bytes_outside_riff": wav.trailing_bytes},
        "channels": [],
        "interpretation": {
            "amplitude_units": "normalized_full_scale",
            "rail_samples_prove_clipping": False,
            "continuity_limit": max_step,
            "hardware_latency_measured": False,
            "tone_estimator": "least_squares_sine_cosine_dc_and_interpolated_rising_crossings",
        },
    }
    for index, total in enumerate(sums):
        count = total["count"]
        report["channels"].append({
            "channel": index,
            "finite_samples": count,
            "nonfinite_samples": total["nonfinite"],
            "nan_samples": total["nan"],
            "infinite_samples": total["infinity"],
            "zero_samples": total["zeros"],
            "digital_silence": total["zeros"] == wav.frames if wav.frames else None,
            "full_scale_samples": total["rails"],
            "outside_nominal_range_samples": total["outside"],
            "peak_abs": total["peak"] if count else None,
            "rms": math.sqrt(total["square"] / count) if count else None,
            "dc": total["sum"] / count if count else None,
            "adjacent_finite_pairs": total["pairs"],
            "max_abs_step": total["max_step"] if total["pairs"] else None,
            "max_abs_step_frame": total["max_step_frame"],
            "steps_over_limit": total["steps_over_limit"] if max_step is not None else None,
        })
    if expected_tone_hz is not None:
        for channel, tone in zip(report["channels"], _tone_report(wav, expected_tone_hz, sums)):
            channel["tone"] = tone
    if reference_path is not None:
        report["reference_comparison"] = _reference_report(wav, reference_path)
    return report


def _summary(values: list[int | float]) -> dict:
    if not values:
        return {"count": 0, "min": None, "max": None, "mean": None,
                "median": None, "p95": None, "population_stddev": None}
    ordered = sorted(values)
    position = (len(ordered) - 1) * 0.95
    low = math.floor(position)
    high = math.ceil(position)
    try:
        summary = {
            "count": len(values), "min": ordered[0], "max": ordered[-1],
            "mean": statistics.fmean(values), "median": statistics.median(values),
            "p95": ordered[low] + (ordered[high] - ordered[low]) * (position - low),
            "population_stddev": statistics.pstdev(values),
        }
        if any(isinstance(value, float) and not math.isfinite(value) for value in summary.values()):
            raise OverflowError
        return summary
    except (OverflowError, ValueError) as error:
        raise AudioAnalysisError("timing values exceed finite numeric reporting range") from error


def analyze_callbacks(timestamps_ns: Iterable[int], *, frame_counts: Iterable[int] | None = None,
                      sample_rate: float | None = None,
                      requested_buffer_frames: int | None = None) -> dict:
    """Summarize callback arrival times from one monotonic clock, in nanoseconds.

    There must be exactly N-1 frame counts for N timestamps: frame_counts[i]
    describes the frames supplied by callback i, before the interval ending at
    callback i+1. The final callback has no following interval and is excluded.
    Requested buffer size is never substituted for an observed frame count.
    Non-increasing timestamps are retained as observations, not silently sorted.
    """
    timestamps = list(timestamps_ns)
    if any(isinstance(value, bool) or not isinstance(value, int) or value < 0 for value in timestamps):
        raise AudioAnalysisError("timestamps_ns must contain nonnegative integers")
    if sample_rate is not None:
        sample_rate = _finite_number(sample_rate, "sample_rate", positive=True)
    if requested_buffer_frames is not None and (
            isinstance(requested_buffer_frames, bool) or not isinstance(requested_buffer_frames, int)
            or requested_buffer_frames <= 0):
        raise AudioAnalysisError("requested_buffer_frames must be a positive integer")
    intervals = [end - start for start, end in zip(timestamps, timestamps[1:])]
    counts = None if frame_counts is None else list(frame_counts)
    if counts is not None:
        if len(counts) != len(intervals):
            raise AudioAnalysisError("frame_counts must have one value per preceding callback interval (N-1)")
        if any(isinstance(value, bool) or not isinstance(value, int) or value < 0 for value in counts):
            raise AudioAnalysisError("frame_counts must contain nonnegative integers")
    nominal_period = None
    if requested_buffer_frames is not None and sample_rate is not None:
        try:
            nominal_period = requested_buffer_frames * 1e9 / sample_rate
        except OverflowError as error:
            raise AudioAnalysisError("requested period exceeds finite numeric reporting range") from error
        if not math.isfinite(nominal_period):
            raise AudioAnalysisError("requested period exceeds finite numeric reporting range")
    report = {
        "schema_version": 1,
        "kind": "callback_timing_analysis",
        "measurement_domain": "callback_arrival_timestamps",
        "requested": {"sample_rate_hz": sample_rate, "buffer_frames": requested_buffer_frames,
                      "nominal_period_ns": nominal_period},
        "observed": {
            "callback_count": len(timestamps),
            "elapsed_ns": timestamps[-1] - timestamps[0] if timestamps else None,
            "interval_ns": _summary(intervals),
            "non_increasing_interval_indices": [i for i, interval in enumerate(intervals) if interval <= 0],
        },
        "interpretation": {
            "timestamp_unit": "nanoseconds_from_one_monotonic_clock",
            "frame_counts": "callback_i_frames_for_interval_i_to_i_plus_1",
            "percentile_method": "linear_interpolation_at_rank_p_times_count_minus_1",
            "hardware_latency_measured": False,
            "underruns_inferred": False,
        },
    }
    if nominal_period is not None:
        report["observed"]["difference_from_requested_period_ns"] = _summary(
            [interval - nominal_period for interval in intervals])
    if counts is not None:
        report["observed"]["frames_per_interval"] = _summary(counts)
        elapsed = timestamps[-1] - timestamps[0] if timestamps else 0
        effective_rate = None
        if intervals and all(interval > 0 for interval in intervals):
            try:
                effective_rate = sum(counts) * 1e9 / elapsed
            except OverflowError as error:
                raise AudioAnalysisError("observed frame rate exceeds finite numeric reporting range") from error
            if not math.isfinite(effective_rate):
                raise AudioAnalysisError("observed frame rate exceeds finite numeric reporting range")
        report["observed"]["effective_frame_rate_hz"] = effective_rate
        if sample_rate is not None:
            try:
                differences = [interval - count * 1e9 / sample_rate for interval, count in zip(intervals, counts)]
            except OverflowError as error:
                raise AudioAnalysisError("frame duration exceeds finite numeric reporting range") from error
            if not all(math.isfinite(value) for value in differences):
                raise AudioAnalysisError("frame duration exceeds finite numeric reporting range")
            report["observed"]["difference_from_supplied_frame_duration_ns"] = _summary(differences)
    return report
