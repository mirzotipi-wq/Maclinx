"""Original generated PCM and timing tests; no proprietary media fixtures."""

import importlib.util
import json
import math
from pathlib import Path
import struct
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[3]
MODULE_PATH = ROOT / "tools/compatibility/diagnostics/audio.py"
SPEC = importlib.util.spec_from_file_location("maclinx_audio_diagnostics", MODULE_PATH)
audio = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = audio
SPEC.loader.exec_module(audio)


def chunk(kind, payload):
    return kind + struct.pack("<I", len(payload)) + payload + b"\0" * (len(payload) & 1)


def wave_bytes(frames, *, bits=16, rate=48000, channels=1, tag=1, extensible=False, extra=b""):
    width = bits // 8
    align = width * channels
    fmt = struct.pack("<HHIIHH", 0xFFFE if extensible else tag, channels, rate,
                      rate * align, align, bits)
    if extensible:
        fmt += struct.pack("<HHII", 22, bits, 0, tag) + bytes.fromhex("00001000800000aa00389b71")
    elif tag == 3:
        fmt += struct.pack("<H", 0)
    data = bytearray()
    for frame in frames:
        for value in frame:
            if tag == 3:
                data.extend(struct.pack("<f", value))
            elif width == 1:
                data.append(value + 128)
            else:
                data.extend(value.to_bytes(width, "little", signed=True))
    payload = b"WAVE" + extra + chunk(b"fmt ", fmt) + chunk(b"data", data)
    return b"RIFF" + struct.pack("<I", len(payload)) + payload


class WavMeasurements(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)

    def write(self, content, name="input.wav"):
        path = Path(self.directory.name) / name
        path.write_bytes(content)
        return path

    def test_signed_unsigned_integer_widths_and_rails(self):
        for bits in (8, 16, 24, 32):
            with self.subTest(bits=bits):
                scale = 1 << (bits - 1)
                path = self.write(wave_bytes([(-scale,), (0,), (scale - 1,)], bits=bits))
                result = audio.analyze_wav(path)
                channel = result["channels"][0]
                self.assertEqual(result["format"]["frames"], 3)
                self.assertEqual(channel["full_scale_samples"], 2)
                self.assertEqual(channel["zero_samples"], 1)
                self.assertEqual(channel["nonfinite_samples"], 0)
                self.assertEqual(channel["peak_abs"], 1)
                self.assertAlmostEqual(channel["dc"], -1 / scale / 3)
                self.assertFalse(channel["digital_silence"])
                json.dumps(result, allow_nan=False)

    def test_original_sine_amplitude_frequency_and_channels(self):
        rate, frequency, count = 48000, 1000, 4800
        frames = [(round(16384 * math.sin(2 * math.pi * frequency * n / rate)), 0) for n in range(count)]
        path = self.write(wave_bytes(frames, channels=2, rate=rate))
        result = audio.analyze_wav(path, expected_tone_hz=frequency)
        left, right = result["channels"]
        self.assertAlmostEqual(left["rms"], 0.5 / math.sqrt(2), delta=1 / 32768)
        self.assertAlmostEqual(left["tone"]["fitted_peak_amplitude"], 0.5, delta=1 / 32768)
        self.assertAlmostEqual(left["tone"]["frequency_error_hz"], 0, places=8)
        self.assertLess(left["tone"]["residual_rms"], 1 / 32768)
        self.assertTrue(right["digital_silence"])
        self.assertEqual(right["tone"]["rising_crossings"], 0)
        self.assertIsNone(right["tone"]["zero_crossing_estimate_hz"])
        self.assertNotIn("passed", result)

    def test_wrong_tone_is_measured_without_automatic_pass(self):
        frames = [(round(12000 * math.sin(2 * math.pi * 1200 * n / 48000)),) for n in range(4800)]
        result = audio.analyze_wav(self.write(wave_bytes(frames)), expected_tone_hz=1000)
        tone = result["channels"][0]["tone"]
        self.assertAlmostEqual(tone["frequency_error_hz"], 200, places=6)
        self.assertGreater(tone["residual_rms"], 0.2)

    def test_ramp_continuity_and_explicit_threshold(self):
        frames = [(value,) for value in (0, 128, 256, 384, 4096, 4224)]
        path = self.write(wave_bytes(frames))
        no_limit = audio.analyze_wav(path)["channels"][0]
        self.assertIsNone(no_limit["steps_over_limit"])
        channel = audio.analyze_wav(path, max_step=0.01)["channels"][0]
        self.assertEqual(channel["adjacent_finite_pairs"], 5)
        self.assertEqual(channel["steps_over_limit"], 1)
        self.assertEqual(channel["max_abs_step_frame"], 4)
        self.assertEqual(channel["max_abs_step"], (4096 - 384) / 32768)

    def test_reference_exposes_corrupted_sample_and_continuity(self):
        original = [(100 * n,) for n in range(100)]
        changed = original.copy()
        changed[35] = (original[35][0] + 8192,)
        reference = self.write(wave_bytes(original), "reference.wav")
        actual = self.write(wave_bytes(changed))
        comparison = audio.analyze_wav(actual, reference_path=reference)["reference_comparison"]["channels"][0]
        self.assertEqual(comparison["finite_pairs"], 100)
        self.assertEqual(comparison["max_abs_error"], 0.25)
        self.assertAlmostEqual(comparison["rms_error"], 0.025)
        self.assertEqual(comparison["max_abs_adjacent_error_step"], 0.25)

    def test_float_nonfinite_and_nominal_range_are_counted(self):
        values = [(0.0,), (float("nan"),), (float("inf"),), (-float("inf"),), (1.5,), (-1.0,)]
        result = audio.analyze_wav(self.write(wave_bytes(values, bits=32, tag=3)), expected_tone_hz=1000)
        channel = result["channels"][0]
        self.assertEqual(channel["nan_samples"], 1)
        self.assertEqual(channel["infinite_samples"], 2)
        self.assertEqual(channel["finite_samples"], 3)
        self.assertEqual(channel["adjacent_finite_pairs"], 1)
        self.assertEqual(channel["outside_nominal_range_samples"], 1)
        self.assertEqual(channel["full_scale_samples"], 1)
        self.assertFalse(channel["digital_silence"])
        json.dumps(result, allow_nan=False)

    def test_empty_audio_is_not_reported_as_silence_or_tone(self):
        result = audio.analyze_wav(self.write(wave_bytes([])), expected_tone_hz=1000)
        channel = result["channels"][0]
        self.assertEqual(result["format"]["frames"], 0)
        self.assertIsNone(channel["rms"])
        self.assertIsNone(channel["digital_silence"])
        self.assertEqual(channel["tone"]["status"], "insufficient_or_singular_samples")

    def test_extensible_pcm_and_unknown_padded_chunk(self):
        for bits in (24, 32):
            result = audio.analyze_wav(self.write(wave_bytes([(0,), (1024,)], bits=bits,
                                                              extensible=True, extra=chunk(b"JUNK", b"abc"))))
            self.assertEqual(result["format"]["bits_per_sample"], bits)
            self.assertEqual(result["channels"][0]["finite_samples"], 2)

    def test_reference_does_not_invent_adjacent_pairs(self):
        path = self.write(wave_bytes([(20,)]))
        comparison = audio.analyze_wav(path, reference_path=path)["reference_comparison"]["channels"][0]
        self.assertEqual(comparison["rms_error"], 0)
        self.assertEqual(comparison["adjacent_finite_pairs"], 0)
        self.assertIsNone(comparison["max_abs_adjacent_error_step"])

    def test_missing_float_samples_do_not_produce_a_frequency_estimate(self):
        frames = [(0.5 * math.sin(2 * math.pi * 1000 * n / 48000),) for n in range(480)]
        frames[100:160] = [(float("nan"),)] * 60
        result = audio.analyze_wav(self.write(wave_bytes(frames, tag=3, bits=32)), expected_tone_hz=1000)
        self.assertEqual(result["channels"][0]["nonfinite_samples"], 60)
        self.assertIsNone(result["channels"][0]["tone"]["zero_crossing_estimate_hz"])
        json.dumps(result, allow_nan=False)

    def test_rejects_duplicate_and_malformed_extensible_chunks(self):
        good = wave_bytes([(0,), (1,)], bits=24, extensible=True)
        cases = []
        bad = bytearray(good)
        struct.pack_into("<H", bad, 38, 20)  # Valid bits smaller than the container.
        cases.append(bytes(bad))
        bad = bytearray(good)
        bad[52] ^= 1  # Corrupt the public subtype GUID suffix.
        cases.append(bytes(bad))
        bad = bytearray(good)
        struct.pack_into("<H", bad, 36, 40)  # cbSize exceeds the format payload.
        cases.append(bytes(bad))
        extra_data = good[8:] + chunk(b"data", b"\0\0\0\0\0\0")
        cases.append(b"RIFF" + struct.pack("<I", len(extra_data)) + extra_data)
        for content in cases:
            with self.subTest(content=content):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_wav(self.write(content))

    def test_rejects_incomplete_float_format_header(self):
        fmt = struct.pack("<HHIIHHH", 3, 1, 48000, 192000, 4, 32, 0)
        for length in (16, 17):
            with self.subTest(length=length):
                payload = b"WAVE" + chunk(b"fmt ", fmt[:length]) + chunk(b"data", struct.pack("<f", 0.0))
                content = b"RIFF" + struct.pack("<I", len(payload)) + payload
                with self.assertRaisesRegex(audio.AudioAnalysisError, "complete WAVEFORMATEX header"):
                    audio.analyze_wav(self.write(content))

    def test_rejects_nonzero_float_extension_size(self):
        fmt = struct.pack("<HHIIHHH", 3, 1, 48000, 192000, 4, 32, 65535)
        payload = b"WAVE" + chunk(b"fmt ", fmt) + chunk(b"data", struct.pack("<f", 0.0))
        content = b"RIFF" + struct.pack("<I", len(payload)) + payload
        with self.assertRaisesRegex(audio.AudioAnalysisError, "cbSize=0"):
            audio.analyze_wav(self.write(content))

    def test_reference_metadata_must_match(self):
        actual = self.write(wave_bytes([(0,), (1,)]))
        for content in (wave_bytes([(0,)]), wave_bytes([(0,), (1,)], rate=44100),
                        wave_bytes([(0, 0), (1, 1)], channels=2)):
            with self.subTest(content=content):
                reference = self.write(content, "reference.wav")
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_wav(actual, reference_path=reference)

    def test_malformed_headers_lengths_and_alignment(self):
        good = wave_bytes([(0,), (1,)])
        cases = [b"", good[:8], b"RIFX" + good[4:], good[:-1]]
        bad_align = bytearray(good)
        struct.pack_into("<H", bad_align, 32, 1)
        cases.append(bytes(bad_align))
        bad_rate = bytearray(good)
        struct.pack_into("<I", bad_rate, 28, 7)
        cases.append(bytes(bad_rate))
        bad_size = bytearray(good)
        struct.pack_into("<I", bad_size, 40, 1000)
        cases.append(bytes(bad_size))
        partial = bytearray(good)
        struct.pack_into("<I", partial, 40, 3)
        cases.append(bytes(partial))
        for content in cases:
            with self.subTest(content=content):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_wav(self.write(content))

    def test_unsupported_format_and_invalid_parameters(self):
        bad = bytearray(wave_bytes([(0,), (1,)]))
        struct.pack_into("<H", bad, 20, 6)
        with self.assertRaises(audio.AudioAnalysisError):
            audio.analyze_wav(self.write(bad))
        path = self.write(wave_bytes([(0,), (1,)]))
        for options in ({"max_step": -1}, {"max_step": float("nan")},
                        {"expected_tone_hz": float("inf")}, {"expected_tone_hz": 0},
                        {"expected_tone_hz": 24000}):
            with self.subTest(options=options):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_wav(path, **options)


class CallbackMeasurements(unittest.TestCase):
    def test_measured_intervals_do_not_use_requested_frames(self):
        epoch = 2**60
        result = audio.analyze_callbacks([epoch, epoch + 1000000, epoch + 2200000, epoch + 3000000],
                                        sample_rate=48000, requested_buffer_frames=64)
        observed = result["observed"]
        self.assertEqual(observed["interval_ns"]["min"], 800000)
        self.assertEqual(observed["interval_ns"]["max"], 1200000)
        self.assertEqual(observed["interval_ns"]["mean"], 1000000)
        self.assertAlmostEqual(result["requested"]["nominal_period_ns"], 64e9 / 48000)
        self.assertNotIn("effective_frame_rate_hz", observed)
        self.assertFalse(result["interpretation"]["hardware_latency_measured"])
        self.assertFalse(result["interpretation"]["underruns_inferred"])

    def test_variable_frame_counts_correspond_to_previous_interval(self):
        result = audio.analyze_callbacks([0, 1000000, 3000000, 4000000], frame_counts=[48, 96, 48],
                                        sample_rate=48000, requested_buffer_frames=128)
        observed = result["observed"]
        self.assertEqual(observed["effective_frame_rate_hz"], 48000)
        self.assertEqual(observed["frames_per_interval"]["max"], 96)
        self.assertEqual(observed["difference_from_supplied_frame_duration_ns"]["max"], 0)
        self.assertNotEqual(observed["difference_from_requested_period_ns"]["max"], 0)

    def test_non_monotonic_timestamps_are_not_sorted_or_hidden(self):
        result = audio.analyze_callbacks([1000, 1000, 900, 1300], frame_counts=[1, 1, 1])
        self.assertEqual(result["observed"]["non_increasing_interval_indices"], [0, 1])
        self.assertEqual(result["observed"]["interval_ns"]["min"], -100)
        self.assertIsNone(result["observed"]["effective_frame_rate_hz"])
        json.dumps(result, allow_nan=False)

    def test_empty_and_single_callback_cannot_measure_an_interval(self):
        for timestamps in ([], [999]):
            result = audio.analyze_callbacks(timestamps, frame_counts=[])
            self.assertEqual(result["observed"]["interval_ns"]["count"], 0)
            self.assertIsNone(result["observed"]["interval_ns"]["mean"])
            self.assertIsNone(result["observed"]["effective_frame_rate_hz"])

    def test_rejects_count_mismatch_and_nonfinite_or_invalid_input(self):
        for counts in ([], [1, 2], [-1], [1.0], [True]):
            with self.subTest(counts=counts):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_callbacks([0, 100], frame_counts=counts)
        for timestamps in ([0, float("nan")], [0, 1.0], [0, -1], [True, 100]):
            with self.subTest(timestamps=timestamps):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_callbacks(timestamps)
        for options in ({"sample_rate": float("nan")}, {"sample_rate": 0},
                        {"requested_buffer_frames": 0}, {"requested_buffer_frames": True},
                        {"sample_rate": 1e-320, "requested_buffer_frames": 128}):
            with self.subTest(options=options):
                with self.assertRaises(audio.AudioAnalysisError):
                    audio.analyze_callbacks([0, 100], **options)


if __name__ == "__main__":
    unittest.main()
