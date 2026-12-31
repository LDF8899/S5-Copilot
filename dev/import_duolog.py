"""Compatibility entry point for existing card import commands."""
from import_switchlog import CURVES, main, transfer

if __name__ == '__main__':
    raise SystemExit(main())
