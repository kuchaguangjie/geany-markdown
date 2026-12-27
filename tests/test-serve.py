#!/usr/bin/env python3
"""Integration tests for `md2html --serve PORT` (loopback-only local server).
Runs a server, fetches root HTML, edits the input file, verifies updated HTML and
version endpoint, checks 404, port-occupied non-zero exit, invalid args exit 2,
and Ctrl+C (SIGINT) clean exit 0. Cleans up all child processes in finally blocks.
Prints a deterministic `SERVE CHECKS PASSED: N` line on success.
"""
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request

BIN = sys.argv[1] if len(sys.argv) > 1 else "./bin/md2html"


def free_port():
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def http_get(url):
    with urllib.request.urlopen(url, timeout=5) as resp:
        return resp.status, resp.read().decode("utf-8")


def main():
    checks = 0

    # Argument validation cases (no server left running on error)
    for args, expected_rc in [
        (["--serve"], 2),
        (["--serve", "abc"], 2),
        (["--serve", "0"], 2),
        (["--serve", "70000"], 2),
        (["--serve", str(free_port())], 2),  # missing input FILE
    ]:
        r = subprocess.run([BIN] + args, stdin=subprocess.DEVNULL,
                           capture_output=True, text=True, timeout=5)
        assert r.returncode == expected_rc, (args, r.returncode, r.stderr)
        checks += 1

    with tempfile.TemporaryDirectory(prefix="md-serve-test-") as d:
        md_path = os.path.join(d, "doc.md")
        log_path = os.path.join(d, "server.log")
        with open(md_path, "w", encoding="utf-8") as f:
            f.write("# First Heading\n\nHello First Version\n")

        port = free_port()
        logf = open(log_path, "w+", encoding="utf-8")
        proc = subprocess.Popen([BIN, "--serve", str(port), md_path,
                                 "--standalone", "--theme", "light"],
                                stdout=logf, stderr=subprocess.PIPE, text=True)
        try:
            address = f"http://127.0.0.1:{port}/"
            found_addr = False
            for _ in range(100):
                if proc.poll() is not None:
                    raise AssertionError(f"server exited early: rc={proc.returncode} err={proc.stderr.read()}")
                logf.flush()
                with open(log_path, encoding="utf-8") as lf:
                    log_content = lf.read()
                if address in log_content:
                    found_addr = True
                    break
                time.sleep(0.05)
            assert found_addr, "startup address line not printed"
            checks += 1

            st, body1 = http_get(address)
            assert st == 200 and "<!DOCTYPE html>" in body1 and "Hello First Version" in body1
            assert "/__md_version" in body1  # auto-reload polling script injected
            checks += 1

            _, v1 = http_get(address + "__md_version")
            v1 = v1.strip()
            assert len(v1) >= 16 and v1 != "unavailable"
            checks += 1

            # Edit file -> new request returns updated full HTML and new version
            with open(md_path, "w", encoding="utf-8") as f:
                f.write("# Second Heading\n\nUpdated Content Second\n")

            body2 = None
            for _ in range(30):
                _, b = http_get(address)
                if "Updated Content Second" in b:
                    body2 = b
                    break
                time.sleep(0.1)
            assert body2 is not None, "updated content not served after file edit"
            assert "Hello First Version" not in body2 and "<h1" in body2
            checks += 1

            _, v2 = http_get(address + "__md_version")
            assert v2.strip() != v1, "version token did not change on content change"
            checks += 1

            # 404 on unknown path and server stays healthy
            try:
                http_get(address + "missing-page")
                raise AssertionError("expected HTTP 404")
            except urllib.error.HTTPError as e:
                assert e.code == 404
            checks += 1
            st3, body3 = http_get(address)
            assert st3 == 200 and "Updated Content Second" in body3
            checks += 1

            # Port already occupied by our running server -> non-zero exit promptly
            r_occ = subprocess.run([BIN, "--serve", str(port), md_path],
                                   capture_output=True, text=True, timeout=5)
            assert r_occ.returncode != 0, "occupied port should exit non-zero"
            assert "bind" in r_occ.stderr.lower() or "address" in r_occ.stderr.lower()
            checks += 1

            # Ctrl+C (SIGINT) clean exit with status 0
            proc.send_signal(signal.SIGINT)
            rc = proc.wait(timeout=5)
            assert rc == 0, f"SIGINT expected exit 0, got {rc}"
            checks += 1
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait(timeout=5)
            try:
                proc.stderr.close()
            except Exception:
                pass
            logf.close()

    print(f"SERVE CHECKS PASSED: {checks}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
