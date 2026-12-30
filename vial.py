"""Vial's own protocol code without its window, for tests, backup and restore."""
from pathlib import Path
import sys
import types

ROOT = Path(__file__).resolve().parent
GUI = ROOT/'local/vial-gui/src/main'


class _Loose(type):
    """A class whose unknown attributes are functions returning their last argument."""
    def __getattr__(cls, name):
        if name.startswith('__'):
            raise AttributeError(name)
        return lambda *a, **k: a[-1] if a else None


class _Stub(types.ModuleType):
    """Stands in for PyQt5 and friends. Only class definitions touch it."""
    __path__ = []

    def __getattr__(self, name):
        if name.startswith('__'):
            raise AttributeError(name)
        value = _Loose(name, (), {'__init__': lambda self, *a, **k: None})
        if name == 'pyqtSignal':
            value = lambda *a, **k: None
        if name == 'Qt':
            value = types.SimpleNamespace(**{k: 0 for k in (
                'AlignHCenter', 'AlignCenter', 'AlignTop', 'Dialog', 'CustomizeWindowHint', 'WindowTitleHint',
                'ApplicationModal')})
        setattr(self, name, value)
        return value


class _Finder:
    NAMES = ('PyQt5', 'fbs_runtime', 'keyboard', 'tabbed_keycodes', 'widgets', 'sentry_sdk')

    @classmethod
    def find_spec(cls, name, path=None, target=None):
        if name.split('.')[0] not in cls.NAMES:
            return None
        from importlib.machinery import ModuleSpec
        return ModuleSpec(name, cls, is_package=True)

    @staticmethod
    def create_module(spec):
        return _Stub(spec.name)

    @staticmethod
    def exec_module(module):
        pass


def load():
    """Return Vial's Keyboard class."""
    if not GUI.is_dir():
        raise FileNotFoundError('run python build.py --fetch first')
    if not any(f is _Finder for f in sys.meta_path):
        sys.meta_path.insert(0, _Finder)
        sys.path.insert(0, str(GUI/'python'))
    import json
    from editor.qmk_settings import QmkSettings
    if 'qsid_fields' not in vars(QmkSettings):
        context = types.SimpleNamespace(get_resource=lambda n: str(GUI/'resources/base'/n))
        QmkSettings.initialize(context)
    from protocol.keyboard_comm import Keyboard
    import unlocker

    class Refuse:
        @classmethod
        def unlock(cls, keyboard):
            if keyboard.get_unlock_status() != 1:
                raise RuntimeError('unlock the keyboard in Vial first (hold Esc and Enter)')
    for name, module in list(sys.modules.items()):
        if getattr(module, 'Unlocker', None) is unlocker.Unlocker:
            module.Unlocker = Refuse
    unlocker.Unlocker = Refuse
    return Keyboard
