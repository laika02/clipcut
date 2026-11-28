"""Copy local prototype docs/source and missing generic runtime license texts."""
import shutil

def bundle_notices(root,dest):
    shutil.copytree(root/'themes',dest/'themes',dirs_exist_ok=True)
    for name in ['README.md','CMakeLists.txt']:
        shutil.copy2(root/name,dest/name)
    shutil.copy2(root/'packaging/THIRD-PARTY.md',dest/'THIRD-PARTY.md')
    for name in ['src','qml','tests','scripts','packaging','themes','resources']:
        # Omit generated test recordings, while retaining the src/media code.
        ignored=['__pycache__']+(['media'] if name=='tests' else [])
        shutil.copytree(root/name,dest/'source'/name,dirs_exist_ok=True,ignore=shutil.ignore_patterns(*ignored))
    shutil.copy2(root/'CMakeLists.txt',dest/'source'/'CMakeLists.txt')
    common=dest/'licenses/common';common.mkdir(parents=True,exist_ok=True)
    # Standard texts kept in the repository: the build host's license layout varies
    # (Arch: common/GPL3/ directories, later spdx/; MSYS2: per-package copies).
    for name in ['GPL-3.0-only.txt','LGPL-3.0-only.txt','LGPL-2.1-or-later.txt']:
        shutil.copy2(root/'packaging/licenses'/name,common/name)
