"""Check field attribution and asynchronous enqueue/renderer boundaries."""
import csv
import importlib.util
import json
from pathlib import Path
import tempfile


def main():
    spec = importlib.util.spec_from_file_location("latency", Path(__file__).resolve().parents[1]/"tools/input_latency_analyze.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    with tempfile.TemporaryDirectory(prefix="sr-input-latency-") as directory:
        root = Path(directory)

        def write(name, fresh):
            prefix = root/(name+".json")
            prefix.write_text(json.dumps({"qpc_frequency": 1000, "fields": 3, "request_hash": 42}))
            records, presents = [], []
            for field in range(3):
                base = 100+field*20
                sample = base+(5 if fresh else 0)
                records.append({"field": field, "sample_begin_qpc": sample, "sample_qpc": sample,
                                "compute_begin_qpc": sample+1, "compute_end_qpc": sample+3,
                                "enqueue_begin_qpc": base+10, "enqueue_end_qpc": base+12,
                                "input_mask": field&1, "lateral_q8": field*100})
                # Renderer legitimately starts before the producer records the
                # enqueue call's return. Reverse file order to test ID joining.
                presents.append({"field": field, "begin_qpc": base+11, "return_qpc": base+14})
            for suffix, rows in ((".latency.csv", records), (".presents.csv", list(reversed(presents)))):
                with Path(str(prefix)+suffix).open("w", newline="") as stream:
                    writer = csv.DictWriter(stream, fieldnames=rows[0].keys())
                    writer.writeheader()
                    writer.writerows(rows)
            return prefix

        baseline, candidate = write("baseline", False), write("candidate", True)
        result = module.compare(baseline, candidate, discard=0)
        assert not result["emulated_differences"]
        assert not result["equivalence_metadata_complete"]
        assert "pcm_hash" in result["missing_equivalence_metadata"]["baseline"]
        assert "pcm_hash" in result["missing_equivalence_metadata"]["candidate"]
        assert result["compared_equivalence_metadata"] == ["fields", "request_hash"]
        assert result["baseline"]["metrics"]["sample_to_present_return"]["median_ms"] == 14
        assert result["candidate"]["metrics"]["sample_to_present_return"]["median_ms"] == 9
        assert result["candidate"]["metrics"]["enqueue_to_renderer"]["median_ms"] == 1
        assert result["candidate"]["matched_presents"] == 3
        assert module.analyze(candidate, discard=1)["matched_presents"] == 2
        file = Path(str(candidate)+".presents.csv")
        with file.open("a") as stream:
            stream.write("00,111,114\n")
        try:
            module.analyze(candidate, discard=0)
        except ValueError as error:
            assert "Duplicate" in str(error)
        else:
            raise AssertionError("Duplicate field IDs must not silently alter attribution")
    print("PASS field-ID join, latency deltas, asynchronous overlap and duplicate rejection")


if __name__ == "__main__":
    main()
