"""Bundle only committed files and the pinned dependency sources for this build."""
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
import sys
import tarfile

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root))
from build import PINNED

def export(repo, revision, dest, paths=()):
    dest.mkdir(parents=True, exist_ok=True)
    data = subprocess.check_output(['git', '-C', repo, 'archive', revision, *paths])
    subprocess.run(['tar', '-xf', '-', '-C', dest], input=data, check=True)

with TemporaryDirectory() as temp:
    tree = Path(temp)/'flow84-vial'
    export(root, 'HEAD', tree)
    for folder, (_, revision) in PINNED.items():
        dest = tree/'local'/folder.name
        paths = ('quantum','tmk_core','platforms','LICENSE','license_GPLv2.md',
                 'license_GPLv3.md','license_Modified_BSD.md') if folder.name=='vial-qmk' else ()
        export(folder, revision, dest, paths)
        (dest/'.source-revision').write_text(revision+'\n')
    (root/'out').mkdir(exist_ok=True)
    with tarfile.open(root/'out/flow84-source.tar.gz','w:gz') as archive:
        archive.add(tree, arcname=tree.name)
