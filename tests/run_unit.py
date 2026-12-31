"""Run all C++98 unit tests from any working directory."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sanitize", action="store_true", help="Enable ASan and UBSan")
    args = parser.parse_args()
    os.chdir(ROOT)
    os.environ["PWD"] = str(ROOT)
    compiler = [os.environ.get("CXX", "c++"), "-std=c++98", "-Wall", "-Wextra",
                "-Werror", "-pedantic-errors", "-Iinclude"]
    if args.sanitize:
        compiler.extend(["-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])
        os.environ["UBSAN_OPTIONS"] = "halt_on_error=1"

    tests = sorted(Path("tests/unit").glob("*_test.cpp"))
    if not tests:
        parser.error("No unit tests found")
    with tempfile.TemporaryDirectory(prefix="webserv-build-") as temp:
        objects = []
        for module in ("common", "config", "http"):
            for source in sorted((Path("src") / module).glob("*.cpp")):
                obj = str(Path(temp) / (module + "_" + source.stem + ".o"))
                subprocess.run(compiler + ["-c", str(source), "-o", obj], check=True)
                objects.append(obj)

        for test in tests:
            print("Running", test.name, flush=True)
            binary = str(Path(temp) / test.stem)
            subprocess.run(compiler + [str(test), *objects, "-o", binary], check=True)
            subprocess.run([binary], check=True)
    print("All", len(tests), "unit test suites passed")


if __name__ == "__main__":
    main()
