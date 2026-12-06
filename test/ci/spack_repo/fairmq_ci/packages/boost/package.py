from spack_repo.builtin.packages.boost.package import Boost as BuiltinBoost

from spack.package import *


class Boost(BuiltinBoost):
    """The builtin boost recipe with Boost releases that it does not have yet.

    This repository has precedence over the builtin repository, thus the
    environments that do not pin a Boost version (latest, tsan) get the newest
    version of this list. The builtin recipe stops at 1.90.0. Remove a version
    here when the builtin recipe adds it, and remove this package when it has
    all of them.
    """

    # The release archive on GitHub. The builtin recipe downloads the
    # archive of archives.boost.io, which has a different checksum.
    version(
        "1.92.0",
        sha256="ea7b982002cc9dfbe59b0b217b206f470dc75f3de0bb2973d844118934d82411",
        url="https://github.com/boostorg/boost/releases/download/boost-1.92.0/boost-1.92.0-b2-nodocs.tar.xz",
    )
