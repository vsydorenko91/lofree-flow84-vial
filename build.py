"""Build the firmware. Never opens a device.

    python build.py --fetch     once: the pinned sources of QMK, micro-ecc and tiny-AES
    python build.py             out/flow84.bin
    python build.py --trial     out/trial/flow84.bin, returns to the update loader by itself
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import hashlib, json, lzma, subprocess, sys

ROOT = Path(__file__).resolve().parent
SRC, LOCAL = ROOT/'src', ROOT/'local'
QMK, ECC, AES = LOCAL/'vial-qmk', LOCAL/'micro-ecc', LOCAL/'tiny-aes'
PINNED = {QMK: ('vial-kb/vial-qmk', 'dd43959ae5c08d8a28d38a1acf7b04e86b14a344'),
          ECC: ('kmackay/micro-ecc', '3345d505ad0b4e677230fe82eef95fc0c4652a4f'),
          AES: ('kokke/tiny-AES-c', '23856752fbd139da0b8ca6e471a13d5bcc99a08d'),
          LOCAL/'vial-gui': ('vial-kb/vial-gui', 'aef8222a2d0429a183b2ed692d5f9efcfd383f08')}     # for vial.py only
CODE, STORE = 0x2020, 0x20000                   # the program, and the settings behind it

OWN = 'main matrix power lights system usb keys storage air ble hidpp receiver pairing link radio crypto runtime'.split()
CORE = '''action action_util action_tapping action_layer keymap_common keycode_config quantum bitwise via vial
 qmk_settings dynamic_keymap mousekey caps_word repeat_key layer_lock tri_layer send_string/send_string'''.split()
PROCESS = '''default_layer tap_dance combo key_override repeat_key caps_word layer_lock auto_shift
 grave_esc space_cadet magic tri_layer'''.split()
QMK_PATHS = '''. quantum/nvm quantum quantum/logging quantum/sequencer quantum/send_string quantum/keymap_extras
 quantum/process_keycode platforms tmk_core/protocol'''.split()
ZIG = [sys.executable, '-m', 'ziglang']
FLAGS = [*ZIG, 'cc', '-target', 'thumb-freestanding-eabi', '-mcpu=arm7tdmi', '-mthumb', '-Oz', '-flto', '-std=gnu11',
         '-ffreestanding', '-nostdlib', '-fno-stack-protector', '-ffunction-sections', '-fdata-sections',
         '-DCBC=0', '-DCTR=0', '-DECB=1', '-DuECC_CURVE=uECC_secp256r1', '-DuECC_ASM=uECC_asm_none', '-DuECC_SQUARE_FUNC=0']


def git(folder, *a):
    return subprocess.run(['git', '-C', folder, *a], check=True, stdout=subprocess.PIPE, text=True).stdout.strip()


def fetch():
    for folder, (name, revision) in PINNED.items():
        if not folder.exists():
            folder.mkdir(parents=True)
            git(folder, 'init', '-q')
            git(folder, 'fetch', '-q', '--depth=1', f'https://github.com/{name}.git', revision)
            git(folder, 'checkout', '-q', '--detach', revision)


def generate(out):
    keyboard = lzma.compress(json.dumps(json.loads((SRC/'vial.json').read_text()), separators=(',', ':')).encode())
    (out/'vial_generated_keyboard_definition.h').write_text(
        '#pragma once\nstatic const unsigned char keyboard_definition[] = {'+','.join(map(str, keyboard))+'};\n')
    # The link has to be served during the slow elliptic curve: one call in its inner loop.
    text = (ECC/'uECC.c').read_text()
    head = ('static void vli_modMult_fast(uECC_word_t *result,\n                             const uECC_word_t *left,\n'
            '                             const uECC_word_t *right) {\n')
    if text.count(head) != 1:
        raise SystemExit('unexpected uECC.c')
    (out/'uECC.c').write_text(text.replace(head, head+'    extern void ecc_yield(void);\n    ecc_yield();\n'))


def compile_all(out, trial):
    include = lambda *paths: [f'-I{p}' for p in (out, SRC, *paths)]
    own = [*FLAGS, '-Wall', '-Werror', *(['-DFLOW_TRIAL', '-DTRIAL_MS=150000'] if trial else [])]
    keys = ['-include', SRC/'config.h', *include(SRC/'include', *(QMK/i for i in QMK_PATHS))]
    jobs = [([*FLAGS, *include(ECC, AES, SRC/'include')], f) for f in (AES/'aes.c', out/'uECC.c')]
    jobs += [([*FLAGS, '-w', *keys], f) for f in (*(QMK/f'quantum/{n}.c' for n in CORE), QMK/'tmk_core/protocol/report.c',
                                            *(QMK/f'quantum/process_keycode/process_{n}.c' for n in PROCESS))]
    jobs += [([*own, *(keys if n in ('keys', 'lights', 'storage') else include(ECC, AES, SRC/'include'))], SRC/f'{n}.c')
             for n in OWN]
    jobs.append((FLAGS, SRC/'start.S'))

    def one(job):
        flags, source = job
        target = out/f'{source.stem}.o'
        subprocess.run([*flags, '-c', source, '-o', target], check=True)
        return target
    with ThreadPoolExecutor(8) as pool:
        return list(pool.map(one, jobs))


def build(out, trial=False):
    from elftools.elf.elffile import ELFFile
    import container
    for folder in (QMK, ECC, AES):
        revision = (git(folder, 'rev-parse', 'HEAD') if (folder/'.git').exists()
                    else (folder/'.source-revision').read_text().strip())
        if revision != PINNED[folder][1]:
            raise SystemExit(f'{folder} is not at the pinned revision')
    out.mkdir(parents=True, exist_ok=True)
    generate(out)
    elf = out/'flow84.elf'
    # The driver of Zig does not pass the inlining threshold on, so its linker is called directly.
    subprocess.run([*ZIG, 'ld.lld', '-T', SRC/'flow84.ld', '--gc-sections', '--lto-O3', '-mllvm=-inline-threshold=-5',
                    *compile_all(out, trial), '-o', elf], check=True)
    with elf.open('rb') as f:
        e = ELFFile(f)
        symbols = {s.name: s['st_value'] for s in e.get_section_by_name('.symtab').iter_symbols()}
        text, data = (e.get_section_by_name(n) for n in ('.text', '.data'))
        code = text.data().ljust(symbols['_load']-CODE, b'\0')+data.data()
    if CODE+len(code) > STORE:
        raise SystemExit('the program does not fit')
    image = container.pack(code)
    facts = dict(sha256=hashlib.sha256(image).hexdigest(), code=len(code), flash_free=STORE-len(image),
                 ram=symbols['_end']-0x400000, stack=symbols['_top']-symbols['_end'])
    (out/'flow84.bin').write_bytes(image)
    (out/'flow84.json').write_text(json.dumps(facts | dict(symbols=symbols), indent=1))
    return image, facts, symbols


if __name__ == '__main__':
    if '--fetch' in sys.argv:
        fetch()
    trial = '--trial' in sys.argv
    print(json.dumps(build(ROOT/('out/trial' if trial else 'out'), trial)[1], indent=1))
