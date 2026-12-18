"""Regression tests for benchmark accounting and cross-mode comparisons."""
from collections import Counter
from pathlib import Path
import io
import json
import subprocess
import sys
import tempfile
import unittest

from books import CHAPTER, CONTROL, OPF, book, changed, encrypted, pack

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import additional_samples
import batch_benchmark
import benchmark
import benchmark_table
import check_modes
import media_cases
import recheck
import compare

cli = Path(sys.argv.pop(1)).resolve()
library = Path(sys.argv.pop(1)).resolve()


class ToolingTest(unittest.TestCase):
    def test_media_checksum_changes_only_two_header_bytes(self):
        items = book()
        # Put the largest member in the middle of the directory.
        items[CHAPTER] = items[CHAPTER].replace("</body>", " " * 10000 + "</body>")
        original = pack(items)
        changed_bytes = media_cases.wrong_checksum(original)
        self.assertEqual(len(original), len(changed_bytes))
        self.assertEqual([a ^ b for a, b in zip(original, changed_bytes) if a != b], [1, 1])
        with self.assertRaisesRegex(ValueError, "original fixture"):
            media_cases.wrong_checksum(changed_bytes)

    def test_repeat_archives_count_once(self):
        with tempfile.TemporaryDirectory() as folder:
            a, b, c = [Path(folder) / f"{x}.epub" for x in "abc"]
            a.write_bytes(pack(book()))
            b.write_bytes(pack(book(False)))
            c.write_bytes(a.read_bytes())
            self.assertEqual(list(additional_samples.unique([a, b, c])), [a, b])

    def test_wrong_sample_revision_can_be_retried(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for folder in ("daisy/content", "pipeline", "readium"):
                (root / folder).mkdir(parents=True)
            for _ in range(2):
                result = subprocess.run([sys.executable, additional_samples.__file__, root / "daisy",
                                         root / "pipeline", root / "readium", root / "output"],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode, 2)
                self.assertIn("Check the three source revisions", result.stderr)
                self.assertFalse((root / "output").exists())

    def test_verdict_and_diagnostics_are_distinct(self):
        oracle, times = compare.parse_oracle([
            "1\tERROR:RSC-005,ERROR:RSC-005\n", "2\tWARNING:RSC-017\n", "3\t\n"
        ])
        self.assertEqual(times, [1, 2, 3])
        stats = compare.compare(oracle, [Counter(["ERROR:RSC-005"]), Counter(), Counter()])
        self.assertEqual(stats["same_verdict"], 3)
        self.assertEqual(stats["same_severity_and_id_set"], 2)
        self.assertEqual(stats["same_counts_by_severity_and_id"], 1)
        with self.assertRaises(ValueError):
            compare.parse_oracle(["-1\tException\n"])

    def test_only_share_code_differences(self):
        oracle, _ = compare.parse_oracle(["1\t\n", "2\tERROR:RSC-005,ERROR:RSC-005\n", "3\t\n"])
        found = compare.LintFindings({
            "checker": {"nFatal": 0, "nError": 1},
            "messages": [{"severity": "ERROR", "ID": "RSC-005", "message": "private text",
                          "locations": [{"path": "private.epub"}]}],
        })
        reports = [Counter(), found, found]
        self.assertNotIn("differences", compare.compare(oracle, reports))
        rows = compare.compare(oracle, reports, differences=True)["differences"]
        self.assertEqual([r["input_number"] for r in rows], [2, 3])
        self.assertEqual(rows[0]["missing"], {"ERROR:RSC-005": 1})
        self.assertEqual(rows[1]["extra"], {"ERROR:RSC-005": 1})
        self.assertFalse(rows[1]["reference_rejected"])
        self.assertTrue(rows[1]["checker_rejected"])
        self.assertNotIn("private", json.dumps(rows))

    def test_sampled_reports(self):
        sample = compare.LintFindings({
            "checker": {"nFatal": 1, "nError": 1, "messagesTruncated": True},
            "messages": [{"severity": "ERROR", "ID": "RSC-005"}],
        })
        stats = compare.compare([Counter(["ERROR:RSC-005"])], [sample], differences=True)
        self.assertEqual(stats["differences"], [dict(input_number=1, reference_rejected=True,
                                                    checker_rejected=True, truncated=True)])
        self.assertEqual(stats["truncated_reports"], 1)
        self.assertEqual(stats["same_verdict"], 1)
        self.assertEqual(stats["same_severity_and_id_set"], 0)
        self.assertEqual(stats["same_counts_by_severity_and_id"], 0)

    def test_gate_on_each_metric(self):
        rows = [{"epublint": [(2, 1, 0, 1), (1, 2, 0, 0), (20, 3, 0, 0)],
                 "epubveri": [(4, 4, 0, 2)]}]
        stats = benchmark.summarize(rows, [0])
        self.assertEqual(stats["wall_ms"]["epublint"]["median"], 2)
        self.assertEqual(stats["peak_rss_mib"]["epublint"]["median"], 2)
        self.assertEqual(stats["cpu_ms"]["epublint"]["median"], 0)
        self.assertNotIn("median_paired_ratio", stats["cpu_ms"])
        report = {"all": stats, "same_verdict": benchmark.summarize(rows, [0])}
        self.assertEqual(benchmark.check_gate(report), [])
        report["same_verdict"]["peak_rss_mib"]["epublint"]["p95"] = 4
        self.assertEqual(len(benchmark.check_gate(report)), 1)
        report["all"]["wall_ms"]["epublint"]["median"] = 5
        self.assertEqual(len(benchmark.check_gate(report)), 2)

    def test_three_way_benchmark(self):
        versions = dict(epublint="1", epubveri="2", epubcheck="3")

        def row(a, b, c):
            return dict(epublint=[(1, 2, a, 1)], epubveri=[(3, 4, b, 2)], epubcheck=[(5, 6, c, 3)])

        rows = [row(0, 0, 0), row(1, 1, 1), row(0, 0, 1), row(1, 0, 1)]
        report = benchmark.results(rows, versions, 1, 42)
        self.assertEqual(report["all"]["books"], 4)
        self.assertEqual(report["same_verdict"]["books"], 2)
        self.assertEqual(report["all_exit_zero"]["books"], 1)
        self.assertEqual(report["all"]["wall_ms"]["epublint_lower_vs_epubcheck"], 4)
        self.assertEqual(report["all"]["wall_ms"]["median_paired_ratio_vs_epubcheck"], 5)
        self.assertEqual(report["all"]["peak_rss_mib"]["ratio_of_medians"], 2)
        self.assertEqual(benchmark.check_gate(report), [])
        report["same_verdict"]["peak_rss_mib"]["epubcheck"]["median"] = 2
        self.assertIn("epubcheck", benchmark.check_gate(report)[0])
        rows[1]["epubcheck"].append((5, 6, 0, 3))
        with self.assertRaisesRegex(RuntimeError, "inconsistent"):
            benchmark.results(rows, versions, 2, 42)

    def test_three_way_table(self):
        rows = [{"epublint": [(1, 1, 0, 0), (5, 2, 0, 1)],
                 "epubcheck": [(80, 40, 1, 200), (90, 60, 1, 220)],
                 "epubveri": [(3, 2, 1, 2), (5, 4, 1, 2)]}]
        books = benchmark_table.medians(rows)
        csv = io.StringIO()
        benchmark_table.write_csv(books, csv)
        csv.seek(0)
        self.assertEqual(list(benchmark_table.read_csv(csv)), books)
        benchmark_table.verify(books, io.StringIO("1\tERROR:RSC-005\n"))
        with self.assertRaisesRegex(ValueError, "verdicts differ"):
            benchmark_table.verify(books, io.StringIO("1\tWARNING:RSC-005\n"))
        report = benchmark_table.table(benchmark.summarize(books, [0]))
        self.assertIn("3.000 | 85.000 | 4.000", report)
        rows[0]["epubcheck"][1] = (90, 60, 0, 220)
        with self.assertRaisesRegex(ValueError, "inconsistent"):
            benchmark_table.medians(rows)
        rows[0]["epubcheck"].pop()
        with self.assertRaisesRegex(ValueError, "Missing"):
            benchmark_table.medians(rows)

    def test_epubcheck_command(self):
        with tempfile.TemporaryDirectory() as folder:
            jar = Path(folder) / "my checker.jar"
            jar.touch()
            run, probe = benchmark.epubcheck(sys.executable, jar)
            self.assertEqual(run[-4:], ["-jar", str(jar.resolve()), "--json", "-"])
            self.assertEqual(probe, run[:-2] + ["--version"])

    def test_two_way_benchmark(self):
        report = benchmark.results([{"epublint": [(1, 2, 0, 1)], "epubveri": [(2, 3, 0, 2)]}],
                                   {"epublint": "1", "epubveri": "2"}, 1, 42)
        self.assertEqual(report["both_exit_zero"]["books"], 1)
        self.assertEqual(report["same_verdict"]["books"], 1)
        self.assertEqual(report["all"]["wall_ms"]["epublint_lower"], 1)

    def test_comparison_by_version(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / "sample.epub"
            extra = '<rootfile full-path="other.opf" media-type="application/oebps-package+xml"/>'
            mixed = changed(book(), CONTROL, "</rootfiles>", extra + "</rootfiles>")
            mixed["other.opf"] = book(False)[OPF]
            for expected, data in [("2.0", book(False)), ("3.0", book()), ("unclassified", mixed),
                                   ("unclassified", {**book(), CONTROL: "<bad>"}),
                                   ("unclassified", {**book(), OPF: "<package/>"})]:
                target.write_bytes(pack(data))
                self.assertEqual(compare.package_version(target), expected)
            target.write_bytes(b"truncated")
            self.assertEqual(compare.package_version(target), "unclassified")
        clean, broken = Counter(), Counter({"ERROR:RSC-005": 1})
        stats = compare.by_version([clean, clean, broken], [clean, broken, broken],
                                   ["2.0", "3.0", "3.0"])
        self.assertEqual(stats["2.0"]["same_verdict"], 1)
        self.assertEqual(stats["3.0"]["books"], 2)
        self.assertEqual(stats["3.0"]["false_positives"], 1)
        self.assertRaises(ValueError, compare.by_version, [clean], [clean], [])

    def test_compare_command_groups_versions_without_printing_paths(self):
        with tempfile.TemporaryDirectory() as folder:
            data = Path(folder)
            paths = [data / "private-2.epub", data / "private-3.epub"]
            for v3, path in enumerate(paths):
                path.write_bytes(pack(book(v3)))
            oracle = data / "references.tsv"
            oracle.write_text("1\t\n1\t\n", encoding="utf8")
            out = subprocess.check_output([sys.executable, compare.__file__, "--epublint", cli,
                                           "--by-version", "--oracle", oracle],
                                          input="".join(str(p) + "\n" for p in paths).encode("utf8"))
            groups = json.loads(out)["epublint"]["by_version"]
            self.assertEqual({v: item["same_verdict"] for v, item in groups.items()}, {"2.0": 1, "3.0": 1})
            self.assertNotIn(b"private", out)

    def test_cache_requires_known_complete_result(self):
        result = {"checker": {"nError": 0, "nFatal": 0, "nWarning": 0}, "messages": []}
        self.assertFalse(recheck.reusable(0, result))
        result.update(schemaVersion=1, validation={"status": 0, "complete": False})
        self.assertFalse(recheck.reusable(0, result))
        result["validation"]["complete"] = True
        self.assertTrue(recheck.reusable(0, result))
        self.assertFalse(recheck.reusable(2, result))
        result["schemaVersion"] = 2
        self.assertFalse(recheck.reusable(0, result))

    def test_restart_cache(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            src = root / "private-invented-title.epub"
            folder = root / "results"
            options = [sys.executable, str(Path(recheck.__file__)), "--cache-dir", str(folder)]
            path = folder / recheck.NAME

            subprocess.run([*options, "--clear"], check=True)
            self.assertFalse(folder.exists())

            def run(code, hit):
                result = subprocess.run([*options, "--library", library, src], capture_output=True)
                self.assertEqual(result.returncode, code, result.stderr[:200])
                if hit is not None:
                    self.assertEqual(json.loads(result.stdout)["reusedCleanResult"], hit)

            src.write_bytes(pack(book()))
            run(0, False)
            run(0, True)
            stored = path.read_bytes()
            self.assertEqual(len(stored), len(recheck.MARKER) + 64)
            self.assertNotIn(src.name.encode(), stored)
            src.write_bytes(pack(changed(book(), CHAPTER, 'id="start"', 'id="moved"')))
            run(1, False)
            run(1, False)
            self.assertEqual(stored, path.read_bytes())
            src.write_bytes(pack(encrypted()))
            run(0, False)
            run(0, False)
            self.assertEqual(stored, path.read_bytes())
            neighbor = folder / "notes"
            neighbor.write_text("keep")
            subprocess.run([*options, "--clear"], check=True)
            self.assertFalse(path.exists())
            self.assertTrue(neighbor.exists())
            path.write_bytes(b"unrelated file")
            run(2, None)
            self.assertEqual(path.read_bytes(), b"unrelated file")
            self.assertEqual(subprocess.run([*options, "--clear"], capture_output=True).returncode, 2)
            self.assertTrue(path.exists())
            path.write_bytes(recheck.MARKER + b"broken")
            path.chmod(0o600)
            subprocess.run([*options, "--clear"], check=True)
            self.assertFalse(path.exists())

    def test_batch_and_library(self):
        with tempfile.TemporaryDirectory() as temp:
            paths = []
            for n, data in enumerate([book(), changed(book(), CHAPTER, 'id="start"', 'id="different"'),
                                      book(False), book()]):
                path = Path(temp) / f"draft {n}.epub"
                path.write_bytes(pack(data))
                paths.append(str(path))
            lib = check_modes.Library(library)
            stats = check_modes.compare_modes(cli, lib, paths, jobs=1)
            times, failures = batch_benchmark.measure_native(lib, paths)
            self.assertEqual(failures, [False, True, False, False])
            self.assertEqual(len(times), 4)
            self.assertEqual(batch_benchmark.summarize([1000000, 3000000]),
                             {"median_ms": 2.0, "p95_ms": 3.0, "total_s": 0.004})
            self.assertEqual(stats["reports_compared"], 12)
            self.assertEqual(stats["repeated_books_with_hits"], 4)
            reports = compare.read_reports(cli, paths, False)
            self.assertEqual(list(map(compare.rejected, reports)), [False, True, False, False])


if __name__ == "__main__":
    unittest.main()
