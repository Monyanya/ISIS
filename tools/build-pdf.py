#!/usr/bin/env python3
"""Build the acceptance procedure PDF with Pandoc and Typst."""

import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    docs = Path(__file__).resolve().parents[1] / 'docs'
    pandoc = os.environ.get('CHN1_PANDOC') or shutil.which('pandoc')
    if not pandoc:
        raise SystemExit('Install Pandoc or set CHN1_PANDOC.')
    with tempfile.TemporaryDirectory() as temp_dir:
        source = Path(temp_dir) / 'acceptance.typ'
        subprocess.run(
            [pandoc, 'acceptance.md', '-f', 'markdown+raw_attribute', '-t', 'typst', '-s',
             '-o', str(source)], cwd=docs, check=True)
        if typst_cli := shutil.which('typst'):
            subprocess.run([typst_cli, 'compile', str(source), str(docs / 'acceptance.pdf')], check=True)
        else:
            try:
                import typst
            except ImportError as error:
                raise SystemExit('Install Typst or run python -m pip install typst.') from error
            typst.compile(str(source), output=str(docs / 'acceptance.pdf'))
    print(docs / 'acceptance.pdf')


if __name__ == '__main__':
    main()
