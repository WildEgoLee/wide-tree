"""Create a real wide directory with two expandable groups for qt_bench."""
import argparse
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("files", type=int)
    parser.add_argument("--split-groups", type=int, default=0)
    args = parser.parse_args()
    if args.files < 8:
        parser.error("at least eight entries are required")

    if not 0 <= args.split_groups <= args.files // 4:
        parser.error("split groups must be between zero and one quarter of files")

    root = args.directory
    root.mkdir()
    head = root / "a-group"
    tail = root / "z-group"
    head.mkdir()
    tail.mkdir()
    share = args.files // 4
    for index in range(args.split_groups):
        group = root / f"split-{index:09d}"
        group.mkdir()
        (group / "child").touch(exist_ok=False)
    for index in range(args.files - args.split_groups - 1):
        folder = head if index < share else tail if index < 2 * share else root
        (folder / f"entry-{index:09d}").touch(exist_ok=False)
    (tail / "target-needle").touch(exist_ok=False)


if __name__ == "__main__":
    main()
