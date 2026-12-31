import os
import sys


def main():
    with open("../site1/index.html", "rb") as f:
        size = len(f.read())

    out = sys.stdout.buffer

    out.write(b"Content-Type: text/plain; charset=utf-8\r\n\r\n")

    for key in (
        "REQUEST_METHOD",
        "SCRIPT_NAME",
        "PATH_INFO",
        "QUERY_STRING",
        "CONTENT_LENGTH",
    ):
        out.write(
            key.encode() + b"="
            + os.environb.get(key.encode(), b"") + b"\n"
        )

    out.write(b"INDEX_BYTES=%d\n" % size)
    out.write(b"BODY=" + sys.stdin.buffer.read())


if __name__ == "__main__":
    main()