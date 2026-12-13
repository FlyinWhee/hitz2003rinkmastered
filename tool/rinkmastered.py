"""Entry point for the built tool (PyInstaller); from source: python -m rinktool."""
import sys

from rinktool.__main__ import main

if __name__ == '__main__':
    sys.exit(main())
