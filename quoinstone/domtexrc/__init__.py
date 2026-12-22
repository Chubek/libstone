"""domtexrc — project descriptors and package manager for DOMTeX."""

__version__ = "0.1.0"

from .dsl import load_rc
from .packages import Package, install_package, list_installed

__all__ = ["__version__", "load_rc", "Package", "install_package",
           "list_installed"]
